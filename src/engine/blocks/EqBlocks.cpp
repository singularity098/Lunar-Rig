// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/EqBlocks.hpp"

#include "engine/dsp/Biquad.hpp"
#include "engine/dsp/Smoother.hpp"

#include <algorithm>
#include <cmath>

namespace lunarrig {

namespace {

// Band filters are recomputed when a gain or frequency changes. Changes are smoothed by moving the design
// parameters a step at a time, every kUpdateInterval samples, so sweeping a knob doesn't click.
constexpr uint32_t kUpdateInterval = 32;

// What each band's peak has to be set to for the whole curve to go through the sliders. Neighbouring bands overlap, so
// peaks set straight to the sliders' values pile up: seven sliders at +15 dB made 24 dB, two neighbours 18, and a cut
// between two boosts hardly showed (2026-12-24). The bands' responses in dB add up, nearly in proportion to their
// gains, so the overlap at one gain, inverted, gives most of the answer, and a few rounds on what's left the rest: under
// 0.05 dB at every centre with every other slider at the opposite end of its travel, under 0.001 with ordinary curves.
template <int N>
class SliderCurve {
public:
    // Bands past `limit` Hz (near Nyquist, at low sample rates) are left out
    void prepare(const float (&freqs)[N], double q, double limit)
    {
        fCount = 0;
        while (fCount < N && freqs[fCount] < limit)
            ++fCount;
        for (int at = 0; at < fCount; ++at)
            for (int band = 0; band < fCount; ++band)
            {
                const double ratio = static_cast<double>(freqs[at]) / freqs[band], u = ratio - 1.0 / ratio;
                fSpread[at][band] = u * u * q * q;
            }

        // the overlap at kRefDb, inverted (Gauss-Jordan; it's diagonally dominant, so no pivoting)
        constexpr double kRefDb = 10.0;
        const double boost = std::pow(10.0, kRefDb / 20.0);
        double m[N][N];
        for (int at = 0; at < fCount; ++at)
            for (int band = 0; band < fCount; ++band)
            {
                const double c = fSpread[at][band];
                m[at][band] = 10.0 * std::log10((boost + c) / (1.0 / boost + c)) / kRefDb;
                fInverse[at][band] = at == band ? 1.0 : 0.0;
            }
        for (int k = 0; k < fCount; ++k)
        {
            const double scale = 1.0 / m[k][k];
            for (int c = 0; c < fCount; ++c)
            {
                m[k][c] *= scale;
                fInverse[k][c] *= scale;
            }
            for (int r = 0; r < fCount; ++r)
            {
                const double f = m[r][k];
                if (r == k || f == 0.0)
                    continue;
                for (int c = 0; c < fCount; ++c)
                {
                    m[r][c] -= f * m[k][c];
                    fInverse[r][c] -= f * fInverse[k][c];
                }
            }
        }
    }

    int count() const { return fCount; }

    // RT: a few microseconds
    void solve(const float (&sliders)[N], double (&gains)[N]) const
    {
        double miss[N];
        for (int b = 0; b < N; ++b)
        {
            gains[b] = 0.0;
            miss[b] = sliders[b];
        }
        for (int round = 0;; ++round)
        {
            for (int b = 0; b < fCount; ++b)
                for (int at = 0; at < fCount; ++at)
                    gains[b] += fInverse[b][at] * miss[at];
            if (round == kRounds)
                return;
            double boost[N], cut[N];
            for (int b = 0; b < fCount; ++b)
            {
                boost[b] = std::pow(10.0, gains[b] / 20.0);
                cut[b] = 1.0 / boost[b];
            }
            for (int at = 0; at < fCount; ++at)
            {
                double over = 1.0, under = 1.0;
                for (int b = 0; b < fCount; ++b)
                {
                    over *= boost[b] + fSpread[at][b];
                    under *= cut[b] + fSpread[at][b];
                }
                miss[at] = sliders[at] - 10.0 * std::log10(over / under);
            }
        }
    }

private:
    static constexpr int kRounds = 4;
    int fCount = 0;
    double fSpread[N][N] = {};  // (f/fc - fc/f)^2 Q^2 of a band at another's centre
    double fInverse[N][N] = {};
};

// A graphic EQ of N peaking bands at `freqs`, each `q` wide, and an output level (param N). Its curve goes through the
// sliders: SliderCurve.
template <int N>
class GraphicEqBlock : public Block {
public:
    GraphicEqBlock(const float (&freqs)[N], double q) : fFreqs(freqs), fQ(q)
    {
        fLevel.snap(1.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fCurve.prepare(fFreqs, fQ, sampleRate * 0.47);
        fLevel.prepare(sampleRate);
        for (int b = 0; b < N; ++b)
            fGain[b].prepare(sampleRate / kUpdateInterval, 0.03);
        fMoved = fSnap = true;
        reset();
    }

    void setParam(int index, float value) override
    {
        if (index >= 0 && index < N)
        {
            fMoved |= fSliders[index] != value;
            fSliders[index] = value;
        }
        else if (index == N)
            fLevel.setTarget(dbToGain(value));
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fMoved)
        {
            fMoved = false;
            double gains[N];
            fCurve.solve(fSliders, gains);
            for (int b = 0; b < N; ++b)
                fGain[b].setTarget(static_cast<float>(gains[b]));
        }
        if (fSnap)
        {
            fSnap = false;
            for (int b = 0; b < N; ++b)
            {
                fGain[b].snap(fGain[b].target());
                updateBand(b);
            }
            fLevel.snap(fLevel.target());
        }

        for (uint32_t i = 0; i < frames; ++i)
        {
            if (++fCounter >= kUpdateInterval)
            {
                fCounter = 0;
                for (int b = 0; b < N; ++b)
                    if (fGain[b].advance())
                        updateBand(b);
            }
            const float level = fLevel.next();
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                float x = io[ch][i];
                for (int b = 0; b < N; ++b)
                    if (fOn[b])
                        x = fFilters[b].process(x, fHeard[ch][b]);
                io[ch][i] = x * level;
            }
        }
    }

