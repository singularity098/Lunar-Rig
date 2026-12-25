// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/dsp/PartialModel.hpp"

#include <AudioFFT.h>

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

using Complex = std::complex<double>;

// The sum of e^(j angle n) for n in [from, to)
Complex geometric(int from, int to, double angle)
{
    const double half = std::sin(0.5 * angle);
    const int count = to - from;
    if (std::fabs(half) < 1e-9)
        return static_cast<double>(count) * std::polar(1.0, angle * 0.5 * (from + to - 1));
    // (times it, not inside std::polar(): it can be negative, which Apple's library makes a NaN)
    return std::sin(0.5 * angle * count) / half * std::polar(1.0, angle * 0.5 * (from + to - 1));
}

// The window n samples ago: half a cosine up over `fall`, half a cosine down over `rise`
double windowAt(int n, int fall, int rise)
{
    if (n < fall)
        return 0.5 - 0.5 * std::cos(M_PI * (n + 0.5) / fall);
    return n < fall + rise ? 0.5 + 0.5 * std::cos(M_PI * (n - fall + 0.5) / rise) : 0.0;
}

// The sum of window(n) e^(j angle n) over the whole window
Complex windowSum(int fall, int rise, double angle)
{
    auto cosine = [angle](int from, int to, int length) {
        const double step = M_PI / length, start = step * (0.5 - from);
        return 0.5 * (std::polar(1.0, start) * geometric(from, to, angle + step)
                      + std::polar(1.0, -start) * geometric(from, to, angle - step));
    };
    return 0.5 * (geometric(0, fall + rise, angle) - cosine(0, fall, fall) + cosine(fall, fall + rise, rise));
}

} // namespace

PartialModel::PartialModel() = default;
PartialModel::~PartialModel() = default;

void PartialModel::prepare(double sampleRate, int voices)
{
    fNumVoices = std::clamp(voices, 1, kMaxVoices);
    fSampleRate = sampleRate;
    auto samples = [sampleRate](double ms) { return static_cast<int>(std::lround(ms * 0.001 * sampleRate)); };
    fHop = std::max(8, samples(kHopMs));
    fRead = samples(kReadMs);
    fOrigin = fRead + fHop;
    const int fall = std::max(2, samples(kFallMs));
    // bins of about 5.9 Hz at any rate
    fSize = 1024;
    while (fSize < sampleRate / 48000.0 * 8192.0 * 0.75 || fSize < fall + samples(kRiseMs))
        fSize *= 2;
    fBinStep = 2.0 * M_PI / fSize;
    fReadyAfter = samples(kReadyMs);
    fErrorCoeff = 1.0 - std::exp(-fHop / (kErrorMs * 0.001 * sampleRate));

    fFft = std::make_unique<audiofft::AudioFFT>();
    fFft->init(static_cast<size_t>(fSize));
    for (int i = 0; i < kWindows; ++i)
    {
        const int rise = samples(kRiseMs) >> i, length = fall + rise;
        Window& w = fWindows[static_cast<size_t>(i)];
        w.shape.resize(static_cast<size_t>(length));
        for (int n = 0; n < length; ++n)
            w.shape[static_cast<size_t>(length - 1 - n)] = static_cast<float>(windowAt(n, fall, rise));
        w.table.resize(static_cast<size_t>((kFine + 1) * 4 * kRow));
        // a partial at bin f, about the read point: sum of window(n) e^(-j (k - f) step (origin - n))
        auto transform = [&](double x) {
            return std::polar(1.0, -x * fBinStep * fOrigin) * windowSum(fall, rise, x * fBinStep);
        };
        for (int o = 0; o <= kFine; ++o)
            for (int k = 0; k < kRow; ++k)
            {
                const double x = k - kReach + 0.5 - static_cast<double>(o) / kFine;
                const Complex level = transform(x);
                const Complex slope = Complex(0.0, 1.0) * (transform(x + 1e-3) - transform(x - 1e-3)) / 2e-3;
                float* const at = w.table.data() + (o * 4) * kRow + k;
                at[0] = static_cast<float>(level.real());
                at[kRow] = static_cast<float>(level.imag());
                at[2 * kRow] = static_cast<float>(slope.real());
                at[3 * kRow] = static_cast<float>(slope.imag());
            }
        w.gain = static_cast<float>(std::abs(transform(0.0)));
    }

    const auto size = static_cast<size_t>(fSize), bins = size / 2 + 1, segment = static_cast<size_t>(2 * fHop);
    fRing.assign(size, 0.0f);
    fTime.assign(size, 0.0f);
    for (std::vector<float>* v : { &fRe, &fIm, &fPower, &fShiftRe, &fShiftIm })
        v->assign(bins, 0.0f);
    fRestRe.assign(bins + 2 * kReach + 2, 0.0f);
    fRestIm.assign(bins + 2 * kReach + 2, 0.0f);
    for (int v = 0; v < fNumVoices; ++v)
        fVoices[static_cast<size_t>(v)].out.assign(segment, 0.0f);
    fSound.assign(segment, 0.0f);
    fLanes.assign(segment * kLanes, 0.0f);
    fFade.resize(segment);
    for (size_t i = 0; i < segment; ++i)
        fFade[i] = static_cast<float>(0.5 - 0.5 * std::cos(M_PI * (static_cast<double>(i) + 0.5) / fHop));
    fTracks.reserve(kMaxPartials);
    fOrder.reserve(kMaxPartials);
    reset();
}

