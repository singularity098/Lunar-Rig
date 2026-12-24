// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/SincReader.hpp"
#include "engine/dsp/ToneFinder.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace audiofft {
class AudioFFT;
}

namespace lunarrig {

// Removes what a single coil picks up out of the air (the mains' hum and buzz, power supplies' and computers' whines)
// by subtracting it, never by filtering: the guitar goes through untouched.
//
// A pickup hears a magnetic field through one coil, so what it hears is the field's three directions added up, each as
// much as the coil points that way. Turn the guitar, and the hum's level and its waveform change, by 15 dB and more,
// but always within the same few waveforms (owner, 2026-12-24: "the hum changes very much in its amplitude and maybe
// somewhat in its character when the guitar moves ... kind of like how we calibrate a compass"). So it learns those
// few waveforms (the "shapes": the main directions of everything heard while the guitar is moved about and nothing is
// played) and from then on only has to find how much of each there is (the "mix"): a handful of numbers, from hundreds
// of harmonics, wherever the guitar leaves room between its own. That works under playing as well as between notes.
//
//  - Once every mains cycle the last four cycles are read at 1024 points a cycle, exactly in step with the mains, so
//    every harmonic of it falls on a bin of the FFT and what lies between them says how loud everything else is there.
//  - An extended Kalman filter fits the mix, and how far the phase and the mains frequency are off, to the harmonics,
//    each trusted as far as its surroundings are quiet and as it agrees with the rest.
//  - While nothing plays (most harmonics stand out over what's between them, and steadily so), the shapes learn from
//    what the fit leaves (an incremental singular value decomposition: the best kMaxShapes waveforms for all it has
//    heard, new ones taken in as they turn up).
//  - Whines that aren't the mains' harmonics (ToneFinder finds them) come through the same coil: each has its own
//    oscillator, and its level follows the same mix.
//
// Real-time safe after prepare(): process() doesn't allocate, and a cycle's work is spread over its samples.
class HumField {
public:
    static constexpr int kMaxShapes = 8;
    static constexpr int kMaxHarmonics = 352; // (a multiple of 8)
    static constexpr int kMaxTones = 48;      // (a multiple of 8)
    static constexpr int kLength = 2 * kMaxHarmonics + 2 * kMaxTones;

    // What it has learnt, whatever the sample rate. A shape is a waveform's harmonics (the real parts, then the
    // imaginary ones, at the phase it was learnt), together of length 1, then what each whine does along with it; spread
    // is how much of it there was (its mean square, so the shapes' sum is about the hum's power / 2).
    struct Shapes {
        int count = 0;
        double hz = 0.0;       // the mains' frequency when it was learnt
        float spread[kMaxShapes] = {};
        float shape[kMaxShapes][kLength] = {};
        int tones = 0;
        double toneHz[kMaxTones] = {};

        bool any() const { return count > 0; }
        float toneLevel(int tone) const; // its amplitude, on average
        // How much of this hum `other` could take away (0..1), wherever in the mains cycle each was learnt, every
        // harmonic counting the same; phase: how far this one must turn for it (cycles). Not real-time.
        double likeness(const Shapes& other, double* phase = nullptr) const;
        // Takes in another hum like this one (learnt with another pickup, or elsewhere in the room), each counting half.
        // Not real-time.
        void join(const Shapes& other);
        // Puts right what isn't quite as the HumField makes it (read from a file): the shapes at right angles and of
        // length 1, nothing beyond bounds. Not real-time.
        void tidy();
    };

    HumField();
    ~HumField();
    HumField(const HumField&) = delete;
    HumField& operator=(const HumField&) = delete;

    void prepare(double sampleRate); // non-RT
    void setMains(double hz);        // 50 or 60; forgets the hum when it changes
    void setAmount(float amount) { fAmount = std::clamp(amount, 0.0f, 1.0f); }
    // Seconds of quiet after which what it learnt has faded to a third, unless it's heard again
    void setMemory(double seconds) { fMemory = std::clamp(seconds, 1.0, 1000.0); }
    // Hold: keep the shapes (the mix, the phase and the mains' frequency are still followed)
    void setHold(bool hold) { fHold = hold; }

