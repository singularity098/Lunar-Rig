// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/dsp/SpectralHold.hpp"

#include "AudioFFT.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace lunarrig {

SpectralHold::SpectralHold() = default;
SpectralHold::~SpectralHold() = default;

void SpectralHold::prepare(double sampleRate)
{
    fSampleRate = sampleRate;
    fEvery = std::max(1, static_cast<int>(std::lround(sampleRate / 48000.0)));
    fRate = sampleRate / fEvery;
    for (auto& side : fLowPass)
    {
        side[0].setLowPass(sampleRate, 0.4 * fRate, 0.5412);
        side[1].setLowPass(sampleRate, 0.4 * fRate, 1.3066);
    }
    const double ms = fRate / 1000.0;
    fHop = static_cast<int>(10.0 * ms);
    fWindow = std::min(static_cast<int>(kWindowMs * ms), kSize);
    fShortest = static_cast<int>(kShortestMs * ms);
    fAttack = static_cast<int>(kAttackMs * ms);
    fPatience = static_cast<int>(kPatienceMs * ms);
    fFrameLength = static_cast<int>(11.0 * ms);

    size_t size = 1;
    while (size < static_cast<size_t>(fRate)) // a second
        size <<= 1;
    for (std::vector<float>& ring : fRing)
        ring.assign(size, 0.0f);
    fMask = size - 1;
    fPicks.prepare(fRate);

    fFft = std::make_unique<audiofft::AudioFFT>();
    fFft->init(kSize);
    const size_t bins = audiofft::AudioFFT::ComplexSize(kSize);
    fIn.assign(kSize, 0.0f);
    for (std::vector<float>* v : { &fReA, &fImA, &fReB, &fImB, &fReL, &fImL, &fPower, &fSorted })
        v->assign(bins, 0.0f);
    reset();
}

void SpectralHold::reset()
{
    for (std::vector<float>& ring : fRing)
        std::fill(ring.begin(), ring.end(), 0.0f);
    for (auto& side : fLowPass)
        for (Biquad& filter : side)
            filter.reset();
    fPicks.reset();
    fSkip = 0;
    fNow = fMask + 1; // (so "a second ago" is never before the beginning)
    fPick = 0;
    fPicked = false;
    fLevels.fill(0.0f);
    fFrame = fFrameFill = 0;
    fFrameSum = 0.0;
    fStage = Stage::Idle;
    fHolding = false;
    for (Pad& pad : fPads)
        pad.count = 0;
    fInL.fill(0.0f);
    fInR.fill(0.0f);
    fOutL.fill(0.0f);
    fOutR.fill(0.0f);
    fAt = 0;
}

void SpectralHold::setFades(double inMs, double outMs)
{
    const auto step = [this](double ms) { return static_cast<float>(kBlock / (std::max(1.0, ms) / 1000.0 * fSampleRate)); };
    fInStep = step(inMs);
    fOutStep = step(outMs);
}

void SpectralHold::capture(bool add)
{
    fStage = Stage::Waiting;
    fAdd = add;
    fHolding = true;
    fAsked = fNow;
    fAskedPick = fPick;
    fPicked = false;
    fLeast = 1e9f;
}

void SpectralHold::release()
{
    fStage = Stage::Idle;
    fHolding = false;
    for (Pad& pad : fPads)
        if (pad.held)
        {
            pad.held = false;
            pad.outStep = 0.0f;
        }
}

int SpectralHold::pads() const
{
    return static_cast<int>(std::count_if(fPads.begin(), fPads.end(), [](const Pad& pad) { return pad.count > 0; }));
}

int SpectralHold::partials() const
{
    int count = 0;
    for (const Pad& pad : fPads)
        count += pad.count;
    return count;
}

void SpectralHold::process(const float* left, const float* right, float* outLeft, float* outRight, uint32_t frames)
{
    for (uint32_t i = 0; i < frames; ++i)
    {
        const auto at = static_cast<size_t>(fAt);
        fInL[at] = left[i];
        fInR[at] = right[i];
        outLeft[i] = fOutL[at];
        outRight[i] = fOutR[at];
        if (++fAt == kBlock)
        {
            fAt = 0;
            block();
        }
    }
}