void PartialModel::reset()
{
    std::fill(fRing.begin(), fRing.end(), 0.0f);
    for (Voice& voice : fVoices)
    {
        std::fill(voice.out.begin(), voice.out.end(), 0.0f);
        voice.now = 0.0f;
    }
    fWrite = 0;
    fCount = 0;
    fHopDone = false;
    struck(kLongAgo);
}

int PartialModel::topBin() const
{
    return std::min(fSize / 2 - 16, static_cast<int>(kTopHz / fSampleRate * fSize));
}

void PartialModel::struck(int since)
{
    fTracks.clear();
    fSince = since;
    fHops = 0;
    fError = fEnergy = fErrorDb = 0.0;
    for (int v = 0; v < fNumVoices; ++v)
        stop(v);
}

void PartialModel::hop()
{
    fCount = 0;
    for (int v = 0; v < fNumVoices; ++v)
    {
        std::vector<float>& out = fVoices[static_cast<size_t>(v)].out;
        std::copy(out.begin() + fHop, out.end(), out.begin());
        std::fill(out.begin() + fHop, out.end(), 0.0f);
    }
    // not wanted, or too soon after an attack to tell anything (it takes about ten hops to be ready)
    if (!fListening || fSince < fReadyAfter - 12 * fHop)
        return;
    analyze();
    for (int v = 0; v < fNumVoices; ++v)
    {
        Voice& voice = fVoices[static_cast<size_t>(v)];
        if (voice.align)
        {
            // a tap `delay` late when the read point plays has each partial at the phase it had then
            for (Partial& p : fTracks)
                p.turn[static_cast<size_t>(v)] = std::remainder(fBinStep * p.bin * (latency() - voice.alignDelay), 2.0 * M_PI);
            voice.align = false;
            voice.sounding = true;
        }
        if (voice.sounding)
            synthesize(v);
    }
}