    void reset() override
    {
        for (auto& channel : fHeard)
            for (Biquad::History& h : channel)
                h = {};
    }

private:
    void updateBand(int b)
    {
        // a band at 0 dB is left out, so an EQ with its sliders in the middle passes the signal untouched
        fOn[b] = b < fCurve.count() && std::fabs(fGain[b].value()) > 1e-4f;
        if (!fOn[b])
        {
            for (auto& channel : fHeard)
                channel[b] = {};
            return;
        }
        fFilters[b].setPeakMatched(fSampleRate, fFreqs[b], fGain[b].value(), fQ);
    }

    const float (&fFreqs)[N];
    const double fQ;
    double fSampleRate = 48000.0;
    SliderCurve<N> fCurve;
    float fSliders[N] = {};
    Biquad fFilters[N];
    Biquad::History fHeard[2][N];
    bool fOn[N] = {};
    Smoother fGain[N]; // the bands' solved gains, dB
    Smoother fLevel;
    uint32_t fCounter = 0;
    bool fMoved = true, fSnap = true;
};

class ParametricEqBlock : public Block {
public:
    ParametricEqBlock()
    {
        for (int p = 0; p < kParEqParamLevel; ++p)
            setParam(p, kParametricEqBlockDescriptor.params[p].def);
        fLevel.snap(1.0f);
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        for (Smoother& s : fControls)
            s.prepare(sampleRate / kUpdateInterval, 0.03);
        for (Cut* cut : { &fLowCut, &fHighCut })
            cut->prepare(sampleRate);
        fLevel.prepare(sampleRate);
        fSnap = true;
        reset();
    }

    void setParam(int index, float value) override
    {
        if (index == kParEqParamLevel)
            fLevel.setTarget(dbToGain(value));
        else if (index >= 0 && index < kParEqParamLevel)
            // frequencies and the Q in octaves, so a sweep moves evenly
            fControls[index].setTarget(isLog(index) ? std::log2(value) : value);
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        if (fSnap)
        {
            fSnap = false;
            for (Smoother& s : fControls)
                s.snap(s.target());
            fLevel.snap(fLevel.target());
            updateFilters();
            for (Cut* cut : { &fLowCut, &fHighCut })
                cut->snap();
        }

        for (uint32_t i = 0; i < frames; ++i)
        {
            if (++fCounter >= kUpdateInterval)
            {
                fCounter = 0;
                bool moving = false;
                for (Smoother& s : fControls)
                    moving |= s.advance();
                if (moving)
                    updateFilters();
            }
            const float level = fLevel.next();
            fLowCut.step();
            fHighCut.step();
            for (uint32_t ch = 0; ch < numChannels; ++ch)
            {
                float x = fLowCut.process(ch, io[ch][i]);
                for (int b = 0; b < kBands; ++b)
                    x = fBands[b].process(x, fHeard[ch][b]);
                io[ch][i] = fHighCut.process(ch, x) * level;
            }
        }
    }

    void reset() override
    {
        for (auto& channel : fHeard)
            for (Biquad::History& h : channel)
                h = {};
        for (Cut* cut : { &fLowCut, &fHighCut })
            cut->reset();
    }

private:
    // A cut that's off at the end of its range. It fades in and out there: even at 20 Hz a low cut turns the phase
    // of a low note, and switching it off in one sample clicked. Coming on, its filter first runs unheard, to settle.
    struct Cut {
        Biquad filter;
        Biquad::History heard[2];
        float at = 0.0f, stride = 0.001f, mix = 0.0f;
        uint32_t settle = 0, settling = 0;
        bool on = false, running = false;