void SpectralHold::block()
{
    for (size_t i = 0; i < kBlock; ++i)
    {
        float left = fInL[i], right = fInR[i];
        if (fEvery > 1)
        {
            left = fLowPass[0][1].process(fLowPass[0][0].process(left));
            right = fLowPass[1][1].process(fLowPass[1][0].process(right));
            if (++fSkip < fEvery)
                continue;
            fSkip = 0;
        }
        hear(left, right);
    }
    work();

    fOutL.fill(0.0f);
    fOutR.fill(0.0f);
    for (Pad& pad : fPads)
        if (pad.count > 0)
            play(pad);
}

void SpectralHold::hear(float left, float right)
{
    const auto at = static_cast<size_t>(fNow) & fMask;
    fRing[0][at] = left;
    fRing[1][at] = right;
    ++fNow;
    const float mono = 0.5f * (left + right);
    if (fPicks.process(mono))
    {
        fPick = fNow;
        fPicked = true;
    }
    fFrameSum += static_cast<double>(mono) * mono;
    if (++fFrameFill >= fFrameLength)
    {
        fFrame = (fFrame + 1) % kFrames;
        fLevels[static_cast<size_t>(fFrame)] = static_cast<float>(fFrameSum / fFrameLength);
        fFrameFill = 0;
        fFrameSum = 0.0;
    }
}

// One step of a capture per block, so none takes long
void SpectralHold::work()
{
    switch (fStage)
    {
    case Stage::Idle:
        if (fHolding && fLayering && (fPicked || swelled()))
            capture(true);
        break;
    case Stage::Waiting:
        wait();
        break;
    case Stage::First:
        transform(fEnd - static_cast<uint64_t>(fHop), false, fReA, fImA);
        fStage = Stage::Second;
        break;
    case Stage::Second:
        transform(fEnd, false, fReB, fImB);
        fStage = fStereo ? Stage::Side : Stage::Partials;
        break;
    case Stage::Side:
        transform(fEnd, true, fReL, fImL);
        fStage = Stage::Partials;
        break;
    case Stage::Partials:
        if (findPartials())
            fStage = Stage::Idle;
        break;
    }
}

// Whether something new came without a pick: a swell, or another pedal's sound. It's over once it has stopped growing
bool SpectralHold::swelled()
{
    const auto level = [this](int ago) { return fLevels[static_cast<size_t>((fFrame - ago + kFrames) % kFrames)]; };
    const float now = std::min(level(0), level(4));
    fLeast = std::min(fLeast, now);
    if (now < 1e-7f || now < 4.0f * fLeast || now > 1.3f * level(20))
        return false;
    fLeast = now;
    return true;
}

