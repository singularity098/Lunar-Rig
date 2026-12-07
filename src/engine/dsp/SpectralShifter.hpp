// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <signalsmith-stretch.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <memory>

namespace xythos {

// The pitch blocks' HQ mode: spectral (STFT) pitch shifting with Signalsmith Stretch (MIT; vendored with our pitch
// accuracy fixes and asymmetric windows, deps/signalsmith-stretch/README.md). No splices, so no warble: much cleaner
// on single notes, fifths and octaves up, about as clean as the delay-line PitchVoice on octave-down chords, and no
// better two octaves down. The cost is latency (latency()) and CPU (about 1-2% of a core per voice and channel).
// One shifter is one voice (one ratio) for one or two channels; mono and stereo each have their own stretcher (a
// stereo one keeps the channels phase-locked), so a mono chain doesn't pay for two channels. Both are made in
// prepare(), so process() never allocates.
//
// The latency is a step of kHqLatenciesMs (Block.hpp, the "hqLatency" config; kHqSteps lists the same ones, which
// tests/HqPitchTests.cpp checks), and each step has its own window (hqStep()). The block (window) size is a trade: a
// longer one resolves low notes and chords better, a shorter one has less latency. An asymmetric window (its analysis peak near the newest input) keeps a long block's resolution
// for about half its latency. The computation is spread evenly over each interval (splitComputation), so a buffer
// never carries a whole FFT block's work at once (without it one voice's worst buffer took 30% to 190% of a 64-sample
// buffer's time); that adds one interval of latency. Each step was picked on the owner's recordings (2026-12-07;
// docs/Architecture.md 4.11, "HQ pitch shifting"). 150 ms is the original setting (symmetric 120 ms, interval 30 ms),
// kept so saved blocks sound as they did.
struct HqStep {
    int latencyMs;     // nominal, as the menu shows it
    double blockMs;    // the window
    double intervalMs; // the hop
    double asymmetry;  // 0 symmetric .. 1
};

// With the interval a quarter of the block, the latency is block x (1.25 - asymmetry), so each step's asymmetry is
// what makes its latency. Picked from windows of 30 to 140 ms at asymmetries up to 0.7 (above 0.6 shifts up lose
// clarity), on 12 of the owner's recordings shifted an octave down, a fifth up and an octave up, against the 150 ms
// step's output, and on a synthetic low E and open E chord an octave down; where both agreed, the closest on the
// recordings, else the one close on the recordings that kept chords and low notes much better.
inline constexpr HqStep kHqSteps[] = {
    { 25, 40.0, 10.0, 1.25 - 25.0 / 40.0 },
    { 40, 55.0, 13.75, 1.25 - 40.0 / 55.0 },
    { 60, 70.0, 17.5, 1.25 - 60.0 / 70.0 },
    { 75, 90.0, 22.5, 1.25 - 75.0 / 90.0 },
    { 150, 120.0, 30.0, 0.0 },
};

// The step for a latency of kHqLatenciesMs (the last one, 150 ms, for any other)
inline const HqStep& hqStep(int latencyMs)
{
    for (const HqStep& step : kHqSteps)
        if (step.latencyMs == latencyMs)
            return step;
    return kHqSteps[std::size(kHqSteps) - 1];
}

class SpectralShifter {
public:
    // Non-RT. Allocates.
    void prepare(double sampleRate, int latencyMs = 150)
    {
        const HqStep& step = hqStep(latencyMs);
        const int block = std::max(256, static_cast<int>(step.blockMs / 1000.0 * sampleRate));
        const int interval = std::max(64, static_cast<int>(step.intervalMs / 1000.0 * sampleRate));
        for (int k = 0; k < 2; ++k)
        {
            fStretch[k] = std::make_unique<Stretch>(0x5eed + k); // fixed seeds: the same output every run
            fStretch[k]->configure(k + 1, block, interval, true, static_cast<float>(step.asymmetry));
        }
        reset();
    }

    bool prepared() const { return fStretch[0] != nullptr; }

    // Samples the output trails the input by (the same for mono and stereo)
    uint32_t latency() const
    {
        return fStretch[0] ? static_cast<uint32_t>(fStretch[0]->inputLatency() + fStretch[0]->outputLatency()) : 0;
    }

    // Samples the shifter's processing point (where a new ratio takes effect) trails the input by
    uint32_t inputLatency() const { return fStretch[0] ? static_cast<uint32_t>(fStretch[0]->inputLatency()) : 0; }

    // RT
    void reset()
    {
        for (auto& stretch : fStretch)
            if (stretch)
                stretch->reset();
        fChannels = 0;
    }

    // RT. Takes effect at the shifter's processing point, inputLatency() behind the input it is given.
    void setRatio(double ratio) { fRatio = static_cast<float>(ratio); }

    // RT. n samples of 1 or 2 channels in, the shifted sound out (`in` and `out` must not overlap).
    void process(const float* const* in, float* const* out, uint32_t numChannels, uint32_t n)
    {
        if (!fStretch[0])
        {
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                std::fill(out[ch], out[ch] + n, 0.0f);
            return;
        }
        const int k = numChannels > 1 ? 1 : 0;
        if (static_cast<int>(numChannels) != fChannels)
        {
            // mono <-> stereo: the other stretcher starts afresh
            fStretch[k]->reset();
            fChannels = static_cast<int>(numChannels);
        }
        fStretch[k]->setTransposeFactor(fRatio);
        fStretch[k]->process(in, static_cast<int>(n), out, static_cast<int>(n));
    }

private:
    using Stretch = signalsmith::stretch::SignalsmithStretch<float>;
    std::array<std::unique_ptr<Stretch>, 2> fStretch;
    float fRatio = 1.0f;
    int fChannels = 0;
};

} // namespace xythos
