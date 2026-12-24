// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace lunarrig {

// What real players' notes are made of, measured from recordings (resources/instruments/<id>.bin, made by
// tools/prepare_instruments.py from CC0 recordings): for each recorded note the mean level of each harmonic and of the
// noise around it (its tone), and for some its motion: how pitch, loudness, noise and each harmonic moved, 100 times a
// second. No audio.
class PerformanceData {
public:
    static constexpr int kMaxHarmonics = 80;
    static constexpr double kFrameRate = 100.0;

    struct Clip {
        int midi = 60;
        float dynamic = 0.5f; // how loud it was played, 0..1
        int harmonics = 0;
        std::array<float, kMaxHarmonics> tone {};  // dB, less the body's response; the note's power is 1
        std::array<float, kMaxHarmonics> noise {}; // dB, the same way
        int frames = 0; // of motion; 0: none
        const int8_t* pitch = nullptr;     // 0.5 cent
        const int8_t* level = nullptr;     // 0.25 dB
        const int8_t* hiss = nullptr;      // 0.25 dB, the noise's level
        const int8_t* deviation = nullptr; // 0.25 dB, frames * harmonics
    };

    // The built-in ones: "violin", "viola", "cello", "bass", "trumpet", "harmon", "straight", "tenor",
    // "tenorvib" (motion), "alto", "baritone", "soprano", "sopranovib" (motion), "flute", "flutevib" (motion), "piccolo", "altoflute",
    // "bassflute", "clarinet", "clarinetplay" (motion), "altoclarinet", "bassclarinet". Non-RT the first time.
    static const PerformanceData& builtin(const char* id);

    // Parses a file's bytes, which must outlive this; nothing (empty()) if they make no sense. Non-RT.
    void load(const unsigned char* bytes, size_t size);

    bool empty() const { return fClips.empty(); }
    const std::vector<Clip>& clips() const { return fClips; }
    bool hasBody() const { return !fBody.empty(); }
    // The body's resonances at a frequency, dB (0 without a body)
    float body(double hz) const;

    // RT. A note's tone at a pitch and dynamic, in dB, between the recorded notes around it: `tone` and `noise` for
    // harmonics 1.. `count` (at most kMaxHarmonics)
    void tone(double midi, float dynamic, int count, float* tone, float* noise) const;

private:
    void layer(size_t anchor, double midi, float dynamic, int count, float* tone, float* noise) const;

    std::vector<Clip> fClips;         // by pitch, then dynamic
    std::vector<size_t> fAnchors;     // each pitch's first clip, and one past the last
    std::vector<float> fBody;         // dB, every kBodyStep cents from kBodyLow
};

// One player: plays notes at any pitch and dynamic with the tone and the motion of the recorded ones, by adding up
// sines, each with its own band of noise (so bow and breath noise follow the pitch). The sines' phases run on from note
// to note, so notes join, bend and slide without clicks.
class PerformedTone {
public:
    static constexpr int kHarmonics = PerformanceData::kMaxHarmonics;
    static constexpr int kBlock = 32; // samples between control updates

    struct Controls {
        double hz = 220.0;
        float gain = 0.0f;     // 0..1
        float dynamic = 0.5f;  // the tone's: soft and dark to loud and bright, 0..1
        float vibrato = 1.0f;  // the recorded vibrato's depth (1 = as played)
        float rate = 1.0f;     // the motion's speed (1 = as played)
        float noise = 1.0f;    // the bow's or breath's level (1 = as played)
        float burst = 1.0f;    // ... how many times that for a moment, as a note starts
        // the most such a moment, with the recorded player's own puffs, brings the noise to: its power against the
        // tone's. (Without it they added up to breath louder than the note, below the recorded notes above all.) The
        // noise's steady level is let be.
        float mostNoise = 1e9f;
    };

    // Non-RT. `spread` is how far the harmonics are spread across the stereo field, 0..1; `pulse` lines their phases up
    // (brass: a train of pulses); `seed` makes players differ
    void prepare(double sampleRate, float spread, bool pulse, uint32_t seed);
    // RT. What it plays with: a tone, and the clips whose motion it takes (usually the same)
    void setInstrument(const PerformanceData* tone, const PerformanceData* motion);
    // RT. Silence, from the start
    void reset();
    // RT. A new stroke or breath at this pitch: takes up the motion of a recorded note near it, from its start
    void start(double hz, float dynamic);
    // RT. The controls for the next kBlock samples, then render() that many times
    void update(const Controls& controls);
    void render(float& left, float& right);

private:
    using Lanes = std::array<float, kHarmonics>;

    double fSampleRate = 48000.0;
    const PerformanceData* fTone = nullptr;
    const PerformanceData* fMotion = nullptr;
    const PerformanceData::Clip* fClip = nullptr;
    double fPos = 0.0, fDirection = 1.0;
    float fBlend = 1.0f, fBlendStep = 0.1f; // from the note before's motion to this one's
    Lanes fOld {}, fNow {};
    float fOldPitch = 0.0f, fNowPitch = 0.0f, fOldLevel = 0.0f, fNowLevel = 0.0f, fOldHiss = 0.0f, fNowHiss = 0.0f;
    uint32_t fRandom = 1;
    double fPhase = 0.0; // the fundamental's, in cycles
    int fCount = 0, fActive = 0; // harmonics sounding, and those plus the ones fading out
    alignas(32) Lanes fCos {}, fSin {}, fTurnCos {}, fTurnSin {}, fOffsetCos {}, fOffsetSin {};
    alignas(32) Lanes fAmp {}, fAmpStep {}, fNoiseAmp {}, fNoiseStep {}, fNoiseA {}, fNoiseB {};
    alignas(32) Lanes fPanLeft {}, fPanRight {};
    alignas(32) std::array<uint32_t, kHarmonics> fSeeds {};
    float fNoiseCoef = 0.1f;
};

} // namespace lunarrig