void PartialModel::analyze()
{
    ++fHops;
    size_t w = 0;
    while (w + 1 < kWindows && static_cast<int>(fWindows[w].shape.size()) - fRead / 4 > fSince)
        ++w;
    fWindow = &fWindows[w];
    fSeparation = kSeparation * static_cast<double>(fWindows[0].shape.size()) / static_cast<double>(fWindow->shape.size());

    // the window's samples, the read point first, what's before it at the end (time 0 is the read point)
    const auto length = static_cast<int>(fWindow->shape.size());
    const float* const shape = fWindow->shape.data();
    const size_t mask = fRing.size() - 1;
    std::fill(fTime.begin(), fTime.end(), 0.0f);
    const size_t oldest = fWrite - static_cast<size_t>(length);
    const int before = length - 1 - fOrigin;
    for (int i = 0; i < before; ++i)
        fTime[static_cast<size_t>(fSize - before + i)] = fRing[(oldest + static_cast<size_t>(i)) & mask] * shape[i];
    for (int i = before; i < length; ++i)
        fTime[static_cast<size_t>(i - before)] = fRing[(oldest + static_cast<size_t>(i)) & mask] * shape[i];
    fFft->fft(fTime.data(), fRe.data(), fIm.data());

    const int bins = fSize / 2 + 1;
    std::fill(fRestRe.begin(), fRestRe.end(), 0.0f);
    std::fill(fRestIm.begin(), fRestIm.end(), 0.0f);
    std::copy(fRe.begin(), fRe.end(), fRestRe.begin() + kReach);
    std::copy(fIm.begin(), fIm.end(), fRestIm.begin() + kReach);
    const auto heard = static_cast<size_t>(topBin()) + 13;
    for (size_t k = 0; k < heard; ++k)
        fPower[k] = fRe[k] * fRe[k] + fIm[k] * fIm[k];
    const float loudest = *std::max_element(fPower.begin(), fPower.begin() + static_cast<std::ptrdiff_t>(heard));
    if (loudest < 1e-10f)
    {
        fTracks.clear();
        fError = fEnergy = fErrorDb = 0.0;
        return;
    }
    const double floor = std::sqrt(static_cast<double>(loudest)) * std::pow(10.0, kFloorDb / 20.0);

    // the partials it knows, a hop later: at the frequency the last fit found, decayed as they were
    for (Partial& p : fTracks)
    {
        p.bin = std::clamp(p.bin + std::clamp(p.drift().imag(), -0.3, 0.3), 2.0, bins - 4.0);
        p.level *= std::polar(std::exp(p.decay * fHop), fBinStep * p.bin * fHop);
        p.slope = p.level * (p.decay / fBinStep);
        ++p.age;
        row(p.bin);
        subtract(static_cast<int>(std::lround(p.bin)), p.level, p.slope);
    }
    sortByLevel();
    for (const int i : fOrder)
        fit(fTracks[static_cast<size_t>(i)]);
    find(floor);
    prune(floor);

    for (Partial& p : fTracks)
    {
        p.decay = std::clamp(p.drift().real(), -3.0, 3.0) * fBinStep;
        for (int v = 0; v < fNumVoices; ++v)
        {
            double& turn = p.turn[static_cast<size_t>(v)];
            turn = std::remainder(turn + fBinStep * (fVoices[static_cast<size_t>(v)].ratio - 1.0) * p.bin * fHop, 2.0 * M_PI);
        }
    }
    judge();
}

// A partial's rows of the table at a frequency (its level's and its slope's, real and imaginary)
void PartialModel::row(double bin)
{
    const double at = (bin - static_cast<double>(std::lround(bin)) + 0.5) * kFine;
    const int o = std::clamp(static_cast<int>(at), 0, kFine - 1);
    const float t = static_cast<float>(at - o);
    const float* const a = fWindow->table.data() + (o * 4) * kRow;
    const float* const b = a + 4 * kRow;
    for (int i = 0; i < kRow; ++i)
    {
        const auto n = static_cast<size_t>(i);
        fLevelRe[n] = a[i] + t * (b[i] - a[i]);
        fLevelIm[n] = a[i + kRow] + t * (b[i + kRow] - a[i + kRow]);
        fSlopeRe[n] = a[i + 2 * kRow] + t * (b[i + 2 * kRow] - a[i + 2 * kRow]);
        fSlopeIm[n] = a[i + 3 * kRow] + t * (b[i + 3 * kRow] - a[i + 3 * kRow]);
    }
}

// Takes a partial (its rows ready) out of the rest
void PartialModel::subtract(int bin, std::complex<double> level, std::complex<double> slope)
{
    const auto ar = static_cast<float>(level.real()), ai = static_cast<float>(level.imag());
    const auto cr = static_cast<float>(slope.real()), ci = static_cast<float>(slope.imag());
    float re[kRow], im[kRow];
    for (int i = 0; i < kRow; ++i)
    {
        const auto n = static_cast<size_t>(i);
        re[i] = ar * fLevelRe[n] - ai * fLevelIm[n] + cr * fSlopeRe[n] - ci * fSlopeIm[n];
        im[i] = ar * fLevelIm[n] + ai * fLevelRe[n] + cr * fSlopeIm[n] + ci * fSlopeRe[n];
    }
    float* const restRe = fRestRe.data() + bin; // (the margin of kReach is where bins under 0 land)
    float* const restIm = fRestIm.data() + bin;
    for (int i = 0; i < kRow; ++i)
        restRe[i] -= re[i];
    for (int i = 0; i < kRow; ++i)
        restIm[i] -= im[i];
    // its mirror image at the negative frequency: what falls at bin -b belongs, conjugated, to b
    for (int i = 0; i <= kReach - bin; ++i)
    {
        const auto mirrored = static_cast<size_t>(2 * kReach - bin - i);
        fRestRe[mirrored] -= re[i];
        fRestIm[mirrored] += im[i];
    }
}

