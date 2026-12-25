// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/tuner/Tuner.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

void Tuner::prepare(double sampleRate)
{
    fSampleRate = sampleRate;
    uint32_t window = 1;
    while (window < kWindowSeconds * sampleRate)
        window <<= 1;
    fDetector.prepare(sampleRate, window, kMinFrequency, kMaxFrequency);

    // Twice the longest span, so the audio thread can keep writing while a span is copied out
    const uint32_t size = fDetector.maxSpan() * 2;
    fRing.reset(new std::atomic<float>[size]);
    for (uint32_t i = 0; i < size; ++i)
        fRing[i].store(0.0f, std::memory_order_relaxed);
    fRingMask = size - 1;
    fSpan.assign(fDetector.maxSpan(), 0.0f);
    fWritten.store(0, std::memory_order_relaxed);
    fStart.store(0, std::memory_order_relaxed);
    fHeld = fOther = {};
    fHeldStart = 0;
}

void Tuner::push(const float* left, const float* right, uint32_t frames)
{
    uint64_t written = fWritten.load(std::memory_order_relaxed);
    for (uint32_t i = 0; i < frames; ++i, ++written)
    {
        const float x = right ? 0.5f * (left[i] + right[i]) : left[i];
        fRing[written & fRingMask].store(x, std::memory_order_relaxed);
    }
    fWritten.store(written, std::memory_order_release);
}

PitchDetector::Result Tuner::analyze()
{
    PitchDetector::Result none;
    if (!fRing)
        return none;

    const uint64_t written = fWritten.load(std::memory_order_acquire);
    const uint64_t start = fStart.load(std::memory_order_relaxed);
    const uint32_t count = static_cast<uint32_t>(std::min<uint64_t>(written - std::min(start, written),
                                                                    fDetector.maxSpan()));
    const uint32_t window = fDetector.windowSize();
    if (start != fHeldStart)
    {
        fHeld = fOther = {};
        fHeldStart = start;
    }
    // the shortest window tried, a quarter of the full one
    if (count < window / 4)
        return none;

    const uint64_t first = written - count;
    for (uint32_t i = 0; i < count; ++i)
        fSpan[i] = fRing[(first + i) & fRingMask].load(std::memory_order_relaxed);
    // If the audio thread went all the way round the ring meanwhile, the copy is torn: skip this one
    if (fWritten.load(std::memory_order_acquire) - first > fRingMask + 1)
        return none;

    // Gate on the most recent audio
    double energy = 0.0;
    for (uint32_t i = count - window / 4; i < count; ++i)
        energy += static_cast<double>(fSpan[i]) * fSpan[i];
    if (std::sqrt(energy / (window / 4)) < std::pow(10.0, kGateDb / 20.0))
        return none;

    // The full window first; if there's no steady note in all of it, because one has just begun, shorter ones. Those
    // must hold a few periods, clearly: with fewer, a string's overtones pass for a higher note.
    PitchDetector::Result result;
    double period = 0.0, level = 0.0;
    uint32_t used = 0;
    // (no silence can be left in the window of a note that has been read for longer than that)
    const bool settled = fHeld.lasted > 2.0 * kWindowSeconds && written - fHeld.at < kWindowSeconds * fSampleRate;
    for (const uint32_t size : { window, window * 3 / 4, window * 5 / 8, window / 2, window * 3 / 8, window / 4 })
    {
        if (size > count)
            continue;
        const bool full = size == window;
        const double rms = fDetector.analyze(fSpan.data() + count - size, size);
        double clarity = 0.0;
        const double p = fDetector.coarse(clarity);
        if (p <= 0.0 || clarity < (full ? kMinClarity : kShortClarity) || (!full && size < kMinPeriods * p))
            continue;
        if (steadySpan(count, size, p, level) < size || (!settled && startsInSilence(count - size, p)))
            continue;
        // a short window is for a note that has just begun; one that's fading would only bias it
        if (!full && !rising(count, size / 4))
            continue;
        period = p;
        used = size;
        result.clarity = clarity;
        result.rms = rms;
        break;
    }
    if (used == 0)
        return none;
    period = holdOctave(period, level, written);
    if (period <= 0.0)
        return none;

    // Refine over the window, then over longer steady spans for as long as they say the same: averaging longer is
    // steadier, but where the pitch is moving it's a reading of the past. (A bass's lowest notes fit in the window too few
    // times to be judged by it: for them the next span comes without a question.)
    bool trusted = fDetector.refine(fSpan.data() + count - used, static_cast<int>(used), period);
    if (!trusted && used < window)
        return none;
    trusted = trusted && used >= kTrustedPeriods * period;
    double unused = 0.0;
    const uint32_t steady = steadySpan(count, count, period, unused);
    for (uint32_t span = used * 2; span <= steady && span <= fDetector.maxSpan(); span *= 2)
    {
        double longer = period;
        if (!fDetector.refine(fSpan.data() + count - span, static_cast<int>(span), longer)
            || (trusted && std::fabs(1200.0 * std::log2(longer / period)) > kMovingCents))
            break;
        period = longer;
        trusted = true;
    }

    if (fHeld.at == written)
        fHeld.period = period;
    result.frequency = fSampleRate / period;
    return result;
}