// Which stretch to take, once enough of it has been played
void SpectralHold::wait()
{
    // the latest moment that's still about as loud as the note was: the strings may just have been muted
    constexpr int kLately = 55; // frames: 0.6 s
    const auto level = [this](int ago) { return fLevels[static_cast<size_t>((fFrame - ago + kFrames) % kFrames)]; };
    const int since = static_cast<int>(std::min<uint64_t>((fNow - fPick) / static_cast<uint64_t>(fFrameLength), kLately));
    float loudest = 0.0f, loudestSince = 0.0f;
    for (int k = 0; k < kLately; ++k)
    {
        loudest = std::max(loudest, level(k));
        if (k < since)
            loudestSince = std::max(loudestSince, level(k));
    }
    // (a pick that's next to nothing was the hand coming down on the strings)
    const bool picked = since < 3 || loudestSince > 0.003f * loudest;
    if (loudest < 1e-8f)
    {
        // nothing to hold (-80 dB); unless something comes
        if (fNow - fAsked > static_cast<uint64_t>(fPatience))
            fStage = Stage::Idle;
        return;
    }
    const int frames = picked ? since : kLately;
    const float enough = 0.06f * (picked ? loudestSince : loudest);
    int quiet = 0;
    while (quiet < frames && level(quiet) < enough)
        ++quiet;
    uint64_t end = fNow;
    if (quiet > 0)
        end -= static_cast<uint64_t>(fFrameFill + quiet * fFrameLength);
    // a note picked after the one asked for ends it (it's taken by itself)
    bool cut = quiet > 0;
    uint64_t pick = picked ? fPick : 0;
    if (fAdd && fPick != fAskedPick)
    {
        const uint64_t next = fPick - static_cast<uint64_t>(fRate * 0.003);
        if (next < fAskedPick + static_cast<uint64_t>(fAttack + fShortest))
        {
            // a strum: its last string counts
            fAskedPick = fPick;
            fAsked = fNow;
            return;
        }
        end = std::min(end, next);
        pick = fAskedPick;
        cut = true;
    }
    const uint64_t from = pick + static_cast<uint64_t>(fAttack + fHop);
    const int64_t played = pick < end ? static_cast<int64_t>(end) - static_cast<int64_t>(from) : fWindow;
    if (played < fWindow && !cut && fNow - fAsked < static_cast<uint64_t>(fPatience))
        return;
    fEnd = end;
    fLength = static_cast<int>(std::clamp<int64_t>(played, fShortest, fWindow));
    fStage = Stage::First;
}

// The spectrum of the fLength samples up to `end`, both sides' mix or the left one's
void SpectralHold::transform(uint64_t end, bool leftOnly, std::vector<float>& re, std::vector<float>& im)
{
    const uint64_t from = end - static_cast<uint64_t>(fLength);
    const double turn = 2.0 * M_PI / fLength;
    // (Blackman's window: its side lobes stay below what's kept, so they aren't taken for partials)
    double c = std::cos(0.5 * turn), s = std::sin(0.5 * turn);
    const double stepC = std::cos(turn), stepS = std::sin(turn);
    float apart = 0.0f;
    for (int i = 0; i < fLength; ++i)
    {
        const auto at = static_cast<size_t>(from + static_cast<uint64_t>(i)) & fMask;
        const auto w = static_cast<float>(0.42 - 0.5 * c + 0.08 * (2.0 * c * c - 1.0));
        const float left = fRing[0][at], right = fRing[1][at];
        fIn[static_cast<size_t>(i)] = w * (leftOnly ? left : 0.5f * (left + right));
        apart = std::max(apart, std::fabs(left - right));
        const double next = c * stepC - s * stepS;
        s = s * stepC + c * stepS;
        c = next;
    }
    std::fill(fIn.begin() + fLength, fIn.end(), 0.0f);
    if (!leftOnly)
        fStereo = apart > 1e-6f;
    fFft->fft(fIn.data(), re.data(), im.data());
}

float SpectralHold::Pad::level(size_t partial) const
{
    return std::max(std::hypot(leftCos[partial], leftSin[partial]), std::hypot(rightCos[partial], rightSin[partial]));
}

SpectralHold::Pad* SpectralHold::heldPad()
{
    for (Pad& pad : fPads)
        if (pad.count > 0 && pad.held)
            return &pad;
    return nullptr;
}

// A pad that isn't sounding. If they all are, the quietest of those on their way out goes now
SpectralHold::Pad* SpectralHold::freePad()
{
    Pad* going = nullptr;
    for (Pad& pad : fPads)
    {
        if (pad.count == 0)
            return &pad;
        if (going == nullptr || (going->held && !pad.held) || (going->held == pad.held && pad.gain < going->gain))
            going = &pad;
    }
    going->held = false;
    going->outStep = static_cast<float>(kBlock / (0.03 * fSampleRate));
    return nullptr;
}

