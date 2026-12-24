// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/PickDetector.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace audiofft
{
class AudioFFT;
}

namespace lunarrig {

// Holds the sound that's playing for as long as you like (the Freeze pedal, 2026-12-24): it listens to a moment of it,
// finds the partials it's made of, and goes on playing them at the level they had.
//
// (Freeze was a reverb tank whose loop was closed: a tank only rings at its own few resonances, so a held note came
// back as whichever of them lay near its partials, beating against each other: its level wobbled by 3 to 6 dB, and the
// chord before was in it too.)
//
// - The moment: about a sixth of a second (long enough to tell a chord's low notes apart), after the last pick's
//   attack. Pressed on a pick, it waits for that long to have been played; pressed after the strings were muted, it
//   goes back to when they still rang.
// - The partials: the spectrum's peaks, their frequencies from how far their phases turn between two windows a little
//   apart. No attack, no pick noise, none of what the strings did later.
// - Playing them: a sine each, exact for any length of time, starting in step with the sound still ringing, so the pad
//   grows out of it. The two sides are a little apart in phase and each partial's level breathes by a decibel, slowly
//   and differently on each side, so it's a wide, living pad, not an organ.
// - A moment is a pad, fading in and out as a whole. Layering, a later moment's partials join the pad, or raise the ones
//   it has already (the same note again doesn't pile up), and everything makes a little room, so it doesn't get louder
//   and louder.
//
// Real-time safe after prepare(): the analysis (a few FFTs) is spread over several buffers' worth of samples.
class SpectralHold {
public:
    static constexpr int kPads = 4;       // one held, the others on their way out
    static constexpr int kPartials = 384; // of a pad
    static constexpr int kAtOnce = 128;   // ... from one moment
    static constexpr double kWindowMs = 165.0;
    static constexpr double kShortestMs = 45.0; // ... when less has been played since the pick
    static constexpr double kAttackMs = 18.0;   // skipped after a pick
    static constexpr double kPatienceMs = 260.0;
    static constexpr float kFloorDb = -62.0f;   // partials quieter than this below the loudest are left out

    SpectralHold();
    ~SpectralHold();

    // Non-RT
    void prepare(double sampleRate);

    // RT, all of these
    void reset();
    void setFades(double inMs, double outMs);
    // Take what's playing, as soon as there's enough of it: as a new pad, or with `add` into the one that's held
    void capture(bool add);
    // Let go
    void release();
    // While on, every note played joins the held pad, and so does what swells in without a pick
    void setLayering(bool on)
    {
        if (on != fLayering)
            fPicked = false;
        fLayering = on;
    }

    // The input, and what's held added up (not the input itself)
    void process(const float* left, const float* right, float* outLeft, float* outRight, uint32_t frames);

    int pads() const; // for tests: how many sound
    int partials() const;

private:
    static constexpr int kBlock = 64;  // the partials' levels move, and the work is shared out, this often
    static constexpr int kSize = 8192; // of the transforms
    static constexpr int kFrames = 64; // of the level's memory, about 11 ms each

    struct Pad {
        int count = 0; // its partials; 0: free
        // per partial: its phase (turns), frequency (turns per sample) and that as a rotation, its level on each side
        // as a cosine and a sine part, the slow turning those breathe by, and how far it's in: now, and where it's going
        alignas(32) std::array<float, kPartials> leftCos {}, leftSin {}, rightCos {}, rightSin {}, turnCos {}, turnSin {};
        std::array<double, kPartials> phase {}, step {};
        std::array<float, kPartials> breath {}, breathStep {}, now {}, to {};
        float gain = 0.0f;    // the fade of all of it, 0..1
        bool held = false;    // fading in or held; otherwise fading out
        float outStep = 0.0f; // per block, if that's quicker than Fade Out

        float level(size_t partial) const; // the louder side's
    };

    enum class Stage { Idle, Waiting, First, Second, Side, Partials };

    void block();
    void hear(float left, float right);
    void work();
    void wait();
    bool swelled();
    void transform(uint64_t end, bool leftOnly, std::vector<float>& re, std::vector<float>& im);
    bool findPartials(); // false: no pad free yet
    int choosePeaks();
    Pad* heldPad();
    Pad* freePad();
    void makeRoom(Pad& pad, float added);
    void play(Pad& pad);
    float random(); // 0..1

    double fSampleRate = 48000.0;
    float fInStep = 1.0f, fOutStep = 1.0f; // of the fades, per block

    // What's heard, at about 48 kHz whatever the sample rate; times below are in its samples
    int fEvery = 1, fSkip = 0;
    double fRate = 48000.0;
    Biquad fLowPass[2][2];
    std::vector<float> fRing[2];
    size_t fMask = 0;
    uint64_t fNow = 0;
    int fWindow = 1, fShortest = 1, fAttack = 1, fPatience = 1, fHop = 1;

    PickDetector fPicks;
    uint64_t fPick = 0;       // the last pick
    bool fPicked = false;     // ... not yet in the pad (setLayering())

    std::array<float, kFrames> fLevels {}; // the last frames' mean squares, fFrame the one being filled
    int fFrame = 0, fFrameLength = 512, fFrameFill = 0;
    double fFrameSum = 0.0;
    float fLeast = 1e9f;      // the quietest since the last capture

    // The capture going on
    Stage fStage = Stage::Idle;
    bool fAdd = false, fHolding = false, fLayering = false;
    uint64_t fAsked = 0, fAskedPick = 0;
    uint64_t fEnd = 0;        // the window's end
    int fLength = 0;          // ... and length
    bool fStereo = false;
    std::unique_ptr<audiofft::AudioFFT> fFft;
    std::vector<float> fIn, fReA, fImA, fReB, fImB, fReL, fImL, fPower, fSorted;
    std::array<int, kAtOnce> fPeaks {}; // bins

    std::array<Pad, kPads> fPads;
    uint32_t fRandom = 0x1234567u;

    alignas(32) std::array<float, kBlock> fInL {}, fInR {}, fOutL {}, fOutR {};
    int fAt = 0;
};

} // namespace lunarrig
