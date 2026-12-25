// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <array>
#include <complex>
#include <cstddef>
#include <memory>
#include <vector>

namespace audiofft {
class AudioFFT;
}

namespace lunarrig {

// The sound taken apart into its partials, each shifted on its own (Retune's chords, dsp/RetuneShifter.hpp; owner,
// 2026-12-23). A chord never quite repeats, so a splice in it lands some of its strings out of phase, whatever the spot;
// shifted partial by partial nothing is spliced at all.
//
// Every 1.3 ms (a hop) it looks at the last 100 ms through a window that rises slowly and falls in 8 ms, so the newest
// sound counts most, and reads its output 4 ms from the window's end: 6.7 ms late in all, always.
// - Each partial's level, phase, decay and exact frequency are fitted together over the whole window (least squares, one
//   partial after another on what the others leave), and carried on to the next hop. Reading a spectrum that close to the
//   window's end smears every partial over its neighbours; the fit knows the smear's shape, and takes it out. That
//   includes the partial's own mirror image at its negative frequency, which reaches into a low note's (without it a
//   low E came out 30 dB less clean).
// - A partial then sounds at its frequency times the ratio, its phase running on. What no partial explains (the pick, a
//   string's noise) moves along with the partial nearest to it, so at a ratio of 1 it all adds up to the input.
// - After an attack the window only reaches back to it: 12.5, 25, 50, then 100 ms.
// - The one analysis serves several voices (a Poly Octave's four): each has a ratio of its own, starts and stops when it
//   likes, and costs only its own sound.
// - error() is how badly it foretells the newest 2.7 ms, which its window hardly shows it: a new note, a mute or a fast
//   bend shows there at once.
class PartialModel {
public:
    static constexpr double kHopMs = 64.0 / 48.0;
    static constexpr double kRiseMs = 100.0;
    static constexpr double kFallMs = 8.0;
    static constexpr double kReadMs = 4.0;       // from the window's end
    static constexpr int kWindows = 4;           // each half as long as the one before
    static constexpr int kMaxPartials = 120;
    static constexpr double kFloorDb = -66.0;    // partials quieter than this below the loudest aren't followed
    static constexpr double kNewDb = -20.0;      // a new one stands at least this high against what's around it
    static constexpr double kSeparation = 1.6;   // bins (of the 100 ms window's 5.9 Hz): closer ones are one partial
    static constexpr double kTopHz = 12000.0;
    static constexpr double kErrorMs = 10.0;     // error() is an average over this
    static constexpr double kReadyMs = 25.0;     // after an attack, before it can be ready
    static constexpr int kMaxVoices = 4;

    PartialModel();
    ~PartialModel();

    // Non-RT
    void prepare(double sampleRate, int voices = 1);

    // RT from here on
    void reset();
    void setRatio(double ratio, int voice = 0) { fVoices[static_cast<size_t>(voice)].ratio = ratio; }

    // One input sample; returns the first voice's shifted sound, latency() samples late (out() has every voice's). It's
    // only there after align(), from two hops later on
    float process(float in)
    {
        for (int v = 0; v < fNumVoices; ++v)
        {
            Voice& voice = fVoices[static_cast<size_t>(v)];
            voice.now = voice.out[static_cast<size_t>(fCount)];
        }
        // (a bad sample would stay in the window for 100 ms)
        fRing[fWrite] = in > -1e4f && in < 1e4f ? in : 0.0f;
        fWrite = (fWrite + 1) & (fRing.size() - 1);
        if (fSince < kLongAgo)
            ++fSince;
        fHopDone = ++fCount == fHop;
        if (fHopDone)
            hop();
        return fVoices[0].now;
    }
    float out(int voice) const { return fVoices[static_cast<size_t>(voice)].now; }

    // An attack (or a break: a note it didn't see coming) `since` samples ago: what it knows is about the sound before it
    void struck(int since = 0);

    // Whether it follows the sound at all: it costs far more than the tap, so only while it may be wanted
    void listen(bool on)
    {
        if (on && !fListening)
            struck(fSince);
        fListening = on;
    }

    int latency() const { return fRead + 2 * fHop; }
    int hopSamples() const { return fHop; }
    bool hopDone() const { return fHopDone; } // the last sample completed a hop

