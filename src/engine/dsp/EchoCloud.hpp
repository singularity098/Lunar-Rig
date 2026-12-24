// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/Diffuser.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace lunarrig {

// A sound's echoes strewn over a stretch of time with any envelope: every sample comes back as kEchoes copies, spread
// over the cloud's length at uneven places with random signs, as loud as the envelope is there. Fed to a Diffuser it's
// a dense burst of reverb shaped like the envelope, whatever is played, however fast, with nothing to detect:
//
// - rising, into a tank: a reverb that swells up behind each note (the Bloom Reverb),
// - level, then cut: a gated reverb's burst (the Gated Reverb), which is how the 80s' "non-linear" programs made it.
//
// A change of length or envelope is crossfaded. Real-time safe after prepare() (2026-12-24).
class EchoCloud {
public:
    static constexpr int kEchoes = 96;

    // Non-RT
    void prepare(double sampleRate, double maxMs)
    {
        fSampleRate = sampleRate;
        fLongest = maxMs / 1000.0 * sampleRate;
        fLines.prepare(2, static_cast<size_t>(std::ceil(fLongest)) + 8);
        fFadeStep = static_cast<float>(1.0 / (kFadeMs / 1000.0 * sampleRate));
        reset();
    }

    // RT. `envelope(place)` is the level at `place` (0..1) of the length; the cloud's
    // power is the same whatever its length and shape: a held sound comes out as loud as it went in
    template <class Envelope>
    void set(double ms, Envelope envelope)
    {
        const double length = std::min(ms / 1000.0 * fSampleRate, fLongest);
        double power = 0.0;
        uint32_t random = 0x2545f491u;
        for (int k = 0; k < kEchoes; ++k)
        {
            Echo& echo = fTarget[static_cast<size_t>(k)];
            // evenly strewn, but nowhere regular: one in each slot, somewhere in it
            random ^= random << 13;
            random ^= random >> 17;
            random ^= random << 5;
            const double place = (k + (random & 0xffff) / 65536.0) / kEchoes;
            const double level = std::max(0.0, static_cast<double>(envelope(place)));
            echo.delay = static_cast<int>(place * length);
            echo.gain = static_cast<float>((random & 0x10000) != 0 ? level : -level);
            power += level * level;
        }
        // (each echo goes into one of the diffuser's eight channels)
        const auto scale = static_cast<float>(std::sqrt(Diffuser::kChannels / std::max(power, 1e-9)));
        for (Echo& echo : fTarget)
            echo.gain *= scale;
        fPending = true;
        if (fFresh)
            take();
    }

    void reset()
    {
        fLines.reset();
        fFresh = true;
        take();
    }

    void process(float left, float right, Diffuser::Channels& out)
    {
        fFresh = false;
        if (fPending && fFade <= 0.0f)
        {
            fNext = fTarget;
            fFade = 1.0f;
            fPending = false;
        }
        fLines.write(0, left);
        fLines.write(1, right);
        read(fNow, out);
        if (fFade > 0.0f)
        {
            Diffuser::Channels next;
            read(fNext, next);
            for (size_t c = 0; c < out.size(); ++c)
                out[c] = out[c] * fFade + next[c] * (1.0f - fFade);
            fFade -= fFadeStep;
            if (fFade <= 0.0f)
            {
                fNow = fNext;
                fFade = 0.0f;
            }
        }
        fLines.advance();
    }

private:
    static constexpr double kFadeMs = 60.0;

    struct Echo {
        int delay = 0;
        float gain = 0.0f;
    };
    using Echoes = std::array<Echo, kEchoes>;

    void read(const Echoes& echoes, Diffuser::Channels& out) const
    {
        out.fill(0.0f);
        for (int k = 0; k < kEchoes; k += Diffuser::kChannels)
            for (int c = 0; c < Diffuser::kChannels; ++c)
            {
                // (each row of eight starts on the other side, so both sides reach every channel)
                const Echo& echo = echoes[static_cast<size_t>(k + c)];
                out[static_cast<size_t>(c)] += fLines.read((c + k / Diffuser::kChannels) & 1, echo.delay) * echo.gain;
            }
    }

    void take()
    {
        fNow = fTarget;
        fFade = 0.0f;
        fPending = false;
    }

    double fSampleRate = 48000.0;
    double fLongest = 1.0;
    DelayBank fLines;
    Echoes fNow {}, fNext {}, fTarget {};
    float fFade = 0.0f, fFadeStep = 0.0f;
    bool fPending = false;
    bool fFresh = true;
};

} // namespace lunarrig