        void prepare(double sampleRate)
        {
            stride = static_cast<float>(1.0 / (0.02 * sampleRate));
            settle = static_cast<uint32_t>(0.003 * sampleRate);
        }
        void reset() { heard[0] = heard[1] = {}; }
        void set(bool now)
        {
            on = now;
            if (on && !running)
            {
                reset(); // what it last heard is from when it was last on
                running = true;
                settling = settle;
            }
        }
        void snap()
        {
            at = mix = on ? 1.0f : 0.0f;
            running = on;
            settling = 0;
        }
        void step()
        {
            if (settling > 0)
                --settling;
            else if (at != (on ? 1.0f : 0.0f))
            {
                at = std::clamp(at + (on ? stride : -stride), 0.0f, 1.0f);
                mix = at * at * (3.0f - 2.0f * at);
            }
            else
                running = on;
        }
        float process(uint32_t ch, float x) { return running ? x + (filter.process(x, heard[ch]) - x) * mix : x; }
    };

    static bool isLog(int index) { return kParametricEqBlockDescriptor.params[index].scale == ParamScale::Log; }

    void updateFilters()
    {
        const auto& spec = kParametricEqBlockDescriptor.params;
        const double nyquistSafe = 0.45 * fSampleRate;
        auto value = [&](int p) { return isLog(p) ? std::exp2(static_cast<double>(fControls[p].value())) : fControls[p].value(); };
        auto freq = [&](int p) { return std::min(value(p), nyquistSafe); };

        fLowCut.set(value(kParEqParamLowCut) > spec[kParEqParamLowCut].min * 1.01);
        fHighCut.set(value(kParEqParamHighCut) < spec[kParEqParamHighCut].max * 0.99);
        fLowCut.filter.setHighPass(fSampleRate, freq(kParEqParamLowCut));
        fBands[0].setLowShelf(fSampleRate, 100.0, value(kParEqParamLow));
        fBands[1].setPeakMatched(fSampleRate, freq(kParEqParamMidFreq), value(kParEqParamMid), value(kParEqParamQ));
        fBands[2].setHighShelf(fSampleRate, std::min(4000.0, nyquistSafe), value(kParEqParamHigh));
        fHighCut.filter.setLowPassMatched(fSampleRate, freq(kParEqParamHighCut));
    }

    double fSampleRate = 48000.0;
    static constexpr int kBands = 3;
    Biquad fBands[kBands]; // low shelf, mid, high shelf
    Biquad::History fHeard[2][kBands];
    Cut fLowCut, fHighCut;
    Smoother fControls[kParEqParamLevel];
    Smoother fLevel;
    uint32_t fCounter = 0;
    bool fSnap = true;
};

} // namespace

const BlockDescriptor kGraphicEqBlockDescriptor = {
    "eq.graphic",
    "Graphic EQ",
    Category::Eq,
    kGraphicEqBands + 1,
    {
        ParamSpec { "100", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "200", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "400", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "800", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "1.6k", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "3.2k", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "6.4k", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
    },
    // Q 1.2: one-octave bands wide enough to join up without dips between two sliders at the same height
    [] { return std::unique_ptr<Block>(new GraphicEqBlock<kGraphicEqBands>(kGraphicEqFreqs, 1.2)); },
};

const BlockDescriptor kGraphicEq10BlockDescriptor = {
    "eq.graphic10",
    "10-Band EQ",
    Category::Eq,
    kGraphicEq10Bands + 1,
    {
        ParamSpec { "31", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "63", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "125", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "250", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "500", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "1k", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "2k", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "4k", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "8k", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "16k", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
    },
    // one-octave bands, as wide as the 7-band's
    [] { return std::unique_ptr<Block>(new GraphicEqBlock<kGraphicEq10Bands>(kGraphicEq10Freqs, 1.2)); },
};

const BlockDescriptor kGraphicEq15BlockDescriptor = {
    "eq.graphic15",
    "15-Band EQ",
    Category::Eq,
    kGraphicEq15Bands + 1,
    {
        ParamSpec { "25", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "40", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "63", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "100", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "160", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "250", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "400", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "630", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "1k", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "1.6k", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "2.5k", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "4k", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "6.3k", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "10k", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "16k", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
    },
    // 2/3-octave bands, as wide against each other as the octave ones; ±12 dB like a rack graphic
    [] { return std::unique_ptr<Block>(new GraphicEqBlock<kGraphicEq15Bands>(kGraphicEq15Freqs, 1.8)); },
};

const BlockDescriptor kParametricEqBlockDescriptor = {
    "eq.parametric",
    "Parametric EQ",
    Category::Eq,
    kParEqParamCount,
    {
        ParamSpec { "Low Cut", "Hz", 20.0f, 500.0f, 20.0f, ParamScale::Log },
        ParamSpec { "Low", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Mid Freq", "Hz", 150.0f, 6000.0f, 800.0f, ParamScale::Log },
        ParamSpec { "Mid", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Q", "", 0.3f, 8.0f, 1.0f, ParamScale::Log },
        ParamSpec { "High", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "High Cut", "Hz", 2000.0f, 20000.0f, 20000.0f, ParamScale::Log },
        ParamSpec { "Level", "dB", -15.0f, 15.0f, 0.0f, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new ParametricEqBlock()); },
};

} // namespace lunarrig
