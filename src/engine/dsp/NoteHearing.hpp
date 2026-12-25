// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/NoteFeatures.hpp"
#include "engine/dsp/NoteNet.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace lunarrig {

// The note network at work on a signal: NoteFeatures into NoteNet, a hop (5.3 ms) at a time, and what the trackers ask
// it (NoteTracker, PolyNoteFinder): how sure it is of each note, and where in the last spectra a note's pitch is.
// Notes are numbered from A0 (NoteFeatures::kFirstNote).
class NoteHearing {
public:
    static constexpr int kNotes = NoteFeatures::kNotes;
    static constexpr int kFirstNote = NoteFeatures::kFirstNote;

    // Non-RT
    void prepare(double sampleRate)
    {
        fFeatures.prepare(sampleRate);
        fNet.prepare();
        reset();
    }

    void reset()
    {
        fFeatures.reset();
        fNet.reset();
        fShare.fill(0.0f);
        fNone = 1.0f;
        fFresh = fPeeking = false;
    }

    // One input sample; true when a hop is complete and what follows is new. With `eager` also halfway to the next: a peek
    // (peeking()), so that a note is heard up to half a hop sooner; it takes as much CPU as a hop, so only when one may come
    bool process(float in, bool eager = false)
    {
        fFresh = fFeatures.process(in) && (eager || fFeatures.whole());
        if (fFresh)
        {
            fPeeking = !fFeatures.whole();
            fNet.process(fFeatures.compute(), fPeeking);
            float most = fNet.leadNone(), sum = 0.0f;
            for (int n = 0; n < kNotes; ++n)
                most = std::max(most, fNet.lead()[n]);
            for (int n = 0; n < kNotes; ++n)
                sum += fShare[static_cast<size_t>(n)] = std::exp(fNet.lead()[n] - most);
            fNone = std::exp(fNet.leadNone() - most);
            sum += fNone;
            for (float& share : fShare)
                share /= sum;
            fNone /= sum;
        }
        return fFresh;
    }

    bool fresh() const { return fFresh; } // the last sample completed a hop, or a peek
    bool peeking() const { return fPeeking; }
    int hopSamples() const { return fFeatures.hopSamples(); }

    float active(int n) const { return fNet.active()[n]; } // over 0: it sounds, more likely than not (a logit)
    float onset(int n) const { return fNet.onset()[n]; }   // ... it was picked in the last 40 ms
    // The one note a single voice should play: how likely it is this one (0..1), or none
    float share(int n) const { return fShare[static_cast<size_t>(n)]; }
    float none() const { return fNone; }
    // ... or this one or a neighbour of it (a bend, a sharp attack)
    float shareAround(int n) const
    {
        float sum = 0.0f;
        for (int k = std::max(0, n - 1); k <= std::min(kNotes - 1, n + 1); ++k)
            sum += share(k);
        return sum;
    }
    int lead() const { return static_cast<int>(std::max_element(fShare.begin(), fShare.end()) - fShare.begin()); }

    // The pitch of a note, from the peak nearest it (within 0.8 semitones) in the spectrum that suits it; 0 for none
    double pitchOf(int n) const
    {
        const double centre = 440.0 * std::exp2((kFirstNote + n - 69) / 12.0);
        const int s = spectrumFor(centre);
        const float* level = fFeatures.spectrum(s);
        const int size = NoteFeatures::spectrumSize(s);
        const double binHz = fFeatures.rate() / size;
        const int from = std::max(2, static_cast<int>(centre * 0.955 / binHz)), to = std::min(size / 2 - 2, static_cast<int>(centre * 1.047 / binHz) + 1);
        double best = 0.0, nearest = 0.8;
        for (int k = from; k <= to; ++k)
        {
            const float b = level[k];
            if (b <= level[k - 1] || b < level[k + 1] || b <= 0.0f)
                continue;
            // (a Hann window's peak from its two highest bins, Grandke: a parabola through three is up to a quarter
            // of a semitone off for a low note)
            const bool up = level[k + 1] > level[k - 1];
            const double ratio = (up ? level[k + 1] : level[k - 1]) / b;
            const double shift = std::clamp((2.0 * ratio - 1.0) / (ratio + 1.0), 0.0, 0.5);
            const double hz = (k + (up ? shift : -shift)) * binHz;
            const double off = std::fabs(12.0 * std::log2(hz / centre));
            if (off < nearest)
            {
                nearest = off;
                best = hz;
            }
        }
        return best;
    }

    // The level of a sine at a frequency in spectrum s (0 the longest, 171 ms), from the bin nearest it
    float levelIn(int s, double hz) const
    {
        const int size = NoteFeatures::spectrumSize(s);
        const double bin = hz * size / fFeatures.rate();
        const auto k = static_cast<int>(std::lround(bin));
        if (k < 2 || k >= size / 2)
            return 0.0f;
        const double off = std::fabs(bin - k);
        const double lobe = off > 1e-6 ? std::sin(M_PI * off) / (M_PI * off) / (1.0 - off * off) : 1.0;
        return static_cast<float>(fFeatures.spectrum(s)[k] / lobe);
    }

    // The spectrum that tells notes apart at a frequency: 171 ms under 150 Hz, 85 ms to 1 kHz, 43 ms over it
    static int spectrumFor(double hz) { return hz < 150.0 ? 0 : hz < 1000.0 ? 1 : 2; }

private:
    NoteFeatures fFeatures;
    NoteNet fNet;
    std::array<float, NoteFeatures::kNotes> fShare {};
    float fNone = 1.0f;
    bool fFresh = false, fPeeking = false;
};

} // namespace lunarrig
