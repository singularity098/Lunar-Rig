// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/dsp/PerformedTone.hpp"

#include "engine/dsp/InstrumentFiles.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace lunarrig {

namespace {

constexpr double kBodyLow = 60.0, kBodyStep = 20.0; // Hz, cents: prepare_instruments.py's
constexpr double kTwoPi = 6.283185307179586;
constexpr float kNoiseFloorDb = -120.0f;

double midiHz(double midi) { return 440.0 * std::exp2((midi - 69.0) / 12.0); }

float gainOf(float db) { return std::exp2(db * 0.16609640474436813f); }

} // namespace

const PerformanceData& PerformanceData::builtin(const char* id)
{
    struct Named {
        const char* id;
        PerformanceData data;
        explicit Named(const char* name)
            : id(name)
        {
            const EmbeddedFile file = builtinInstrument(name);
            data.load(file.data, file.size);
        }
    };
    static const Named all[] = { Named("violin"), Named("viola"), Named("cello"), Named("bass"), Named("trumpet"), Named("harmon"), Named("straight"),
                                 Named("tenor"), Named("tenorvib"), Named("alto"), Named("baritone"), Named("soprano"), Named("sopranovib"),
                                 Named("flute"), Named("flutevib"), Named("piccolo"), Named("altoflute"), Named("bassflute"),
                                 Named("clarinet"), Named("clarinetplay"), Named("altoclarinet"), Named("bassclarinet"),
                                 Named("harmonica"), Named("harmonicavib"), Named("chromatic"), Named("chromaticvib"), Named("accordion"),
                                 Named("piccolotrumpet"), Named("flugelhorn"), Named("horn"), Named("hornmute"), Named("trombone"),
                                 Named("basstrombone"), Named("tuba"), Named("harmonlow"), Named("straightlow"), Named("straighttuba") };
    for (const Named& named : all)
        if (std::strcmp(named.id, id) == 0)
            return named.data;
    static const PerformanceData none;
    return none;
}

void PerformanceData::load(const unsigned char* bytes, size_t size)
{
    fClips.clear();
    fAnchors.clear();
    fBody.clear();
    size_t at = 0;
    const auto left = [&](size_t n) { return size - at >= n; };
    const auto u16 = [&](size_t p) { return static_cast<int>(bytes[p] | (bytes[p + 1] << 8)); };
    if (!bytes || size < 8 || std::memcmp(bytes, "LRPT", 4) != 0 || u16(4) != 1)
        return;
    const int count = u16(6);
    at = 8;
    std::vector<Clip> clips;
    for (int c = 0; c < count; ++c)
    {
        if (!left(8))
            return;
        Clip clip;
        clip.midi = bytes[at];
        clip.dynamic = static_cast<float>(bytes[at + 1]) / 255.0f;
        clip.harmonics = bytes[at + 2];
        clip.frames = u16(at + 4);
        at += 8;
        const auto n = static_cast<size_t>(clip.harmonics), frames = static_cast<size_t>(clip.frames);
        if (clip.harmonics < 1 || clip.harmonics > kMaxHarmonics || !left(2 * n + frames * (3 + n)))
            return;
        for (size_t h = 0; h < n; ++h)
        {
            clip.tone[h] = -0.5f * static_cast<float>(bytes[at + h]);
            clip.noise[h] = -0.5f * static_cast<float>(bytes[at + n + h]);
        }
        at += 2 * n;
        const auto* motion = reinterpret_cast<const int8_t*>(bytes + at);
        if (frames > 0)
        {
            clip.pitch = motion;
            clip.level = motion + frames;
            clip.hiss = motion + 2 * frames;
            clip.deviation = motion + 3 * frames;
        }
        at += frames * (3 + n);
        if (!clips.empty() && clip.midi < clips.back().midi)
            return;
        clips.push_back(clip);
    }
    if (!left(2))
        return;
    const auto body = static_cast<size_t>(u16(at));
    at += 2;
    if (!left(body))
        return;
    for (size_t k = 0; k < body; ++k)
        fBody.push_back(0.1f * static_cast<float>(static_cast<int8_t>(bytes[at + k])));
    // the notes' own spectra: without the body's response, which is added back at the pitch that's played
    for (Clip& clip : clips)
        for (int h = 0; h < clip.harmonics; ++h)
        {
            const float at0 = this->body(midiHz(clip.midi) * (h + 1));
            clip.tone[static_cast<size_t>(h)] -= at0;
            clip.noise[static_cast<size_t>(h)] -= at0;
        }
    fClips = std::move(clips);
    for (size_t c = 0; c < fClips.size(); ++c)
        if (c == 0 || fClips[c].midi != fClips[c - 1].midi)
            fAnchors.push_back(c);
    fAnchors.push_back(fClips.size());
}

