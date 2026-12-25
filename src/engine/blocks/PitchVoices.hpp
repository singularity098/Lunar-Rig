// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"
#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/CapoShifter.hpp"
#include "engine/dsp/PitchShifter.hpp" // semitonesToRatio()
#include "engine/dsp/Smoother.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

// What the pitch pedals share (PitchBlocks.cpp, LaserWhammyBlock.cpp, PlayedBlocks.cpp), besides the ChordShifter

namespace lunarrig {

// The capo's shifter as N voices, for what only ever shifts one note, or so little that it hardly splices (the Detune,
// the Arpeggiator, the Hard Tune, the Strum Machine's strings; the others' voices are the ChordShifter's, which costs
// more). Each is a CapoShifter run over a copy of its input a chunk at a time, both channels together (its splices are
// found from their mix, so they stay together). A voice turned off costs nothing and starts afresh when turned up.
template <int N>
class CapoVoices {
public:
    static constexpr uint32_t kChunk = 32;

    // Non-RT
    void prepare(double sampleRate)
    {
        for (CapoShifter& shifter : fShifters)
            shifter.prepare(sampleRate);
        reset();
    }

    // RT
    void reset()
    {
        for (int v = 0; v < N; ++v)
        {
            fShifters[v].reset();
            fIdle[v] = false;
            for (auto& channel : fOut[v])
                std::fill(std::begin(channel), std::end(channel), 0.0f);
        }
    }

    // RT: voice v over io[..][start, start + n) (n <= kChunk) at `ratio`; out() has the result. Inactive: silence.
    void run(int v, float* const* io, uint32_t numChannels, uint32_t start, uint32_t n, double ratio, bool active)
    {
        numChannels = std::min<uint32_t>(numChannels, 2);
        if (!active)
        {
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                std::fill(fOut[v][ch], fOut[v][ch] + n, 0.0f);
            fIdle[v] = true;
            return;
        }
        if (fIdle[v])
        {
            fShifters[v].reset();
            fIdle[v] = false;
        }
        float* out[2] = { fOut[v][0], fOut[v][1] };
        for (uint32_t ch = 0; ch < numChannels; ++ch)
            std::copy(io[ch] + start, io[ch] + start + n, out[ch]);
        fShifters[v].setRatio(ratio);
        fShifters[v].process(out, numChannels, n);
    }

    // RT: voice v's output for the chunk run() last did, sample k of it
    float out(int v, uint32_t ch, uint32_t k) const { return fOut[v][ch][k]; }

private:
    CapoShifter fShifters[N];
    float fOut[N][2][kChunk] {};
    bool fIdle[N] {};
};

// A low-pass on shifted voices, off at the top of its range
class VoiceTone {
public:
    void prepare(double sampleRate)
    {
        fSampleRate = sampleRate;
        update();
    }
    void setHz(float hz)
    {
        fHz = hz;
        update();
    }
    void reset()
    {
        for (Biquad& filter : fFilter)
            filter.reset();
    }
    float process(uint32_t ch, float x) { return fOn ? fFilter[ch].process(x) : x; }

private:
    void update()
    {
        fOn = fHz < 19900.0f;
        for (Biquad& filter : fFilter)
            filter.setLowPass(fSampleRate, std::min<double>(fHz, 0.45 * fSampleRate));
    }

    double fSampleRate = 48000.0;
    float fHz = 20000.0f;
    bool fOn = false;
    Biquad fFilter[2];
};

// How late the loudest of a pedal's voices comes, in samples (Block::lateness()); 0 while the dry guitar is as loud
template <int N>
double voicesLate(double sampleRate, const float (&levels)[N], const double (&ratios)[N], float dry)
{
    int loudest = 0;
    for (int v = 1; v < N; ++v)
        loudest = levels[v] > levels[loudest] ? v : loudest;
    return Block::leads(levels[loudest], dry) ? CapoShifter::attackDelay(sampleRate, ratios[loudest]) : 0.0;
}

// Where a treadle that shifts the pitch is left, for what the pedal reports: it's the last place it stood still for two
// seconds, since the host shouldn't be told of another latency with every push
class ParkedTreadle {
public:
    void prepare(double sampleRate) { fWait = static_cast<int>(2.0 * sampleRate); }
    void park(float position)
    {
        fParked = fSeen = position;
        fStill = 0;
    }
    void process(float position, uint32_t frames)
    {
        fStill = position == fSeen ? std::min(fStill + static_cast<int>(frames), 1 << 28) : 0;
        fSeen = position;
        if (fStill >= fWait)
            fParked = position;
    }
    float position() const { return fParked; }

private:
    int fWait = 96000, fStill = 0;
    float fSeen = 0.0f, fParked = 0.0f;
};

// A voice whose level is at zero (and staying there) needn't run
inline bool voiceAudible(const Smoother& level) { return level.target() > 0.0f || level.value() > 1e-4f; }

// The ratio for a shift that moves along a pedal or a glide: within half a cent of none it's none, so a voice at rest
// passes the guitar straight through
inline double movingRatio(double semitones) { return std::fabs(semitones) < 0.005 ? 1.0 : semitonesToRatio(semitones); }

// The same for a shift that also passes no shift on its way (a vibrato), or comes back to it for a moment (a dip): the
// guitar goes straight through only where it may rest. Elsewhere the voice stays on its tap, a hair off none: hopping
// to the direct sound and back is a splice each time, which bent a vibrato by a semitone.
class RestingRatio {
public:
    void reset() { fThrough = true; }
    // Off the direct sound now, before anything moves
    void leave() { fThrough = false; }
    double next(double semitones, bool mayRest)
    {
        if (std::fabs(semitones) >= 0.005)
            fThrough = false;
        else if (mayRest)
            fThrough = true;
        return fThrough ? 1.0 : semitones == 0.0 ? 1.0 + 1e-9 : semitonesToRatio(semitones);
    }

private:
    bool fThrough = true;
};

} // namespace lunarrig