// A partial's level and slope from what the others leave of the bins around it (two unknowns, least squares)
void PartialModel::fit(Partial& p)
{
    const auto bin = static_cast<int>(std::lround(p.bin));
    row(p.bin);
    double levelRe = 0.0, levelIm = 0.0, slopeRe = 0.0, slopeIm = 0.0, ll = 0.0, ss = 0.0, lsRe = 0.0, lsIm = 0.0;
    for (int i = kReach - kFit; i <= kReach + kFit; ++i)
    {
        const auto n = static_cast<size_t>(i);
        const double x = fRestRe[static_cast<size_t>(bin + i)], y = fRestIm[static_cast<size_t>(bin + i)];
        const double lr = fLevelRe[n], li = fLevelIm[n], sr = fSlopeRe[n], si = fSlopeIm[n];
        levelRe += x * lr + y * li;
        levelIm += y * lr - x * li;
        slopeRe += x * sr + y * si;
        slopeIm += y * sr - x * si;
        ll += lr * lr + li * li;
        ss += sr * sr + si * si;
        lsRe += lr * sr + li * si;
        lsIm += lr * si - li * sr;
    }
    const Complex onLevel(levelRe, levelIm), onSlope(slopeRe, slopeIm), cross(lsRe, lsIm);
    const double det = ll * ss - std::norm(cross);
    Complex level, slope;
    if (det > 1e-5 * ll * ss)
    {
        level = (onLevel * ss - cross * onSlope) / det;
        slope = (onSlope * ll - std::conj(cross) * onLevel) / det;
    }
    else
        level = onLevel / ll;
    p.level += level;
    p.slope += slope;
    subtract(bin, level, slope);
    // a new one's frequency is only roughly known: put right at once (later ones a hop at a time, analyze())
    if (p.age < 2 && std::norm(p.level) > 1e-30)
    {
        const double move = std::clamp(p.drift().imag(), -0.3, 0.3);
        Complex left = p.slope - p.level * Complex(0.0, move);
        const double steep = std::abs(left / p.level);
        if (steep > 3.0)
            left *= 3.0 / steep;
        subtract(bin, -p.level, -p.slope);
        p.bin = std::clamp(p.bin + move, 2.0, fSize / 2 - 3.0);
        p.slope = left;
        row(p.bin);
        subtract(static_cast<int>(std::lround(p.bin)), p.level, p.slope);
    }
}

// New partials: peaks of what the known ones leave
void PartialModel::find(double floor)
{
    const int top = topBin();
    const auto lowest = static_cast<float>(floor * floor);
    const float stands = static_cast<float>(std::pow(10.0, kNewDb / 10.0));
    const size_t known = fTracks.size();
    for (int k = 3; k < top && fTracks.size() < static_cast<size_t>(kMaxPartials); ++k)
    {
        const float here = rest(k);
        if (here < lowest || here < rest(k - 1) || here <= rest(k + 1) || here < rest(k - 2) || here < rest(k + 2))
            continue;
        const auto around = fPower.begin();
        if (here < stands * *std::max_element(around + std::max(0, k - 12), around + k + 13))
            continue;
        double nearest = 1e9;
        std::array<double, kMaxVoices> turn {};
        for (size_t i = 0; i < known; ++i)
        {
            const double off = std::fabs(fTracks[i].bin - k);
            if (off < nearest)
            {
                nearest = off;
                turn = fTracks[i].turn; // it was moved along with this one until now
            }
        }
        if (nearest < fSeparation)
            continue;
        const float a = std::log(rest(k - 1) + 1e-20f), b = std::log(here), c = std::log(rest(k + 1) + 1e-20f);
        Partial p;
        p.bin = k + std::clamp(0.5 * (a - c) / (a - 2.0 * b + c - 1e-9), -0.5, 0.5);
        p.turn = turn;
        fTracks.push_back(p);
    }
    if (fTracks.size() == known)
        return;
    // they and those they share bins with are fitted again
    sortByLevel();
    size_t touched = 0;
    for (const int i : fOrder)
    {
        const Partial& p = fTracks[static_cast<size_t>(i)];
        const bool isNew = static_cast<size_t>(i) >= known;
        if (isNew || std::any_of(fTracks.begin() + static_cast<std::ptrdiff_t>(known), fTracks.end(),
                                 [&p](const Partial& q) { return std::fabs(q.bin - p.bin) < 2 * kFit + 2; }))
            fOrder[touched++] = i;
    }
    for (int pass = 0; pass < 2; ++pass)
        for (size_t i = 0; i < touched; ++i)
            fit(fTracks[static_cast<size_t>(fOrder[i])]);
}