// The spectrum's peaks, the loudest kAtOnce of them, into fPeaks: how many
int SpectralHold::choosePeaks()
{
    const int top = std::min(static_cast<int>(16000.0 / fRate * kSize), kSize / 2 - 3);
    const int bottom = std::max(3, static_cast<int>(25.0 / fRate * kSize));
    float loudest = 0.0f;
    for (int k = bottom - 2; k <= top + 2; ++k)
    {
        const auto i = static_cast<size_t>(k);
        fPower[i] = fReB[i] * fReB[i] + fImB[i] * fImB[i];
        loudest = std::max(loudest, fPower[i]);
    }
    float floor = std::max(loudest * std::pow(10.0f, kFloorDb / 10.0f), 1e-12f);
    // a peak is the loudest within a window's width, which is more bins the shorter it is
    const int reach = std::clamp(static_cast<int>(std::lround(1.5 * kSize / fLength)), 2, 8);
    const auto isPeak = [&](int k) {
        const float p = fPower[static_cast<size_t>(k)];
        if (p < floor)
            return false;
        for (int d = 1; d <= reach; ++d)
            if ((k - d >= bottom - 2 && fPower[static_cast<size_t>(k - d)] > p) || (k + d <= top + 2 && fPower[static_cast<size_t>(k + d)] >= p))
                return false;
        return true;
    };
    int found = 0;
    for (int k = bottom; k <= top; ++k)
        if (isPeak(k))
            fSorted[static_cast<size_t>(found++)] = fPower[static_cast<size_t>(k)];
    if (found > kAtOnce)
    {
        std::nth_element(fSorted.begin(), fSorted.begin() + (kAtOnce - 1), fSorted.begin() + found, std::greater<float>());
        floor = std::max(floor, fSorted[kAtOnce - 1]);
    }
    int count = 0;
    for (int k = bottom; k <= top && count < kAtOnce; ++k)
        if (isPeak(k))
            fPeaks[static_cast<size_t>(count++)] = k;
    return count;
}