float PerformanceData::body(double hz) const
{
    if (fBody.size() < 2)
        return 0.0f;
    const double p = std::clamp(std::log2(std::max(1.0, hz) / kBodyLow) * 1200.0 / kBodyStep, 0.0, static_cast<double>(fBody.size()) - 1.001);
    const auto k = static_cast<size_t>(p);
    const auto t = static_cast<float>(p - static_cast<double>(k));
    return fBody[k] + (fBody[k + 1] - fBody[k]) * t;
}

// One recorded pitch's tone at a dynamic, between (or past) its layers. An instrument with a body keeps each
// harmonic's own level at another pitch (it's the string's); one without keeps the spectrum's shape over frequency (the
// bell's).
void PerformanceData::layer(size_t anchor, double midi, float dynamic, int count, float* tone, float* noise) const
{
    const size_t first = fAnchors[anchor], last = fAnchors[anchor + 1] - 1;
    size_t k = first;
    while (k + 1 < last && fClips[k + 1].dynamic < dynamic)
        ++k;
    const Clip& a = fClips[k];
    const Clip& b = fClips[std::min(k + 1, last)];
    const float span = b.dynamic - a.dynamic;
    const float t = span > 0.01f ? std::clamp((dynamic - a.dynamic) / span, -0.35f, 1.25f) : 0.0f;
    const float ratio = hasBody() ? 1.0f : static_cast<float>(std::exp2((midi - a.midi) / 12.0));
    const int top = std::min(a.harmonics, b.harmonics);
    for (int h = 0; h < count; ++h)
    {
        const float at = std::max(0.0f, static_cast<float>(h + 1) * ratio - 1.0f);
        const int i = std::min(static_cast<int>(at), top - 1), j = std::min(i + 1, top - 1);
        const float u = std::min(at - static_cast<float>(i), 1.0f);
        const float past = std::max(0.0f, at - static_cast<float>(top - 1)); // harmonics above the recorded ones: fading on
        const auto mix = [&](const std::array<float, kMaxHarmonics>& p, const std::array<float, kMaxHarmonics>& q) {
            const auto x = static_cast<size_t>(i), y = static_cast<size_t>(j);
            const float low = p[x] + (p[y] - p[x]) * u, high = q[x] + (q[y] - q[x]) * u;
            return low + (high - low) * t - past;
        };
        tone[h] = mix(a.tone, b.tone);
        noise[h] = mix(a.noise, b.noise);
    }
}