// Lets go of the partials that faded or ran into a louder one
void PartialModel::prune(double floor)
{
    std::sort(fTracks.begin(), fTracks.end(), [](const Partial& a, const Partial& b) { return a.bin < b.bin; });
    for (size_t i = 0; i < fTracks.size(); ++i)
    {
        Partial& p = fTracks[i];
        // (written so that a level that isn't a number goes too)
        p.gone = !(std::abs(p.level) * fWindow->gain >= 0.5 * floor);
        if (i > 0 && !p.gone && !fTracks[i - 1].gone && p.bin - fTracks[i - 1].bin < 0.75 * fSeparation)
            (std::norm(p.level) < std::norm(fTracks[i - 1].level) ? p : fTracks[i - 1]).gone = true;
    }
    size_t kept = 0;
    for (size_t i = 0; i < fTracks.size(); ++i)
    {
        const Partial p = fTracks[i];
        if (p.gone)
        {
            row(p.bin);
            subtract(static_cast<int>(std::lround(p.bin)), -p.level, -p.slope); // back into the rest
        }
        else
            fTracks[kept++] = p;
    }
    fTracks.resize(kept);
}

void PartialModel::sortByLevel()
{
    fOrder.resize(fTracks.size());
    for (size_t i = 0; i < fOrder.size(); ++i)
        fOrder[i] = static_cast<int>(i);
    std::sort(fOrder.begin(), fOrder.end(), [this](int a, int b) {
        return std::norm(fTracks[static_cast<size_t>(a)].level) > std::norm(fTracks[static_cast<size_t>(b)].level);
    });
}

void PartialModel::sound(int voice, int first, int count)
{
    const bool turned = voice >= 0;
    const size_t v = turned ? static_cast<size_t>(voice) : 0;
    const double ratio = turned ? fVoices[v].ratio : 1.0;
    // each partial a phasor turning (and decaying) sample by sample, eight at a time
    int n = 0;
    for (const Partial& p : fTracks)
    {
        const double step = fBinStep * p.bin * ratio;
        if (step > 0.95 * M_PI)
            continue;
        // (ahead of the read point a level that grows would run away)
        const double decay = turned ? p.decay : std::min(p.decay, 0.0);
        const Complex at = 2.0 * p.level * std::polar(std::exp(decay * first), step * first + (turned ? p.turn[v] : 0.0));
        const Complex by = std::polar(std::exp(decay), step);
        const auto i = static_cast<size_t>(n++);
        fSpinRe[i] = static_cast<float>(at.real());
        fSpinIm[i] = static_cast<float>(at.imag());
        fStepRe[i] = static_cast<float>(by.real());
        fStepIm[i] = static_cast<float>(by.imag());
    }
    for (int i = n; i < n + kLanes; ++i)
        fSpinRe[static_cast<size_t>(i)] = fSpinIm[static_cast<size_t>(i)] = fStepRe[static_cast<size_t>(i)] =
            fStepIm[static_cast<size_t>(i)] = 0.0f;
    std::fill(fLanes.begin(), fLanes.begin() + count * kLanes, 0.0f);
    for (int from = 0; from < n; from += kLanes)
    {
        float re[kLanes], im[kLanes], stepRe[kLanes], stepIm[kLanes];
        for (int l = 0; l < kLanes; ++l)
        {
            const auto i = static_cast<size_t>(from + l);
            re[l] = fSpinRe[i];
            im[l] = fSpinIm[i];
            stepRe[l] = fStepRe[i];
            stepIm[l] = fStepIm[i];
        }
        float* sum = fLanes.data();
        for (int s = 0; s < count; ++s, sum += kLanes)
            for (int l = 0; l < kLanes; ++l)
            {
                sum[l] += re[l];
                const float next = re[l] * stepRe[l] - im[l] * stepIm[l];
                im[l] = re[l] * stepIm[l] + im[l] * stepRe[l];
                re[l] = next;
            }
    }
    for (int s = 0; s < count; ++s)
    {
        float sum = 0.0f;
        for (int l = 0; l < kLanes; ++l)
            sum += fLanes[static_cast<size_t>(s * kLanes + l)];
        fSound[static_cast<size_t>(s)] = sum;
    }
}