    float process(float x); // RT. Returns x less the hum
    void reset();           // RT. Forgets everything
    // RT. The phase may be anywhere (process() wasn't called for a while): search for it, taking nothing away meanwhile
    void resync();

    // RT. What it has learnt, and taking it back. With several (a profile of several pickups), the one that fits what
    // is heard is used, and changed when another fits better; they must stay where they are until the next load().
    void save(Shapes& shapes) const;
    void load(const Shapes* const* layers, int count);
    int layer() const { return fLayer; }

    // How sure it is that only hum is heard now (0..1): what learns from quiet can, whichever way the guitar points
    float quiet() const { return fQuiet; }
    bool locked() const { return fMode == Mode::Track; } // whether the phase is known
    double phase() const { return fPhase; }              // where in the mains cycle it is
    double period() const { return fPeriod; }            // and how long that is, in samples
    double frequency() const { return fSampleRate / fPeriod; }
    float level() const { return fLevel; }               // the hum it takes away now, RMS
    int shapes() const { return fShapes.count; }
    const float* mix() const { return fMix; }            // how much of each shape there is now
    int tones() const { return fShapes.tones; }
    int frames() const { return fFrameCount; }           // one more each cycle it has looked at
    // The hum's and the whines' power from one frequency to another, right after frames() has changed
    void powerIn(double fromHz, double toHz, float& hum, float& whines) const;
    double toneFrequency(int k) const { return fTone[k].omega / (2.0 * M_PI) * fSampleRate; }

private:
    static constexpr int kCycles = 4;          // cycles a frame looks at
    static constexpr int kPoints = 1024;       // points a cycle
    static constexpr int kFrame = kCycles * kPoints;
    static constexpr int kTable = 2048;        // points of the hum's waveform, one cycle
    static constexpr int kTick = 16;           // samples between two steps of a frame's work
    static constexpr int kChunk = 512;         // points read in a step
    static constexpr int kStates = kMaxShapes + 2; // the mix, the phase's error, the frequency's
    static constexpr double kMaxDeviationHz = 0.5; // how far from 50/60 Hz the mains may be
    static constexpr double kTopHz = 18000.0;      // the highest harmonic taken away

    enum class Mode {
        Acquire, // nothing known: finding the mains' exact frequency
        Search,  // the shapes are known, the phase isn't
        Track,
    };

    struct Tone {
        double omega = 0.0;    // radians a sample
        double theta = 0.0;    // the oscillator's phase at sample `at`
        double at = 0.0;
        float obsRe = 0.0f, obsIm = 0.0f, weight = 0.0f; // what the frame holds of it, and how far that's trusted
        float takenRe = 0.0f, takenIm = 0.0f; // what measure() took of it out of the bin of a harmonic beside it
        int learnt = 0;        // quiet frames it has learnt from
        int coasting = 0;      // frames since it was last followed
        double lockRe = 0.0, lockIm = 0.0; // finding its phase again
        int locking = 0;
        double count = 0.0;
        double cov[kMaxShapes][kMaxShapes] = {};       // sums for its fit to the mix
        double crossRe[kMaxShapes] = {}, crossIm[kMaxShapes] = {};
        float powerSum = 0.0f, leftSum = 0.0f;         // its power, and what the fit leaves of it
    };

    void step();
    void readChunk(int chunk);
    void measure();
    void measureTones();
    void judge();
    void fit();
    void learn();
    void learnTones();
    void render();
    void acquire();
    void startSearch(bool stop);
    void searchStep();
    void finishSearch();
    void addTone(double hz, float level);
    void dropTone(int k);
    void useLayer(int layer);
    void resetFilter(double frequencySpread);
    void mute();
    double toneTheta(const Tone& t, double at) const { return t.theta + t.omega * (at - t.at); }

