// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/dsp/NoteFeatures.hpp"

#if defined(__AVX2__)
#include <immintrin.h>
#elif defined(__aarch64__)
#include <arm_neon.h>
#endif

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace lunarrig {

// The note network's weights (NoteNetWeights.cpp, made by tools/notenet/export.py): 16-bit numbers, a scale a tensor
struct NoteNetWeights {
    struct Tensor {
        const int16_t* values;
        int count;
        float scale;
    };
    static const Tensor kTensors[];
    static const int kTensorCount;
};

// Hears which notes sound (A0 to E6), a hop (5.3 ms) at a time, from NoteFeatures' values: a small neural network,
// trained on the owner's recordings and on fast runs, chords and chugs put together from their single notes
// (tools/notenet; docs/Architecture.md 4.11, "The note network"). Every note looks at the same places against its own
// pitch, with the same weights; then at the notes around it; remembers (a GRU a note); looks around again, and gives:
// - active: how sure it is that the note sounds (a logit: over 0 is likelier than not),
// - onset: ... that it was picked in the last 40 ms,
// - lead: how much it is the note a single voice should play (against the others' and none's).
// The notes are worked out side by side, 72 at a time (68 and padding), so the compiler can vectorize everything. No
// allocation; about 1.7 million multiplications a hop. tools/notenet/model.py is the same thing in PyTorch.
class NoteNet {
public:
    static constexpr int kNotes = NoteFeatures::kNotes;
    static constexpr int kWide = 40, kNarrow = 12, kState = 40, kNarrow2 = 8, kLast = 32;

    // Non-RT
    void prepare()
    {
        int t = 0;
        auto take = [&](float* to, int count) {
            const NoteNetWeights::Tensor& tensor = NoteNetWeights::kTensors[t++];
            for (int i = 0; i < count && i < tensor.count; ++i)
                to[i] = static_cast<float>(tensor.values[i]) * tensor.scale;
        };
        auto layer = [&](auto& l) {
            take(l.weight.data(), static_cast<int>(l.weight.size()));
            take(l.bias.data(), static_cast<int>(l.bias.size()));
        };
        layer(fLook);
        layer(fTell);
        layer(fMix);
        take(fGruIn.weight.data(), static_cast<int>(fGruIn.weight.size()));
        take(fGruState.weight.data(), static_cast<int>(fGruState.weight.size()));
        take(fGruIn.bias.data(), static_cast<int>(fGruIn.bias.size()));
        take(fGruState.bias.data(), static_cast<int>(fGruState.bias.size()));
        layer(fTell2);
        layer(fMix2);
        layer(fOut);
        layer(fNone);
        for (int n = 0; n < kNotes; ++n)
        {
            const float p = static_cast<float>(n) / 34.0f - 1.0f;
            fPitch[0][static_cast<size_t>(n)] = p;
            fPitch[1][static_cast<size_t>(n)] = p * p;
        }
        reset();
    }

    void reset()
    {
        for (Row& row : fState)
            row.fill(0.0f);
        fActive.fill(-20.0f);
        fOnset.fill(-20.0f);
        fLead.fill(-20.0f);
        fLeadNone = 0.0f;
    }

    const float* active() const { return fActive.data(); }
    const float* onset() const { return fOnset.data(); }
    const float* lead() const { return fLead.data(); } // (compare with leadNone())
    float leadNone() const { return fLeadNone; }

    // The next hop, or (`peek`) only a look: what it hears now, without remembering it
    void process(const std::array<float, NoteFeatures::kCount>& x, bool peek = false)
    {
        constexpr int bins = NoteFeatures::kSpectrumBins;
        // the spectra, a third of a semitone each a row of its own, so that every place a note looks at is a run of 68
        for (int s = 0; s < NoteFeatures::kSpectra; ++s)
            for (int d = 0; d < 3; ++d)
            {
                float* row = fSpectra[static_cast<size_t>(s * 3 + d)].data() + kBelow;
                const float* from = x.data() + s * bins + d;
                for (int i = 0; i < bins / 3; ++i)
                    row[i] = from[3 * i];
            }
        const float* periods = x.data() + NoteFeatures::kSpectra * bins;
        for (int d = 0; d < 3; ++d)
            for (int n = 0; n < kNotes; ++n)
                fPeriods[static_cast<size_t>(d)][static_cast<size_t>(kBelow + n)] = periods[3 * n + d];
        const float* globals = periods + NoteFeatures::kPeriodBins;
        for (int g = 0; g < NoteFeatures::kGlobals; ++g)
            fGlobals[static_cast<size_t>(g)].fill(globals[g]);

        // what each note sees
        std::array<const float*, kSees> sees;
        int k = 0;
        for (int s = 0; s < NoteFeatures::kSpectra; ++s)
            for (const int h : kHarmonics)
                for (int d = -1; d <= 1; ++d)
                {
                    const int bin = h + 1 + d + 3 * kBelow;
                    sees[static_cast<size_t>(k++)] = fSpectra[static_cast<size_t>(s * 3 + bin % 3)].data() + bin / 3;
                }
        for (int d = 0; d < 3; ++d)
            sees[static_cast<size_t>(k++)] = fPeriods[static_cast<size_t>(d)].data() + kBelow;
        sees[static_cast<size_t>(k++)] = fPeriods[1].data() + kBelow - 12; // twice the period
        for (const Row& row : fGlobals)
            sees[static_cast<size_t>(k++)] = row.data();
        sees[static_cast<size_t>(k++)] = fPitch[0].data();
        sees[static_cast<size_t>(k++)] = fPitch[1].data();
        dense(fLook, sees, fSeen);
        rectify(fSeen);

        // ... and what the notes around it do
        std::array<const float*, kWide> seen;
        for (int i = 0; i < kWide; ++i)
            seen[static_cast<size_t>(i)] = fSeen[static_cast<size_t>(i)].data();
        dense(fTell, seen, fTold);
        std::array<const float*, kWide + kNarrow * kPlaces> mix;
        std::copy(seen.begin(), seen.end(), mix.begin());
        lookAround<kNarrow>(fTold, fAround, fMost, mix.data() + kWide);
        dense(fMix, mix, fMixed);
        rectify(fMixed);

        if (peek)
            fKept = fState;
        remember();

        std::array<const float*, kState> state;
        for (int i = 0; i < kState; ++i)
            state[static_cast<size_t>(i)] = fState[static_cast<size_t>(i)].data();
        dense(fTell2, state, fTold2);
        std::array<const float*, kState + kNarrow2 * kPlaces> mix2;
        std::copy(state.begin(), state.end(), mix2.begin());
        lookAround<kNarrow2>(fTold2, fAround2, fMost2, mix2.data() + kState);
        dense(fMix2, mix2, fLastRows);
        rectify(fLastRows);
        std::array<const float*, kLast> last;
        for (int i = 0; i < kLast; ++i)
            last[static_cast<size_t>(i)] = fLastRows[static_cast<size_t>(i)].data();
        std::array<Row, 3> out;
        dense(fOut, last, out);
        std::copy_n(out[0].begin(), kNotes, fActive.begin());
        std::copy_n(out[1].begin(), kNotes, fOnset.begin());
        std::copy_n(out[2].begin(), kNotes, fLead.begin());
        fLeadNone = fNone.bias[0];
        for (int i = 0; i < kNarrow2; ++i)
            fLeadNone += fNone.weight[static_cast<size_t>(i)] * fMost2[static_cast<size_t>(i)][0];
        for (int g = 0; g < NoteFeatures::kGlobals; ++g)
            fLeadNone += fNone.weight[static_cast<size_t>(kNarrow2 + g)] * globals[g];
        if (peek)
            fState = fKept;
    }

private:
    static constexpr int kWidth = 72; // the notes, and padding to whole vectors
    static constexpr std::array<int, 9> kHarmonics = { -36, 0, 36, 57, 72, 84, 93, 101, 108 };
    static constexpr std::array<int, 26> kAround = { -36, -31, -28, -24, -19, -16, -12, -7, -5, -4, -3, -2, -1,
                                                     1, 2, 3, 4, 5, 7, 12, 16, 19, 24, 28, 31, 36 };
    static constexpr int kPlaces = static_cast<int>(kAround.size()) + 1;
    static constexpr int kSees = NoteFeatures::kSpectra * static_cast<int>(kHarmonics.size()) * 3 + 4 + NoteFeatures::kGlobals + 2;
    static constexpr int kBelow = 40; // room before the first note and after the last
    using Row = std::array<float, kWidth>;
    using LongRow = std::array<float, kBelow + 112>;

    template <int in, int out>
    struct Layer {
        std::array<float, static_cast<size_t>(in * out)> weight {};
        std::array<float, static_cast<size_t>(out)> bias {};
    };

    // out = weight * in + bias, for every note: four outputs and 24 notes at a time, so that the sums stay in registers
    template <int in, int count>
    static void dense(const Layer<in, count>& layer, const std::array<const float*, static_cast<size_t>(in)>& from, std::array<Row, static_cast<size_t>(count)>& to)
    {
        int o = 0;
        for (; o + 4 <= count; o += 4)
            for (int n = 0; n < kWidth; n += 24)
                sums<4>(layer.weight.data() + o * in, layer.bias.data() + o, from.data(), in, n, to.data() + o);
        if constexpr (count % 4 != 0)
            for (; o < count; ++o)
                for (int n = 0; n < kWidth; n += 24)
                    sums<1>(layer.weight.data() + o * in, layer.bias.data() + o, from.data(), in, n, to.data() + o);
    }

    template <int rows>
    static void sums(const float* weight, const float* bias, const float* const* from, int in, int n, Row* to)
    {
#if defined(__AVX2__)
        __m256 sum[rows][3];
        for (int r = 0; r < rows; ++r)
            sum[r][0] = sum[r][1] = sum[r][2] = _mm256_set1_ps(bias[r]);
        for (int i = 0; i < in; ++i)
        {
            const float* x = from[i] + n;
            const __m256 a = _mm256_loadu_ps(x), b = _mm256_loadu_ps(x + 8), c = _mm256_loadu_ps(x + 16);
            for (int r = 0; r < rows; ++r)
            {
                const __m256 w = _mm256_broadcast_ss(weight + r * in + i);
                sum[r][0] = _mm256_fmadd_ps(w, a, sum[r][0]);
                sum[r][1] = _mm256_fmadd_ps(w, b, sum[r][1]);
                sum[r][2] = _mm256_fmadd_ps(w, c, sum[r][2]);
            }
        }
        for (int r = 0; r < rows; ++r)
            for (int k = 0; k < 3; ++k)
                _mm256_storeu_ps(to[r].data() + n + 8 * k, sum[r][k]);
#elif defined(__aarch64__)
        // (twelve notes at a time: four rows' sums, the notes and a weight fit the registers)
        for (int half = 0; half < 24; half += 12)
        {
            float32x4_t sum[rows][3];
            for (int r = 0; r < rows; ++r)
                sum[r][0] = sum[r][1] = sum[r][2] = vdupq_n_f32(bias[r]);
            for (int i = 0; i < in; ++i)
            {
                const float* x = from[i] + n + half;
                const float32x4_t a = vld1q_f32(x), b = vld1q_f32(x + 4), c = vld1q_f32(x + 8);
                for (int r = 0; r < rows; ++r)
                {
                    const float32x4_t w = vld1q_dup_f32(weight + r * in + i);
                    sum[r][0] = vfmaq_f32(sum[r][0], w, a);
                    sum[r][1] = vfmaq_f32(sum[r][1], w, b);
                    sum[r][2] = vfmaq_f32(sum[r][2], w, c);
                }
            }
            for (int r = 0; r < rows; ++r)
                for (int k = 0; k < 3; ++k)
                    vst1q_f32(to[r].data() + n + half + 4 * k, sum[r][k]);
        }
#else
        for (int r = 0; r < rows; ++r)
        {
            float sum[24];
            std::fill_n(sum, 24, bias[r]);
            for (int i = 0; i < in; ++i)
            {
                const float w = weight[r * in + i];
                const float* x = from[i] + n;
                for (int k = 0; k < 24; ++k)
                    sum[k] += w * x[k];
            }
            std::copy_n(sum, 24, to[r].data() + n);
        }
#endif
    }

    template <size_t count>
    static void rectify(std::array<Row, count>& rows)
    {
        for (Row& row : rows)
            for (float& v : row)
                v = std::max(v, 0.0f);
    }

    // The rows as each note's neighbours have them (0 past the ends), and the most any note has
    template <int count>
    static void lookAround(const std::array<Row, count>& rows, std::array<LongRow, count>& around, std::array<Row, count>& most, const float** to)
    {
        for (size_t i = 0; i < count; ++i)
        {
            std::copy_n(rows[i].begin(), kNotes, around[i].begin() + kBelow);
            most[i].fill(*std::max_element(rows[i].begin(), rows[i].begin() + kNotes));
        }
        for (const int d : kAround)
            for (size_t i = 0; i < count; ++i)
                *to++ = around[i].data() + kBelow + d;
        for (size_t i = 0; i < count; ++i)
            *to++ = most[i].data();
    }

    // exp by the exponent's bits and a polynomial for the rest (within 2e-6 of it), so that it vectorizes
    static float exponential(float x)
    {
        x = std::clamp(x * 1.44269504f, -60.0f, 60.0f);
        const auto whole = static_cast<int32_t>(x + 64.0f) - 64;
        const float f = x - static_cast<float>(whole);
        const float p = 1.0f + f * (0.693147182f + f * (0.240226462f + f * (0.0555032500f + f * (0.00961817800f + f * (0.00133952900f + f * 0.000154353f)))));
        return p * std::bit_cast<float>((whole + 127) << 23);
    }
    static float sigmoid(float x) { return 1.0f / (1.0f + exponential(-x)); }

    void remember()
    {
        std::array<const float*, kState> in, state;
        for (int i = 0; i < kState; ++i)
        {
            in[static_cast<size_t>(i)] = fMixed[static_cast<size_t>(i)].data();
            state[static_cast<size_t>(i)] = fState[static_cast<size_t>(i)].data();
        }
        dense(fGruIn, in, fFromIn);
        dense(fGruState, state, fFromState);
        for (size_t i = 0; i < kState; ++i)
        {
            const Row &r1 = fFromIn[i], &r2 = fFromState[i], &z1 = fFromIn[i + kState], &z2 = fFromState[i + kState];
            const Row &n1 = fFromIn[i + 2 * kState], &n2 = fFromState[i + 2 * kState];
            Row& h = fState[i];
            for (size_t n = 0; n < kWidth; ++n)
            {
                const float r = sigmoid(r1[n] + r2[n]), z = sigmoid(z1[n] + z2[n]);
                const float fresh = 2.0f * sigmoid(2.0f * (n1[n] + r * n2[n])) - 1.0f; // tanh
                h[n] = (1.0f - z) * fresh + z * h[n];
            }
        }
    }

    Layer<kSees, kWide> fLook;
    Layer<kWide, kNarrow> fTell;
    Layer<kWide + kNarrow * kPlaces, kState> fMix;
    Layer<kState, 3 * kState> fGruIn, fGruState;
    Layer<kState, kNarrow2> fTell2;
    Layer<kState + kNarrow2 * kPlaces, kLast> fMix2;
    Layer<kLast, 3> fOut;
    Layer<kNarrow2 + NoteFeatures::kGlobals, 1> fNone;

    std::array<std::array<float, kBelow + 160>, NoteFeatures::kSpectra * 3> fSpectra {};
    std::array<LongRow, 3> fPeriods {};
    std::array<Row, NoteFeatures::kGlobals> fGlobals {};
    std::array<Row, 2> fPitch {};
    std::array<Row, kWide> fSeen {};
    std::array<Row, kNarrow> fTold {}, fMost {};
    std::array<LongRow, kNarrow> fAround {};
    std::array<Row, kState> fMixed {}, fState {}, fKept {};
    std::array<Row, 3 * kState> fFromIn {}, fFromState {};
    std::array<Row, kNarrow2> fTold2 {}, fMost2 {};
    std::array<LongRow, kNarrow2> fAround2 {};
    std::array<Row, kLast> fLastRows {};
    std::array<float, kNotes> fActive {}, fOnset {}, fLead {};
    float fLeadNone = 0.0f;
};

} // namespace lunarrig