// How well it foretells the newest samples, which the window hardly shows the fit
void PartialModel::judge()
{
    const int count = std::min(2 * fHop, fRead + 1);
    sound(-1, fOrigin - (count - 1), count);
    const size_t mask = fRing.size() - 1;
    double error = 0.0, energy = 0.0;
    for (int i = 0; i < count; ++i)
    {
        const double x = fRing[(fWrite - static_cast<size_t>(count - i)) & mask];
        const double off = x - static_cast<double>(fSound[static_cast<size_t>(i)]);
        error += off * off;
        energy += x * x;
    }
    fError += (error - fError) * fErrorCoeff;
    fEnergy += (energy - fEnergy) * fErrorCoeff;
    fErrorDb = fEnergy > 1e-12 ? 10.0 * std::log10(fError / fEnergy + 1e-9) : 0.0;
}

// The shifted sound about the read point, faded into the last hop's
void PartialModel::synthesize(int voice)
{
    const auto v = static_cast<size_t>(voice);
    const double ratio = fVoices[v].ratio;
    const int segment = 2 * fHop, first = 1 - fHop, bins = fSize / 2 + 1;
    sound(voice, first, segment);

    // the rest, each stretch moved and turned with its partial
    std::fill(fShiftRe.begin(), fShiftRe.end(), 0.0f);
    std::fill(fShiftIm.begin(), fShiftIm.end(), 0.0f);
    int low = 0;
    for (size_t i = 0; i < fTracks.size(); ++i)
    {
        const Partial& p = fTracks[i];
        const int high = i + 1 < fTracks.size() ? static_cast<int>(std::lround(0.5 * (p.bin + fTracks[i + 1].bin))) : bins;
        const auto move = static_cast<int>(std::lround((ratio - 1.0) * p.bin));
        const auto re = static_cast<float>(std::cos(p.turn[v])), im = static_cast<float>(std::sin(p.turn[v]));
        const int from = std::max(low, -move), to = std::min(high, bins - std::max(0, move));
        const float* const restRe = fRestRe.data() + kReach;
        const float* const restIm = fRestIm.data() + kReach;
        for (int k = from; k < to; ++k)
        {
            fShiftRe[static_cast<size_t>(k + move)] += restRe[k] * re - restIm[k] * im;
            fShiftIm[static_cast<size_t>(k + move)] += restRe[k] * im + restIm[k] * re;
        }
        low = high;
    }
    fShiftIm.front() = fShiftIm.back() = 0.0f;
    fFft->ifft(fTime.data(), fShiftRe.data(), fShiftIm.data());

    // (the partials come out as they were; the rest still has the window on it)
    const auto length = static_cast<int>(fWindow->shape.size());
    for (int i = 0; i < segment; ++i)
    {
        const int t = first + i;
        const float window = std::max(fWindow->shape[static_cast<size_t>(length - 1 - fOrigin + t)], 0.05f);
        const float rest = fTime[static_cast<size_t>(t < 0 ? t + fSize : t)] / window;
        fVoices[v].out[static_cast<size_t>(i)] += (fSound[static_cast<size_t>(i)] + rest) * fFade[static_cast<size_t>(i)];
    }
}

} // namespace lunarrig