void PerformanceData::tone(double midi, float dynamic, int count, float* tone, float* noise) const
{
    count = std::clamp(count, 0, kMaxHarmonics);
    if (fAnchors.size() < 2)
    {
        std::fill(tone, tone + count, kNoiseFloorDb);
        std::fill(noise, noise + count, kNoiseFloorDb);
        return;
    }
    const size_t anchors = fAnchors.size() - 1;
    size_t low = 0;
    while (low + 2 < anchors && fClips[fAnchors[low + 1]].midi <= midi)
        ++low;
    const size_t high = std::min(low + 1, anchors - 1);
    const double from = fClips[fAnchors[low]].midi, to = fClips[fAnchors[high]].midi;
    const auto t = static_cast<float>(to > from ? std::clamp((midi - from) / (to - from), 0.0, 1.0) : 0.0);
    layer(low, midi, dynamic, count, tone, noise);
    if (t > 0.0f)
    {
        std::array<float, kMaxHarmonics> tone2, noise2;
        layer(high, midi, dynamic, count, tone2.data(), noise2.data());
        for (int h = 0; h < count; ++h)
        {
            tone[h] += (tone2[static_cast<size_t>(h)] - tone[h]) * t;
            noise[h] += (noise2[static_cast<size_t>(h)] - noise[h]) * t;
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------

void PerformedTone::prepare(double sampleRate, float spread, bool pulse, uint32_t seed)
{
    fSampleRate = sampleRate;
    fRandom = seed * 2654435761u + 1u;
    uint32_t r = seed ^ 0x9e3779b9u;
    const auto next = [&r] {
        r ^= r << 13;
        r ^= r >> 17;
        r ^= r << 5;
        return static_cast<double>(r) / 4294967296.0;
    };
    for (size_t h = 0; h < kHarmonics; ++h)
    {
        // a bowed string's phases, turned about by the body; brass keeps them near in line, the highest a little behind
        const double phase = pulse ? 0.012 * static_cast<double>(h * h) : next();
        fOffsetCos[h] = static_cast<float>(std::cos(kTwoPi * phase));
        fOffsetSin[h] = static_cast<float>(std::sin(kTwoPi * phase));
        const double side = spread * std::min(1.0, 0.25 * static_cast<double>(h)) * (2.0 * next() - 1.0);
        fPanLeft[h] = static_cast<float>(std::sqrt(1.0 - side));
        fPanRight[h] = static_cast<float>(std::sqrt(1.0 + side));
        fSeeds[h] = static_cast<uint32_t>(next() * 4294967295.0) | 1u;
    }
    fBlendStep = static_cast<float>(kBlock / (0.03 * sampleRate));
    reset();
}

void PerformedTone::setInstrument(const PerformanceData* tone, const PerformanceData* motion)
{
    fTone = tone;
    if (motion != fMotion)
    {
        fMotion = motion;
        fClip = nullptr;
    }
}

void PerformedTone::reset()
{
    fClip = nullptr;
    fPos = 0.0;
    fDirection = 1.0;
    fBlend = 1.0f;
    fPhase = 0.0;
    fActive = fCount = 0;
    fOldPitch = fNowPitch = fOldLevel = fNowLevel = fOldHiss = fNowHiss = 0.0f;
    for (Lanes* lanes : { &fOld, &fNow, &fAmp, &fAmpStep, &fNoiseAmp, &fNoiseStep, &fNoiseA, &fNoiseB, &fCos, &fSin })
        lanes->fill(0.0f);
}

void PerformedTone::start(double hz, float dynamic)
{
    if (!fMotion || fMotion->empty())
        return;
    // the recorded note nearest in pitch, then in dynamic; now and then its neighbour, so repeated notes differ
    const double midi = 69.0 + 12.0 * std::log2(std::max(20.0, hz) / 440.0);
    fRandom = fRandom * 1664525u + 1013904223u;
    const float whim = static_cast<float>(fRandom >> 16) / 65536.0f;
    const PerformanceData::Clip* best = nullptr;
    float distance = 1e9f;
    for (const PerformanceData::Clip& clip : fMotion->clips())
    {
        if (clip.frames < 100)
            continue;
        const float d = static_cast<float>(std::fabs(midi - clip.midi)) + 3.0f * std::fabs(dynamic - clip.dynamic)
                      + (&clip == fClip ? 4.0f * whim : 0.0f);
        if (d < distance)
        {
            distance = d;
            best = &clip;
        }
    }
    if (!best)
        return;
    fOld = fNow;
    fOldPitch = fNowPitch;
    fOldLevel = fNowLevel;
    fOldHiss = fNowHiss;
    fBlend = 0.0f;
    fClip = best;
    fPos = 0.0;
    fDirection = 1.0;
}

void PerformedTone::update(const Controls& controls)
{
    if (!fTone)
        return;
    const double hz = std::clamp(controls.hz, 20.0, 0.45 * fSampleRate);

    // the motion now: the clip's, over and over between its half second mark and its end
    if (fClip)
    {
        const int last = fClip->frames - 1;
        const double loop = std::min(50.0, 0.5 * last);
        fPos += fDirection * controls.rate * kBlock * PerformanceData::kFrameRate / fSampleRate;
        if (fPos >= last - 1)
        {
            fPos = last - 1;
            fDirection = -1.0;
        }
        else if (fDirection < 0.0 && fPos <= loop)
        {
            fPos = loop;
            fDirection = 1.0;
        }
        const auto k = static_cast<size_t>(fPos);
        const auto t = static_cast<float>(fPos - static_cast<double>(k));
        const auto read = [&](const int8_t* p) { return static_cast<float>(p[k]) + static_cast<float>(p[k + 1] - p[k]) * t; };
        fBlend = std::min(1.0f, fBlend + fBlendStep);
        const auto blend = [&](float from, float to) { return from + (to - from) * fBlend; };
        fNowPitch = blend(fOldPitch, 0.5f * read(fClip->pitch));
        // (the pedal's own envelope starts and ends notes: a recorded start only shapes it)
        fNowLevel = blend(fOldLevel, std::clamp(0.25f * read(fClip->level), -7.0f, 3.0f));
        fNowHiss = blend(fOldHiss, std::clamp(0.25f * read(fClip->hiss), -9.0f, 12.0f));
        const auto n = static_cast<size_t>(fClip->harmonics);
        const int8_t* a = fClip->deviation + k * n;
        const int8_t* b = a + n;
        for (size_t h = 0; h < kHarmonics; ++h)
        {
            // (harmonics the clip doesn't have move with ones it has)
            const size_t from = h < n ? h : n - 1 - (h - n) % std::max<size_t>(1, n / 2);
            fNow[h] = blend(fOld[h], 0.25f * (static_cast<float>(a[from]) + static_cast<float>(b[from] - a[from]) * t));
        }
    }

    const double sounding = hz * std::exp2(fNowPitch * controls.vibrato / 1200.0);
    const int count = std::clamp(static_cast<int>(std::min(16000.0, 0.45 * fSampleRate) / sounding), 1, kHarmonics);
    std::array<float, kHarmonics> tone, noise;
    fTone->tone(69.0 + 12.0 * std::log2(hz / 440.0), controls.dynamic, count, tone.data(), noise.data());
    // less vibrato moves the harmonics less, but bows and lips are never still
    const float swing = 0.4f + 0.6f * std::min(1.6f, controls.vibrato);
    float power = 1e-9f, noisePower = 0.0f;
    std::array<float, kHarmonics> amp {}, hiss {};
    for (int h = 0; h < count; ++h)
    {
        const auto i = static_cast<size_t>(h);
        const float body = fTone->body(sounding * (h + 1));
        amp[i] = gainOf(tone[i] + body + fNow[i] * swing);
        power += amp[i] * amp[i];
        hiss[i] = gainOf(noise[i] + body);
        noisePower += hiss[i] * hiss[i];
    }
    const float level = controls.gain * gainOf(fNowLevel) / std::sqrt(power);
    // (the noise's spread around a harmonic, a one-pole's; its gain makes the measured level: see render())
    const float coef = static_cast<float>(1.0 - std::exp(-kTwoPi * 0.3 * sounding / fSampleRate));
    fNoiseCoef = std::min(coef, 0.9f);
    float moment = controls.burst * gainOf(fNowHiss);
    if (moment > 1.0f)
    {
        const float steady = controls.noise * controls.noise * noisePower / power;
        moment = 1.0f + (moment - 1.0f) / std::sqrt(1.0f + moment * moment * steady / controls.mostNoise);
    }
    const float noiseGain = level * controls.noise * moment * 1.155f * std::sqrt(3.0f * (2.0f - fNoiseCoef) / fNoiseCoef);

    // exact phases again, each harmonic's from the fundamental's
    const double step = sounding / fSampleRate;
    const auto c1 = static_cast<float>(std::cos(kTwoPi * fPhase)), s1 = static_cast<float>(std::sin(kTwoPi * fPhase));
    const auto wc = static_cast<float>(std::cos(kTwoPi * step)), ws = static_cast<float>(std::sin(kTwoPi * step));
    float c = c1, s = s1, tc = wc, ts = ws;
    const int active = std::max(count, fCount);
    for (int h = 0; h < active; ++h)
    {
        const auto i = static_cast<size_t>(h);
        fCos[i] = c * fOffsetCos[i] - s * fOffsetSin[i];
        fSin[i] = s * fOffsetCos[i] + c * fOffsetSin[i];
        fTurnCos[i] = tc;
        fTurnSin[i] = ts;
        const float nc = c * c1 - s * s1, nt = tc * wc - ts * ws;
        s = s * c1 + c * s1;
        ts = ts * wc + tc * ws;
        c = nc;
        tc = nt;
        // (a harmonic that has just gone over the top fades out over the block)
        const bool in = h < count;
        fAmpStep[i] = ((in ? amp[i] * level : 0.0f) - fAmp[i]) / kBlock;
        fNoiseStep[i] = ((in ? hiss[i] * noiseGain : 0.0f) - fNoiseAmp[i]) / kBlock;
    }
    for (auto i = static_cast<size_t>(active); i < kHarmonics; ++i)
        fAmp[i] = fAmpStep[i] = fNoiseAmp[i] = fNoiseStep[i] = 0.0f;
    fCount = count;
    fActive = active;
    fPhase += step * kBlock;
    fPhase -= std::floor(fPhase);
}

void PerformedTone::render(float& left, float& right)
{
    // in whole vectors of eight, for the compiler
    const auto lanes = static_cast<size_t>((fActive + 7) & ~7);
    const float coef = fNoiseCoef;
    alignas(32) float sumLeft[8] {}, sumRight[8] {};
    for (size_t at = 0; at < lanes; at += 8)
    {
        for (size_t j = 0; j < 8; ++j)
        {
            const size_t h = at + j;
            uint32_t r = fSeeds[h];
            r ^= r << 13;
            r ^= r >> 17;
            r ^= r << 5;
            fSeeds[h] = r;
            const float a = static_cast<float>(static_cast<int32_t>(r) >> 16) * (1.0f / 32768.0f);
            const float b = static_cast<float>(static_cast<int32_t>(r << 16) >> 16) * (1.0f / 32768.0f);
            fNoiseA[h] += (a - fNoiseA[h]) * coef;
            fNoiseB[h] += (b - fNoiseB[h]) * coef;
            fAmp[h] += fAmpStep[h];
            fNoiseAmp[h] += fNoiseStep[h];
            const float y = (fAmp[h] + fNoiseAmp[h] * fNoiseA[h]) * fCos[h] + fNoiseAmp[h] * fNoiseB[h] * fSin[h];
            const float c = fCos[h] * fTurnCos[h] - fSin[h] * fTurnSin[h];
            fSin[h] = fSin[h] * fTurnCos[h] + fCos[h] * fTurnSin[h];
            fCos[h] = c;
            sumLeft[j] += y * fPanLeft[h];
            sumRight[j] += y * fPanRight[h];
        }
    }
    left = right = 0.0f;
    for (size_t j = 0; j < 8; ++j)
    {
        left += sumLeft[j];
        right += sumRight[j];
    }
}

} // namespace lunarrig