    // dB against the input: how far off its idea of the newest sound is
    double error() const { return fErrorDb; }
    bool ready(double errorDb) const { return fSince > fReadyAfter && fHops > 6 && fErrorDb < errorDb; }

    // From the next hop on the voice sounds, every partial in the phase that a tap reading the input `delay` samples late would
    // have it in when that hop's middle plays (2 hops from now)
    void align(double delay, int voice = 0)
    {
        Voice& v = fVoices[static_cast<size_t>(voice)];
        v.align = true;
        v.alignDelay = delay;
    }
    void stop(int voice)
    {
        Voice& v = fVoices[static_cast<size_t>(voice)];
        v.sounding = v.align = false;
    }

    int partials() const { return static_cast<int>(fTracks.size()); } // for tests

private:
    static constexpr int kReach = 24;            // bins each side of a partial its smear is followed to
    static constexpr int kRow = 2 * kReach + 1;
    static constexpr int kFine = 32;             // steps of a bin in the tables
    static constexpr int kFit = 3;               // bins each side of a partial it's fitted on
    static constexpr int kLanes = 8;
    static constexpr int kLongAgo = 1 << 30;

    // What a partial of level 1 looks like in the spectrum, bins around it, at kFine places within a bin; and one whose
    // level grows from the read point on (its derivative by frequency: the decay and the frequency error show as that)
    struct Window {
        std::vector<float> shape;  // over the samples, the oldest first
        std::vector<float> table;  // (kFine + 1) x 4 rows: level re, im, slope re, im
        float gain = 1.0f;
    };
    struct Partial {
        double bin = 0.0;               // its frequency
        std::complex<double> level;     // and phase, at the read point
        std::complex<double> slope;     // of the level, per 1 / fBinStep samples
        double decay = 0.0;             // log of the level's change a sample
        std::array<double, kMaxVoices> turn {}; // how far each voice has turned it: radians
        int age = 0;                    // hops
        bool gone = false;

        // The slope as a part of the level: the decay (real) and how far off its frequency is, in bins (imaginary)
        std::complex<double> drift() const
        {
            const std::complex<double> d = std::norm(level) > 1e-30 ? slope / level : 0.0;
            return std::norm(d) < 1e6 ? d : 0.0;
        }
    };

    struct Voice {
        double ratio = 1.0;
        bool align = false, sounding = false;
        double alignDelay = 0.0;
        std::vector<float> out;
        float now = 0.0f;
    };

    int topBin() const; // partials are looked for under it
    void hop();
    void analyze();
    void synthesize(int voice);
    void row(double bin);
    void subtract(int bin, std::complex<double> level, std::complex<double> slope);
    void fit(Partial& p);
    void find(double floor);
    void prune(double floor);
    void sortByLevel();
    void judge();
    float rest(int k) const
    {
        const auto i = static_cast<size_t>(k + kReach);
        return fRestRe[i] * fRestRe[i] + fRestIm[i] * fRestIm[i];
    }
    // The partials' sum over `count` samples from `first` (about the read point), as a voice has them, or (-1) as they are
    void sound(int voice, int first, int count);

    double fSampleRate = 48000.0;
    std::array<Voice, kMaxVoices> fVoices;
    int fNumVoices = 1;
    std::unique_ptr<audiofft::AudioFFT> fFft;
    int fSize = 8192, fHop = 64, fRead = 192, fOrigin = 256; // the read point: samples from the newest
    double fBinStep = 0.0; // radians a sample a bin
    std::array<Window, kWindows> fWindows;
    const Window* fWindow = nullptr;
    double fSeparation = kSeparation;
    std::vector<float> fRing, fTime, fRe, fIm, fPower, fRestRe, fRestIm, fShiftRe, fShiftIm, fFade, fSound, fLanes;
    std::array<float, kRow> fLevelRe {}, fLevelIm {}, fSlopeRe {}, fSlopeIm {};
    std::array<float, kMaxPartials + kLanes> fSpinRe {}, fSpinIm {}, fStepRe {}, fStepIm {};
    std::vector<Partial> fTracks;
    std::vector<int> fOrder;
    size_t fWrite = 0;
    int fCount = 0, fSince = kLongAgo, fHops = 0, fReadyAfter = 1200;
    bool fHopDone = false, fListening = false;
    double fError = 0.0, fEnergy = 0.0, fErrorDb = 0.0, fErrorCoeff = 0.1;
};

} // namespace lunarrig