bool SpectralHold::findPartials()
{
    Pad* const joined = fAdd ? heldPad() : nullptr;
    Pad* const pad = joined != nullptr ? joined : freePad();
    if (pad == nullptr)
        return false;
    const int peaks = choosePeaks();
    if (peaks == 0)
        return true;
    if (joined == nullptr)
        for (Pad& other : fPads)
            if (other.held)
            {
                other.held = false;
                other.outStep = 0.0f;
            }

    const int before = pad->count;
    float added = 0.0f; // power
    const float scale = 2.0f / (0.42f * static_cast<float>(fLength));
    for (int peak = 0; peak < peaks; ++peak)
    {
        const int k = fPeaks[static_cast<size_t>(peak)];
        const auto i = static_cast<size_t>(k);
        // its frequency: how far its phase turned between the two windows, against what the bin's own would
        const double turned = std::atan2(static_cast<double>(fImB[i]) * fReA[i] - static_cast<double>(fReB[i]) * fImA[i],
                                         static_cast<double>(fReB[i]) * fReA[i] + static_cast<double>(fImB[i]) * fImA[i])
                              / (2.0 * M_PI);
        double off = turned - static_cast<double>(k) * fHop / kSize;
        off -= std::round(off);
        const double hz = std::clamp(k + off * kSize / fHop, k - 1.0, k + 1.0) / kSize * fRate;
        // its level: the top of a parabola through the peak's logarithm
        const float below = std::log(std::max(fPower[i - 1], 1e-20f)), at = std::log(fPower[i]), above = std::log(std::max(fPower[i + 1], 1e-20f));
        const float bend = below - 2.0f * at + above;
        const float lift = bend < 0.0f ? -0.125f * (above - below) * (above - below) / bend : 0.0f;
        const float size = scale * std::exp(0.5f * std::min(lift, 0.5f));
        float left = std::sqrt(fPower[i]) * size, right = left;
        if (fStereo)
        {
            left = std::hypot(fReL[i], fImL[i]) * size;
            right = std::hypot(2.0f * fReB[i] - fReL[i], 2.0f * fImB[i] - fImL[i]) * size;
        }
        const float loud = std::max(left, right);

        // held already: raised, if it's louder now
        int same = -1;
        double nearest = 2.5;
        for (int p = 0; p < before; ++p)
            if (const double apart = std::fabs(pad->step[static_cast<size_t>(p)] * fSampleRate - hz); apart < nearest)
            {
                nearest = apart;
                same = p;
            }
        if (same >= 0)
        {
            const auto n = static_cast<size_t>(same);
            const float held = pad->level(n);
            const float to = loud / std::max(held, 1e-9f);
            if (to > pad->to[n])
            {
                added += (to * to - pad->to[n] * pad->to[n]) * held * held;
                pad->to[n] = to;
            }
            continue;
        }
        if (pad->count >= kPartials)
            continue;

        const auto n = static_cast<size_t>(pad->count++);
        added += loud * loud;
        pad->step[n] = hz / fSampleRate;
        pad->turnCos[n] = static_cast<float>(std::cos(2.0 * M_PI * pad->step[n]));
        pad->turnSin[n] = static_cast<float>(std::sin(2.0 * M_PI * pad->step[n]));
        // in step with the sound it was taken from, so the two don't cancel while that still rings
        const double at0 = std::atan2(fImB[i], fReB[i]) / (2.0 * M_PI) - 0.5 * fLength * (hz / fRate - static_cast<double>(k) / kSize);
        const double gone = static_cast<double>(fNow - fEnd) + fLength;
        pad->phase[n] = at0 + gone * hz / fRate;
        // the sides apart in phase, more so the higher: wide, with its lows in the middle
        const float apart = 0.95f * (2.0f * random() - 1.0f) * static_cast<float>(std::clamp((hz - 90.0) / 250.0, 0.0, 1.0));
        pad->leftCos[n] = left * std::cos(apart);
        pad->leftSin[n] = left * std::sin(apart);
        pad->rightCos[n] = right * std::cos(apart);
        pad->rightSin[n] = -right * std::sin(apart);
        pad->breath[n] = 6.2831853f * random();
        const float breathHz = 0.05f + 0.22f * random();
        pad->breathStep[n] = (random() < 0.5f ? -1.0f : 1.0f) * 6.2831853f * breathHz * static_cast<float>(kBlock / fSampleRate);
        pad->now[n] = joined != nullptr ? 0.0f : 1.0f;
        pad->to[n] = 1.0f;
    }

    if (joined == nullptr)
    {
        pad->gain = 0.0f;
        pad->held = true;
        pad->outStep = 0.0f;
    }
    else
    {
        makeRoom(*pad, added);
    }
    return true;
}

// After more joined it: all of it a little quieter, and the partials nobody hears any more on their way out, sooner the
// fuller it is
void SpectralHold::makeRoom(Pad& pad, float added)
{
    float power = 1e-12f, loudest = 0.0f;
    for (size_t n = 0; n < static_cast<size_t>(pad.count); ++n)
    {
        const float level = pad.level(n) * pad.to[n];
        power += level * level;
        loudest = std::max(loudest, level);
    }
    const float room = std::sqrt(std::clamp(1.0f - 0.6f * added / power, 0.4f, 1.0f));
    float least = loudest * std::pow(10.0f, kFloorDb / 20.0f);
    constexpr int kFull = kPartials - kAtOnce;
    if (pad.count > kFull)
    {
        for (size_t n = 0; n < static_cast<size_t>(pad.count); ++n)
            fSorted[n] = pad.level(n) * pad.to[n];
        std::nth_element(fSorted.begin(), fSorted.begin() + (kFull - 1), fSorted.begin() + pad.count, std::greater<float>());
        least = std::max(least, fSorted[kFull - 1]);
    }
    for (size_t n = 0; n < static_cast<size_t>(pad.count); ++n)
        pad.to[n] = pad.level(n) * pad.to[n] < least ? 0.0f : pad.to[n] * room;
}