    double fSampleRate = 48000.0, fMains = 60.0;
    float fAmount = 1.0f;
    double fMemory = 60.0;
    bool fHold = false;
    int fH = 296; // harmonics used

    // the input's last few cycles, written twice so any stretch is in one piece
    std::vector<float> fRing;
    int fRingSize = 0, fRingPos = 0;
    int64_t fNow = 0; // samples written

    double fPhase = 0.0, fPeriod = 800.0;
    double fNudge = 0.0; // the phase's correction, a sample
    int fNudgeLeft = 0;

    // the frame being worked on
    int fStage = -1, fTickCount = 0;
    double fFrameEnd = 0.0, fFramePeriod = 800.0; // in samples written
    int64_t fFilled = 0;    // samples since reset() or resync(): a frame needs kCycles cycles of them
    std::vector<float> fTime, fWindow, fRe, fIm, fTableRe, fTableIm;
    std::unique_ptr<audiofft::AudioFFT> fFft, fTableFft;
    SincReader fReader;

    std::vector<float> fZ, fLeft, fOff, fVar, fPred, fTurn; // harmonics and whines as in Shapes::shape; fOff per harmonic
    std::vector<float> fJac;                                // kStates rows of kLength
    std::vector<float> fOldZ;                               // the last kCycles frames' fZ, for acquire()
    int fOldCount = 0, fOldPos = 0;
    std::vector<double> fTurnRe, fTurnIm;                   // acquire()'s sums
    int fAcquired = 0;

    Shapes fShapes;
    double fCount = 0.0;    // frames the shapes were learnt from
    float fMix[kMaxShapes] = {};
    double fCov[kStates][kStates] = {};

    Mode fMode = Mode::Acquire;
    float fQuiet = 0.0f, fStandOut = 0.0f, fMatch = 0.0f, fHumness = 0.0f;
    float fLowOff = 0.0f, fHighOff = 0.0f;       // what lies between the harmonics: the lows, the highs
    double fLowUsual = 0.0, fHighUsual = 0.0;    // and usually does while quiet (log)
    int fUsualCount = 0;
    float fHissFloor = 0.0f, fLowFloor = 0.0f; // the quietest it's been: from 1 to 8 kHz, and below
    float fLevels[30] = {};
    int fLevelPos = 0, fLevelCount = 0;
    int fLost = 0, fSinceSearch = 0; // frames of hum the shapes don't explain; since the phase was searched for
    int fUnfamiliar = 0;             // frames it's left to be learnt, a search having found nothing better
    int fFrameCount = 0;

    // the search: each phase's score, a shape at a time
    std::vector<float> fScore;
    const Shapes* fLayers[8] = {};
    int fLayerCount = 0, fLayer = 0;
    int fSearchLayer = 0, fSearchShape = 0, fBestLayer = 0, fBestPhase = 0;
    float fBestScore = 0.0f, fNowScore = 0.0f;
    bool fSearchStop = false;

    // the hum's waveform: the last frame's and the new one, faded from one to the other
    std::vector<float> fTables[2];
    int fTableNow = 0;
    float fFade = 1.0f, fFadeStep = 0.0f;
    float fLevel = 0.0f;

    Tone fTone[kMaxTones];
    // the whines' oscillators, their amplitudes now, and the steps of both a sample
    float fOscC[kMaxTones] = {}, fOscS[kMaxTones] = {}, fTurnC[kMaxTones] = {}, fTurnS[kMaxTones] = {};
    float fAmpC[kMaxTones] = {}, fAmpS[kMaxTones] = {}, fRampC[kMaxTones] = {}, fRampS[kMaxTones] = {};
    int fRampLeft = 0;
    ToneFinder fFinder;
    std::vector<float> fRotated; // learn()'s
};

} // namespace lunarrig