uint32_t Tuner::steadySpan(uint32_t count, uint32_t most, double period, double& level) const
{
    // Only audio at a steady level is analysed: silence before the note, its attack or a fade at its end would
    // bias the result. Levels are compared in chunks of whole periods (so the phase doesn't matter) of at least
    // kChunkSeconds.
    const uint32_t chunk = std::min(most / 2, static_cast<uint32_t>(std::lround(
        std::ceil(kChunkSeconds * fSampleRate / period) * period)));
    auto chunkEnergy = [&](uint32_t end) {
        double e = 0.0;
        for (uint32_t i = end - chunk; i < end; ++i)
            e += static_cast<double>(fSpan[i]) * fSpan[i];
        return e;
    };
    const double latest = chunkEnergy(count);
    level = std::sqrt(latest / chunk);
    uint32_t steady = chunk;
    // The last chunk reaches past `most`: were it cut short, or overlapped, silence at its start could go unnoticed
    while (steady < most && steady + chunk <= count)
    {
        const double e = chunkEnergy(count - steady);
        if (e < latest / (kSteadyRatio * kSteadyRatio) || e > latest * kSteadyRatio * kSteadyRatio)
            break;
        steady += chunk;
    }
    return steady;
}

bool Tuner::startsInSilence(uint32_t from, double period) const
{
    // the window's first eighth of a period against the same part of the next one
    const uint32_t length = static_cast<uint32_t>(period / 8.0) + 1, later = from + static_cast<uint32_t>(period);
    double first = 0.0, next = 0.0;
    for (uint32_t i = 0; i < length && later + i < fSpan.size(); ++i)
    {
        first += static_cast<double>(fSpan[from + i]) * fSpan[from + i];
        next += static_cast<double>(fSpan[later + i]) * fSpan[later + i];
    }
    return first < next / (kSteadyRatio * kSteadyRatio);
}

bool Tuner::rising(uint32_t count, uint32_t chunk) const
{
    const uint32_t window = fDetector.windowSize();
    if (count < window)
        return true; // just switched on
    double now = 0.0, before = 0.0;
    for (uint32_t i = 1; i <= chunk; ++i)
    {
        now += static_cast<double>(fSpan[count - i]) * fSpan[count - i];
        before += static_cast<double>(fSpan[count - window + i - 1]) * fSpan[count - window + i - 1];
    }
    return now >= before;
}

double Tuner::holdOctave(double period, double level, uint64_t now)
{
    // As a low string rings on, its fundamental and other odd partials die away first, and what's left repeats an
    // octave (or a twelfth, or two octaves) higher. That happens slowly. A note played there instead, a harmonic at the
    // 12th fret, say, comes with a pick or takes over at once.
    const double elapsed = static_cast<double>(now - fHeld.at) / fSampleRate;
    const bool lasts = fHeld.period > 0.0 && elapsed < 0.5 && level < kAttackRatio * fHeld.level;
    double chosen = period;
    if (lasts && fHeld.lasted > kHoldAfter && period < 0.75 * fHeld.period)
    {
        const int ratio = static_cast<int>(std::lround(fHeld.period / period));
        if (ratio >= 2 && ratio <= 4 && fHeld.octave[ratio - 2] > kHoldShare
            && std::fabs(1200.0 * std::log2(period * ratio / fHeld.period)) < kHoldCents)
            chosen = period * ratio;
    }
    auto near = [&](const Held& held) {
        return held.period > 0.0 && std::fabs(1200.0 * std::log2(chosen / held.period)) < kHoldCents;
    };
    if (!lasts || near(fHeld))
    {
        follow(fHeld, lasts, chosen, level, now);
        fOther = {};
        return chosen;
    }
    // Something else, with no pick: a click or a dropout in the audio does that for a moment, and mustn't make the tuner
    // forget what's ringing
    const bool again = near(fOther) && static_cast<double>(now - fOther.at) < kWindowSeconds * fSampleRate;
    follow(fOther, again, chosen, level, now);
    if (!again)
        return 0.0;
    if (fOther.lasted >= kReplaceAfter)
    {
        fHeld = fOther;
        fOther = {};
    }
    return chosen;
}

void Tuner::follow(Held& held, bool same, double period, double level, uint64_t now) const
{
    const double elapsed = same ? static_cast<double>(now - held.at) / fSampleRate : 0.0;
    // How periodic it is at those fractions, as a share of how periodic it is at its own period, followed over some 0.3 s
    double own = period;
    const double whole = std::max(0.1, fDetector.peakNear(own, 30.0));
    for (int i = 0; i < 3; ++i)
    {
        double lag = period / (i + 2);
        const double share = std::clamp(fDetector.peakNear(lag, 30.0) / whole, 0.0, 1.0);
        held.octave[i] = same ? held.octave[i] + (share - held.octave[i]) * std::min(1.0, elapsed / 0.3) : share;
    }
    // The level it has fallen to: creeping up 6 dB a second, since strings beat, and down over 0.1 s, so what follows a
    // dropout isn't taken for a pick
    if (!same)
        held.level = level;
    else if (level < held.level)
        held.level += (level - held.level) * std::min(1.0, elapsed / 0.1);
    else
        held.level = std::min(level, held.level * std::exp2(elapsed));
    held.lasted = same ? held.lasted + elapsed : 0.0;
    held.period = period;
    held.at = now;
}

} // namespace lunarrig