void SpectralHold::play(Pad& pad)
{
    const float from = pad.gain * pad.gain;
    if (pad.held)
        pad.gain = std::min(1.0f, pad.gain + fInStep);
    else
        pad.gain = std::max(0.0f, pad.gain - std::max(fOutStep, pad.outStep));
    const float to = pad.gain * pad.gain;

    // the ones that are gone make place
    for (int p = pad.count - 1; p >= 0; --p)
    {
        const auto n = static_cast<size_t>(p), last = static_cast<size_t>(pad.count - 1);
        if (pad.to[n] > 0.0f || pad.now[n] > 0.0f)
            continue;
        for (auto* v : { &pad.leftCos, &pad.leftSin, &pad.rightCos, &pad.rightSin, &pad.turnCos, &pad.turnSin })
            (*v)[n] = (*v)[last];
        for (auto* v : { &pad.breath, &pad.breathStep, &pad.now, &pad.to })
            (*v)[n] = (*v)[last];
        pad.phase[n] = pad.phase[last];
        pad.step[n] = pad.step[last];
        --pad.count;
    }

    constexpr int kLanes = 8;
    alignas(32) float left[kBlock][kLanes] = {}, right[kBlock][kLanes] = {};
    for (int p = 0; p < pad.count; p += kLanes)
    {
        alignas(32) float c[kLanes] = {}, s[kLanes] = {}, tc[kLanes] = {}, ts[kLanes] = {};
        alignas(32) float lc[kLanes] = {}, ls[kLanes] = {}, rc[kLanes] = {}, rs[kLanes] = {};
        alignas(32) float in[kLanes] = {}, inStep[kLanes] = {};
        for (int l = 0; l < std::min(kLanes, pad.count - p); ++l)
        {
            const auto n = static_cast<size_t>(p + l);
            // (each block starts from the exact phase, so nothing drifts however long it's held)
            const double angle = 2.0 * M_PI * pad.phase[n];
            c[l] = static_cast<float>(std::cos(angle));
            s[l] = static_cast<float>(std::sin(angle));
            pad.phase[n] += kBlock * pad.step[n];
            pad.phase[n] -= std::floor(pad.phase[n]);
            tc[l] = pad.turnCos[n];
            ts[l] = pad.turnSin[n];
            pad.breath[n] += pad.breathStep[n];
            const float breathL = 1.0f + 0.12f * std::cos(pad.breath[n]), breathR = 1.0f + 0.12f * std::sin(pad.breath[n]);
            lc[l] = pad.leftCos[n] * breathL;
            ls[l] = pad.leftSin[n] * breathL;
            rc[l] = pad.rightCos[n] * breathR;
            rs[l] = pad.rightSin[n] * breathR;
            in[l] = pad.now[n];
            pad.now[n] += std::clamp(pad.to[n] - pad.now[n], -fInStep, fInStep);
            inStep[l] = (pad.now[n] - in[l]) / kBlock;
        }
        for (int i = 0; i < kBlock; ++i)
            for (int l = 0; l < kLanes; ++l)
            {
                in[l] += inStep[l];
                left[i][l] += (lc[l] * c[l] + ls[l] * s[l]) * in[l];
                right[i][l] += (rc[l] * c[l] + rs[l] * s[l]) * in[l];
                const float next = c[l] * tc[l] - s[l] * ts[l];
                s[l] = s[l] * tc[l] + c[l] * ts[l];
                c[l] = next;
            }
    }
    for (int i = 0; i < kBlock; ++i)
    {
        const float gain = from + (to - from) * (static_cast<float>(i) + 1.0f) / kBlock;
        float l = 0.0f, r = 0.0f;
        for (int k = 0; k < kLanes; ++k)
        {
            l += left[i][k];
            r += right[i][k];
        }
        fOutL[static_cast<size_t>(i)] += l * gain;
        fOutR[static_cast<size_t>(i)] += r * gain;
    }
    if (!pad.held && pad.gain <= 0.0f)
        pad.count = 0;
}

float SpectralHold::random()
{
    fRandom ^= fRandom << 13;
    fRandom ^= fRandom >> 17;
    fRandom ^= fRandom << 5;
    return static_cast<float>(fRandom >> 8) / 16777216.0f;
}

} // namespace lunarrig
