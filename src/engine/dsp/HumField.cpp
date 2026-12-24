// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/dsp/HumField.hpp"

#include <AudioFFT.h>

#include <cstring>

namespace lunarrig {

namespace {

constexpr int kMaxH = HumField::kMaxHarmonics;
constexpr int kMaxT = HumField::kMaxTones;
constexpr int kLen = HumField::kLength;
constexpr int kToneAt = 2 * kMaxH; // where the whines' part of a row starts

// Eight sums side by side, so they're vectorized without fast-math. n is a multiple of 8.
float dot(const float* a, const float* b, int n)
{
    float s[8] = {};
    for (int i = 0; i < n; i += 8)
        for (int l = 0; l < 8; ++l)
            s[l] += a[i + l] * b[i + l];
    return (s[0] + s[4]) + (s[1] + s[5]) + ((s[2] + s[6]) + (s[3] + s[7]));
}

float dot3(const float* w, const float* a, const float* b, int n)
{
    float s[8] = {};
    for (int i = 0; i < n; i += 8)
        for (int l = 0; l < 8; ++l)
            s[l] += w[i + l] * a[i + l] * b[i + l];
    return (s[0] + s[4]) + (s[1] + s[5]) + ((s[2] + s[6]) + (s[3] + s[7]));
}

void addScaled(float* y, const float* x, float g, int n)
{
    for (int i = 0; i < n; ++i)
        y[i] += g * x[i];
}

float power(float re, float im) { return re * re + im * im; }

// The spectrum of the frame's window (Hann, its sum 1) d bins from a line, but for the phase e^(j pi d)
double hannAt(double d)
{
    if (std::abs(d) < 1e-6)
        return 1.0;
    const double one = 1.0 - d * d;
    if (std::abs(one) < 1e-6)
        return 0.5;
    return std::sin(M_PI * d) / (M_PI * d) / one;
}

// The inverse of a symmetric positive matrix (Cholesky); false if it isn't positive
template <int N> bool invert(const double (&m)[N][N], double (&out)[N][N], int n)
{
    double l[N][N] = {};
    for (int i = 0; i < n; ++i)
        for (int j = 0; j <= i; ++j)
        {
            double s = m[i][j];
            for (int k = 0; k < j; ++k)
                s -= l[i][k] * l[j][k];
            if (i == j)
            {
                if (!(s > 0.0))
                    return false;
                l[i][i] = std::sqrt(s);
            }
            else
                l[i][j] = s / l[j][j];
        }
    for (int c = 0; c < n; ++c)
    {
        double y[N] = {};
        for (int i = c; i < n; ++i)
        {
            double s = i == c ? 1.0 : 0.0;
            for (int k = c; k < i; ++k)
                s -= l[i][k] * y[k];
            y[i] = s / l[i][i];
        }
        for (int i = n - 1; i >= 0; --i)
        {
            double s = y[i];
            for (int k = i + 1; k < n; ++k)
                s -= l[k][i] * out[k][c];
            out[i][c] = s / l[i][i];
        }
    }
    return true;
}

// The eigenvalues (on the diagonal, unsorted) and vectors (columns) of a small symmetric matrix, by Jacobi rotations
template <int N> void eigen(double (&m)[N][N], double (&v)[N][N], int n)
{
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            v[i][j] = i == j ? 1.0 : 0.0;
    for (int sweep = 0; sweep < 12; ++sweep)
    {
        double off = 0.0, diag = 0.0;
        for (int i = 0; i < n; ++i)
        {
            diag += m[i][i] * m[i][i];
            for (int j = 0; j < i; ++j)
                off += m[i][j] * m[i][j];
        }
        if (off <= 1e-24 * diag)
            break;
        for (int p = 0; p < n - 1; ++p)
            for (int q = p + 1; q < n; ++q)
            {
                if (m[p][q] == 0.0)
                    continue;
                const double theta = (m[q][q] - m[p][p]) / (2.0 * m[p][q]);
                const double t = (theta >= 0.0 ? 1.0 : -1.0) / (std::abs(theta) + std::sqrt(theta * theta + 1.0));
                const double c = 1.0 / std::sqrt(t * t + 1.0), s = t * c;
                for (int k = 0; k < n; ++k)
                {
                    const double a = m[k][p], b = m[k][q];
                    m[k][p] = c * a - s * b;
                    m[k][q] = s * a + c * b;
                }
                for (int k = 0; k < n; ++k)
                {
                    const double a = m[p][k], b = m[q][k];
                    m[p][k] = c * a - s * b;
                    m[q][k] = s * a + c * b;
                }
                for (int k = 0; k < n; ++k)
                {
                    const double a = v[k][p], b = v[k][q];
                    v[k][p] = c * a - s * b;
                    v[k][q] = s * a + c * b;
                }
            }
    }
}

constexpr float kFloorVariance = 1e-16f; // of a harmonic, so nothing is trusted without end
constexpr float kNoiseScale = 2.0f;      // what's between the harmonics, as the harmonics' own uncertainty
constexpr float kLeftScale = 0.5f;       // and what the fit leaves of them
constexpr double kMixMemory = 0.995;     // of the mix, a frame, with nothing to go by
constexpr double kPhaseNoise = 1e-5;     // cycles a frame
constexpr double kFrequencyNoise = 1e-6; // cycles a cycle, a frame
constexpr int kToneWarmup = 40;          // quiet frames a whine is learnt from before it's taken away
constexpr int kToneLockFrames = 10;      // and to find its phase again
constexpr int kToneCoast = 300;          // frames without following it after which it has to
constexpr int kAcquireFrames = 20;
constexpr float kSearchSure = 25.0f;     // a phase's score, over what it would be by chance, to believe it
constexpr float kMostWhine = 30.0f;       // a whine against the hum it goes with, in what a file may say
constexpr float kHumStart = 0.30f, kHumFull = 0.45f; // how many of the harmonics must stand out

} // namespace

float HumField::Shapes::toneLevel(int tone) const
{
    double sum = 0.0;
    for (int k = 0; k < count; ++k)
        sum += double(spread[k]) * power(shape[k][kToneAt + tone], shape[k][kToneAt + kMaxT + tone]);
    return static_cast<float>(2.0 * std::sqrt(sum));
}

double HumField::Shapes::likeness(const Shapes& other, double* phase) const
{
    constexpr int kH = 100, kPhases = 1024;
    if (phase != nullptr)
        *phase = 0.0;
    if (!any() || !other.any())
        return 0.0;
    // both by the level of either, so the loud low harmonics don't decide
    double own[kH] = {}, theirs[kH] = {}, all = 0.0, allTheirs = 0.0;
    for (int h = 0; h < kH; ++h)
    {
        for (int k = 0; k < count; ++k)
            own[h] += double(spread[k]) * power(shape[k][h], shape[k][kMaxH + h]);
        for (int k = 0; k < other.count; ++k)
            theirs[h] += double(other.spread[k]) * power(other.shape[k][h], other.shape[k][kMaxH + h]);
        all += own[h];
        allTheirs += theirs[h];
    }
    std::vector<double> a(static_cast<size_t>(count * 2 * kH)), q(static_cast<size_t>(other.count * 2 * kH));
    double total = 0.0;
    for (int h = 0; h < kH; ++h)
    {
        const double w = 1.0 / std::sqrt(own[h] / (all + 1e-30) + theirs[h] / (allTheirs + 1e-30) + 1e-12);
        for (int k = 0; k < count; ++k)
            for (int part = 0; part < 2; ++part)
            {
                const double v = w * std::sqrt(std::max(double(spread[k]), 0.0)) * shape[k][part * kMaxH + h];
                a[static_cast<size_t>((2 * k + part) * kH + h)] = v;
                total += v * v;
            }
        for (int k = 0; k < other.count; ++k)
            for (int part = 0; part < 2; ++part)
                q[static_cast<size_t>((2 * k + part) * kH + h)] = w * other.shape[k][part * kMaxH + h];
    }
    // their directions, at right angles
    int n = 0;
    for (int k = 0; k < other.count; ++k)
    {
        double* const v = &q[static_cast<size_t>(k * 2 * kH)];
        double was = 0.0, is = 0.0;
        for (int i = 0; i < 2 * kH; ++i)
            was += v[i] * v[i];
        for (int j = 0; j < n; ++j)
        {
            const double* const u = &q[static_cast<size_t>(j * 2 * kH)];
            double d = 0.0;
            for (int i = 0; i < 2 * kH; ++i)
                d += u[i] * v[i];
            for (int i = 0; i < 2 * kH; ++i)
                v[i] -= d * u[i];
        }
        for (int i = 0; i < 2 * kH; ++i)
            is += v[i] * v[i];
        if (is <= 1e-6 * was || !(is > 0.0))
            continue;
        double* const to = &q[static_cast<size_t>(n++ * 2 * kH)];
        for (int i = 0; i < 2 * kH; ++i)
            to[i] = v[i] / std::sqrt(is);
    }
    double best = 0.0;
    for (int p = 0; p < kPhases; ++p)
    {
        double c[kH], s[kH], sum = 0.0;
        for (int h = 0; h < kH; ++h)
        {
            const double angle = 2.0 * M_PI * (((h + 1) * p) % kPhases) / kPhases;
            c[h] = std::cos(angle);
            s[h] = std::sin(angle);
        }
        for (int k = 0; k < count; ++k)
            for (int j = 0; j < n; ++j)
            {
                const double* const re = &a[static_cast<size_t>(2 * k * kH)], * const im = re + kH;
                const double* const qr = &q[static_cast<size_t>(j * 2 * kH)], * const qi = qr + kH;
                double d = 0.0;
                for (int h = 0; h < kH; ++h)
                    d += (re[h] * c[h] - im[h] * s[h]) * qr[h] + (re[h] * s[h] + im[h] * c[h]) * qi[h];
                sum += d * d;
            }
        if (sum > best)
        {
            best = sum;
            if (phase != nullptr)
                *phase = static_cast<double>(p) / kPhases;
        }
    }
    return total > 0.0 ? std::min(best / total, 1.0) : 0.0;
}

void HumField::Shapes::join(const Shapes& other)
{
    if (!other.any())
        return;
    if (!any())
    {
        *this = other;
        return;
    }
    // the other one at this one's phase
    auto turned = std::make_unique<Shapes>(other);
    double phase = 0.0;
    other.likeness(*this, &phase);
    for (int h = 0; h < kMaxH; ++h)
    {
        const double angle = 2.0 * M_PI * std::fmod((h + 1) * phase, 1.0);
        const float c = static_cast<float>(std::cos(angle)), s = static_cast<float>(std::sin(angle));
        for (int k = 0; k < turned->count; ++k)
        {
            float& re = turned->shape[k][h];
            float& im = turned->shape[k][kMaxH + h];
            const float r = re * c - im * s;
            im = re * s + im * c;
            re = r;
        }
    }

    // the best directions of both together: the columns, each as long as it was heard, and their products'
    // eigenvectors
    constexpr int kAll = 2 * kMaxShapes, kN = 2 * kMaxH;
    const Shapes* const from[2] = { this, turned.get() };
    std::vector<float> columns(static_cast<size_t>(kAll * kN));
    double sums[kAll][kAll] = {}, v[kAll][kAll];
    int n = 0;
    for (const Shapes* f : from)
        for (int k = 0; k < f->count; ++k, ++n)
        {
            const float g = std::sqrt(0.5f * std::max(f->spread[k], 0.0f));
            for (int i = 0; i < kN; ++i)
                columns[static_cast<size_t>(n * kN + i)] = g * f->shape[k][i];
        }
    for (int i = 0; i < n; ++i)
        for (int j = 0; j <= i; ++j)
            sums[i][j] = sums[j][i] = dot(&columns[static_cast<size_t>(i * kN)], &columns[static_cast<size_t>(j * kN)], kN);
    eigen(sums, v, n);
    int order[kAll];
    for (int i = 0; i < n; ++i)
        order[i] = i;
    std::sort(order, order + n, [&](int a, int b) { return sums[a][a] > sums[b][b]; });
    auto both = std::make_unique<Shapes>();
    both->hz = hz;
    for (int o = 0; o < n && both->count < kMaxShapes; ++o)
    {
        const double size = sums[order[o]][order[o]];
        if (!(size > 1e-6 * sums[order[0]][order[0]]) || !(size > 1e-20))
            break;
        float* const to = both->shape[both->count];
        for (int c = 0; c < n; ++c)
            addScaled(to, &columns[static_cast<size_t>(c * kN)], static_cast<float>(v[c][order[o]] / std::sqrt(size)), kN);
        both->spread[both->count++] = static_cast<float>(size);
    }

    // the whines: what each of the two makes of the new directions. The same whine in both is the two's average, once
    // turned to the same phase (which is arbitrary in each)
    float along[2][kMaxShapes][kMaxShapes] = {}; // the new directions along the old
    for (int w = 0; w < 2; ++w)
        for (int j = 0; j < both->count; ++j)
            for (int k = 0; k < from[w]->count; ++k)
                along[w][j][k] = dot(both->shape[j], from[w]->shape[k], kN);
    auto goes = [&](int w, int tone, int j, double& re, double& im) {
        re = im = 0.0;
        for (int k = 0; k < from[w]->count; ++k)
        {
            re += double(along[w][j][k]) * from[w]->shape[k][kToneAt + tone];
            im += double(along[w][j][k]) * from[w]->shape[k][kToneAt + kMaxT + tone];
        }
    };
    for (int w = 0; w < 2; ++w)
        for (int t = 0; t < from[w]->tones; ++t)
        {
            int same = -1;
            for (int u = 0; u < from[1 - w]->tones && same < 0; ++u)
                if (std::abs(from[1 - w]->toneHz[u] - from[w]->toneHz[t]) < 0.5)
                    same = u;
            if ((same >= 0 && w == 1) || both->tones >= kMaxTones)
                continue;
            const int to = both->tones++;
            both->toneHz[to] = from[w]->toneHz[t];
            double cr = 1.0, ci = 0.0;
            if (same >= 0)
            {
                double xr = 0.0, xi = 0.0;
                for (int j = 0; j < both->count; ++j)
                {
                    double ar, ai, br, bi;
                    goes(w, t, j, ar, ai);
                    goes(1 - w, same, j, br, bi);
                    xr += double(both->spread[j]) * (ar * br + ai * bi);
                    xi += double(both->spread[j]) * (ai * br - ar * bi);
                }
                const double size = std::sqrt(xr * xr + xi * xi);
                cr = size > 0.0 ? xr / size : 1.0;
                ci = size > 0.0 ? xi / size : 0.0;
            }
            for (int j = 0; j < both->count; ++j)
            {
                double re, im;
                goes(w, t, j, re, im);
                if (same >= 0)
                {
                    double br, bi;
                    goes(1 - w, same, j, br, bi);
                    re = 0.5 * (re + br * cr - bi * ci);
                    im = 0.5 * (im + br * ci + bi * cr);
                }
                both->shape[j][kToneAt + to] = static_cast<float>(re);
                both->shape[j][kToneAt + kMaxT + to] = static_cast<float>(im);
            }
        }
    *this = *both;
}

void HumField::Shapes::tidy()
{
    constexpr int kN = 2 * kMaxH;
    count = std::clamp(count, 0, kMaxShapes);
    tones = std::clamp(tones, 0, kMaxTones);
    int n = 0;
    for (int k = 0; k < count; ++k)
    {
        float* const v = shape[k];
        for (int i = 0; i < kLen; ++i)
            v[i] = std::isfinite(v[i]) ? std::clamp(v[i], -kMostWhine, kMostWhine) : 0.0f;
        const float level = std::isfinite(spread[k]) ? std::clamp(spread[k], 0.0f, 1.0f) : 0.0f;
        const float was = dot(v, v, kN);
        for (int pass = 0; pass < 2; ++pass)
            for (int j = 0; j < n; ++j)
                addScaled(v, shape[j], -dot(v, shape[j], kN), kN);
        const float is = dot(v, v, kN);
        if (level <= 0.0f || !(is > 1e-4f * was) || !(is > 1e-12f))
            continue;
        const float g = 1.0f / std::sqrt(is);
        for (int i = 0; i < kN; ++i)
            v[i] *= g;
        if (n != k)
            std::copy(v, v + kLen, shape[n]);
        spread[n++] = level;
    }
    for (int k = n; k < kMaxShapes; ++k)
    {
        std::fill(shape[k], shape[k] + kLen, 0.0f);
        spread[k] = 0.0f;
    }
    count = n;
    for (int t = tones; t < kMaxTones; ++t)
        for (int k = 0; k < n; ++k)
            shape[k][kToneAt + t] = shape[k][kToneAt + kMaxT + t] = 0.0f;
}

HumField::HumField() = default;
HumField::~HumField() = default;

void HumField::prepare(double sampleRate)
{
    fSampleRate = sampleRate;
    fRingSize = static_cast<int>((kCycles + 2.0) * sampleRate / (50.0 - kMaxDeviationHz)) + 4 * SincReader::kTaps;
    fRing.assign(static_cast<size_t>(2 * fRingSize), 0.0f);
    fTime.assign(kFrame, 0.0f);
    fWindow.resize(kFrame);
    for (int j = 0; j < kFrame; ++j)
        fWindow[static_cast<size_t>(j)] = static_cast<float>((1.0 - std::cos(2.0 * M_PI * j / kFrame)) / kFrame);
    fFft = std::make_unique<audiofft::AudioFFT>();
    fFft->init(kFrame);
    fRe.assign(audiofft::AudioFFT::ComplexSize(kFrame), 0.0f);
    fIm.assign(fRe.size(), 0.0f);
    fTableFft = std::make_unique<audiofft::AudioFFT>();
    fTableFft->init(kTable);
    fTableRe.assign(audiofft::AudioFFT::ComplexSize(kTable), 0.0f);
    fTableIm.assign(fTableRe.size(), 0.0f);
    fReader.prepare();
    for (std::vector<float>* v : { &fZ, &fLeft, &fVar, &fPred, &fTurn, &fRotated })
        v->assign(kLen, 0.0f);
    fOff.assign(kMaxH, 0.0f);
    fJac.assign(2 * kLen, 0.0f);
    fOldZ.assign(kCycles * 2 * kMaxH, 0.0f);
    fTurnRe.assign(kMaxH, 0.0);
    fTurnIm.assign(kMaxH, 0.0);
    fScore.assign(kTable, 0.0f);
    for (std::vector<float>& t : fTables)
        t.assign(kTable + 3, 0.0f);
    fFinder.prepare(sampleRate);
    fFinder.setMains(fMains);
    reset();
}

void HumField::setMains(double hz)
{
    hz = hz < 55.0 ? 50.0 : 60.0;
    if (hz == fMains)
        return;
    fMains = hz;
    fFinder.setMains(hz);
    if (!fRing.empty())
        reset();
}

void HumField::reset()
{
    fH = std::clamp(static_cast<int>(std::min(kTopHz, 0.42 * fSampleRate) / fMains), 16, kMaxH);
    std::fill(fRing.begin(), fRing.end(), 0.0f);
    fRingPos = 0;
    fNow = 0;
    fPhase = 0.0;
    fPeriod = fSampleRate / fMains;
    fShapes.count = 0;
    fShapes.hz = fMains;
    fShapes.tones = 0;
    std::memset(fShapes.spread, 0, sizeof(fShapes.spread));
    std::memset(fShapes.shape, 0, sizeof(fShapes.shape));
    fCount = 0.0;
    fUsualCount = 0;
    fLowUsual = fHighUsual = 0.0;
    fHissFloor = fLowFloor = 0.0f;
    fLevelPos = fLevelCount = 0;
    fLayerCount = fLayer = 0;
    fFrameCount = 0;
    fFinder.reset();
    for (Tone& t : fTone)
        t = Tone {};
    resync();
    fMode = Mode::Acquire;
}

void HumField::resync()
{
    fStage = -1;
    fTickCount = 0;
    fFilled = 0;
    fNudge = 0.0;
    fNudgeLeft = 0;
    fOldCount = fOldPos = 0;
    fAcquired = 0;
    std::fill(fTurnRe.begin(), fTurnRe.end(), 0.0);
    std::fill(fTurnIm.begin(), fTurnIm.end(), 0.0);
    fQuiet = fStandOut = fMatch = fHumness = 0.0f;
    fLost = fSinceSearch = fUnfamiliar = 0;
    mute();
    resetFilter(3e-4);
    for (int k = 0; k < fShapes.tones; ++k)
    {
        fTone[k].locking = kToneLockFrames;
        fTone[k].lockRe = fTone[k].lockIm = 0.0;
    }
    if (fShapes.any())
        startSearch(true);
    else
        fMode = Mode::Acquire;
}

// Takes nothing away until the next frame says what
void HumField::mute()
{
    for (std::vector<float>& t : fTables)
        std::fill(t.begin(), t.end(), 0.0f);
    fFade = 1.0f;
    fFadeStep = 0.0f;
    fLevel = 0.0f;
    for (int k = 0; k < kMaxT; ++k)
        fAmpC[k] = fAmpS[k] = fRampC[k] = fRampS[k] = 0.0f;
    fRampLeft = 0;
}

void HumField::resetFilter(double frequencySpread)
{
    std::memset(fMix, 0, sizeof(fMix));
    std::memset(fCov, 0, sizeof(fCov));
    for (int k = 0; k < kMaxShapes; ++k)
        fCov[k][k] = std::max(4.0 * fShapes.spread[k], 1e-14);
    fCov[kMaxShapes][kMaxShapes] = 1e-6;
    fCov[kMaxShapes + 1][kMaxShapes + 1] = frequencySpread * frequencySpread;
}

float HumField::process(float x)
{
    fRing[static_cast<size_t>(fRingPos)] = x;
    fRing[static_cast<size_t>(fRingPos + fRingSize)] = x;
    if (++fRingPos >= fRingSize)
        fRingPos = 0;
    ++fNow;
    ++fFilled;

    // the hum now: both waveforms at the phase, through Catmull-Rom
    const double pos = fPhase * kTable;
    const int i = std::min(static_cast<int>(pos), kTable - 1);
    const float t = static_cast<float>(pos - i), t2 = t * t, t3 = t2 * t;
    const float c0 = 0.5f * (-t3 + 2.0f * t2 - t), c1 = 0.5f * (3.0f * t3 - 5.0f * t2 + 2.0f);
    const float c2 = 0.5f * (-3.0f * t3 + 4.0f * t2 + t), c3 = 0.5f * (t3 - t2);
    const float* a = fTables[fTableNow].data() + i;
    float hum = c0 * a[0] + c1 * a[1] + c2 * a[2] + c3 * a[3];
    if (fFade < 1.0f)
    {
        const float* b = fTables[1 - fTableNow].data() + i;
        const float old = c0 * b[0] + c1 * b[1] + c2 * b[2] + c3 * b[3];
        hum = old + fFade * (hum - old);
        fFade = std::min(fFade + fFadeStep, 1.0f);
    }
    // the whines
    if (fShapes.tones > 0)
    {
        float s[8] = {};
        for (int k = 0; k < fShapes.tones; k += 8)
            for (int l = 0; l < 8; ++l)
            {
                const int n = k + l;
                s[l] += fAmpC[n] * fOscC[n] - fAmpS[n] * fOscS[n];
                const float c = fOscC[n] * fTurnC[n] - fOscS[n] * fTurnS[n];
                fOscS[n] = fOscC[n] * fTurnS[n] + fOscS[n] * fTurnC[n];
                fOscC[n] = c;
                fAmpC[n] += fRampC[n];
                fAmpS[n] += fRampS[n];
            }
        hum += (s[0] + s[4]) + (s[1] + s[5]) + ((s[2] + s[6]) + (s[3] + s[7]));
        if (fRampLeft > 0 && --fRampLeft == 0)
            for (int k = 0; k < kMaxT; ++k)
                fRampC[k] = fRampS[k] = 0.0f;
    }
    if (!fHold && fMode == Mode::Track)
        fFinder.process(x - hum, fQuiet >= 0.6f);

    fPhase += 1.0 / fPeriod;
    if (fNudgeLeft > 0)
    {
        fPhase += fNudge;
        --fNudgeLeft;
    }
    if (fPhase >= 1.0)
    {
        fPhase -= 1.0;
        // a cycle is complete: look at the last kCycles (unless the last frame is still being worked on)
        if (fStage < 0 && fFilled > static_cast<int64_t>((kCycles + 0.1) * fPeriod) + SincReader::kTaps)
        {
            fStage = 0;
            fTickCount = 0;
            fFrameEnd = static_cast<double>(fNow) - fPhase * fPeriod;
            fFramePeriod = fPeriod;
        }
    }
    else if (fPhase < 0.0)
        fPhase += 1.0;
    if (fStage >= 0 && ++fTickCount >= kTick)
    {
        fTickCount = 0;
        step();
    }
    return x - fAmount * hum;
}

// A step of the frame's work, every kTick samples
void HumField::step()
{
    constexpr int kChunks = kFrame / kChunk;
    if (fStage < kChunks)
    {
        readChunk(fStage++);
        return;
    }
    if (fMode == Mode::Search && fStage > kChunks + 2)
    {
        searchStep();
        return;
    }
    switch (fStage++ - kChunks)
    {
    case 0:
        fFft->fft(fTime.data(), fRe.data(), fIm.data());
        break;
    case 1:
        measure();
        break;
    case 2:
        judge();
        if (fMode == Mode::Acquire)
        {
            acquire();
            ++fFrameCount;
            fStage = -1;
        }
        else if (fMode == Mode::Search && fStandOut < kHumStart)
        {
            ++fFrameCount;
            fStage = -1; // (nothing to find the phase by yet)
        }
        else if (fMode == Mode::Search)
        {
            fSearchLayer = fSearchShape = 0;
            fBestScore = -1.0f;
            fNowScore = 0.0f;
            std::fill(fScore.begin(), fScore.end(), 0.0f);
        }
        break;
    case 3:
        fit();
        if (fMode == Mode::Search)
            fStage = -1; // (it can't place this hum: the search starts with the next frame)
        break;
    case 4:
        if (fFrameCount % 2 == 0)
            learn();
        break;
    case 5:
        learnTones();
        break;
    default:
        render();
        ++fFrameCount;
        fStage = -1;
        break;
    }
}

void HumField::readChunk(int chunk)
{
    const double step = fFramePeriod / kPoints;
    const double start = fFrameEnd - kCycles * fFramePeriod - static_cast<double>(fNow - fRingPos); // from the ring's start
    for (int j = chunk * kChunk; j < (chunk + 1) * kChunk; ++j)
    {
        const double at = start + j * step;
        const double whole = std::floor(at);
        int from = static_cast<int>(whole) - (SincReader::kHalf - 1);
        if (from < 0)
            from += fRingSize;
        fTime[static_cast<size_t>(j)] = fWindow[static_cast<size_t>(j)]
            * fReader.read(fRing.data() + std::clamp(from, 0, 2 * fRingSize - SincReader::kTaps), static_cast<float>(at - whole));
    }
}

// The harmonics out of the frame's spectrum, and how loud it is between them
void HumField::measure()
{
    // the whines first: a harmonic's bin holds some of any near it
    for (int k = 0; k < fShapes.tones; ++k)
    {
        Tone& t = fTone[k];
        t.takenRe = t.takenIm = 0.0f;
        if (t.learnt < kToneWarmup || t.locking > 0)
            continue;
        float re = 0.0f, im = 0.0f;
        for (int s = 0; s < fShapes.count; ++s)
        {
            re += fMix[s] * fShapes.shape[s][kToneAt + k];
            im += fMix[s] * fShapes.shape[s][kToneAt + kMaxT + k];
        }
        const double bins = t.omega / (2.0 * M_PI) * kCycles * fFramePeriod;
        const double at = toneTheta(t, fFrameEnd) - 2.0 * M_PI * bins; // at the frame's start
        const int b0 = static_cast<int>(std::lround(bins));
        for (int b = b0 - 4; b <= b0 + 4; ++b)
        {
            if (b % kCycles != 0 || b <= 0 || b > kCycles * fH)
                continue;
            const double d = bins - b;
            const double w = hannAt(d), angle = at + M_PI * d;
            const float c = static_cast<float>(w * std::cos(angle)), s = static_cast<float>(w * std::sin(angle));
            fRe[static_cast<size_t>(b)] -= re * c - im * s;
            fIm[static_cast<size_t>(b)] -= re * s + im * c;
            if (std::abs(d) < 0.5 * kCycles) // (the harmonic nearest it)
            {
                t.takenRe = re * c - im * s;
                t.takenIm = re * s + im * c;
            }
        }
    }
    std::fill(fZ.begin(), fZ.end(), 0.0f);
    float between[kMaxH + 5] = {};
    for (int h = 1; h <= fH; ++h)
    {
        const int b = kCycles * h;
        fZ[static_cast<size_t>(h - 1)] = fRe[static_cast<size_t>(b)];
        fZ[static_cast<size_t>(kMaxH + h - 1)] = fIm[static_cast<size_t>(b)];
        between[h + 1] = 0.5f * (power(fRe[static_cast<size_t>(b - 2)], fIm[static_cast<size_t>(b - 2)])
                                 + power(fRe[static_cast<size_t>(b + 2)], fIm[static_cast<size_t>(b + 2)]));
    }
    between[0] = between[1] = between[2];
    between[fH + 2] = between[fH + 3] = between[fH + 1];
    for (int h = 0; h < fH; ++h)
        fOff[static_cast<size_t>(h)]
            = 0.2f * (between[h] + between[h + 1] + between[h + 2] + between[h + 3] + between[h + 4]);
}

// Whether only hum is heard: then most of the harmonics stand out over what's between them, which neither a guitar nor
// hiss does; and the lows between them, where a note is loudest, are about as quiet as they usually are
void HumField::judge()
{
    const int from = std::max(1, static_cast<int>(1000.0 / fMains)), to = std::min(fH, static_cast<int>(8000.0 / fMains));
    const int lowFrom = std::max(1, static_cast<int>(120.0 / fMains)), lowTo = static_cast<int>(900.0 / fMains);
    int standing = 0;
    float low = 0.0f, high = 0.0f, all = 0.0f, lows = 0.0f;
    for (int h = from; h <= to; ++h)
    {
        const float p = power(fZ[static_cast<size_t>(h - 1)], fZ[static_cast<size_t>(kMaxH + h - 1)]);
        const float off = fOff[static_cast<size_t>(h - 1)];
        standing += p > 4.0f * off;
        high += off;
        all += p + off;
    }
    for (int h = lowFrom; h <= lowTo; ++h)
    {
        low += fOff[static_cast<size_t>(h - 1)];
        lows += power(fZ[static_cast<size_t>(h - 1)], fZ[static_cast<size_t>(kMaxH + h - 1)]) + fOff[static_cast<size_t>(h - 1)];
    }
    fStandOut = static_cast<float>(standing) / static_cast<float>(to - from + 1);
    fLowOff = low;
    fHighOff = high;
    fHumness = std::clamp((fStandOut - kHumStart) / (kHumFull - kHumStart), 0.0f, 1.0f);
    // (or, where the noise between them is loud too, fewer stand out but they're still as the shapes have them)
    if (fMode == Mode::Track && fStandOut > 0.2f)
        fHumness = std::max(fHumness, std::clamp((fMatch - 0.45f) / 0.15f, 0.0f, 1.0f));

    const double lowDb = 10.0 * std::log10(low + 1e-20), highDb = 10.0 * std::log10(high + 1e-20);
    float usual = 1.0f;
    if (fUsualCount > 0) // (the highs' noise turns with the guitar as the hum does, so they may grow further)
        usual = static_cast<float>(std::clamp(1.0 - (std::max(lowDb - fLowUsual - 12.0, highDb - fHighUsual - 18.0)) / 6.0, 0.0, 1.0));
    const float hum = fHumness * usual;
    if (hum > 0.0f)
    {
        const double g = hum * std::max(1.0 / (fUsualCount + 1), 1.0 / 120.0);
        fLowUsual = fUsualCount == 0 ? lowDb : fLowUsual + g * (lowDb - fLowUsual);
        fHighUsual = fUsualCount == 0 ? highDb : fHighUsual + g * (highDb - fHighUsual);
        fUsualCount = std::min(fUsualCount + 1, 120);
    }

    // or there's next to no hum (a humbucker), and it's as quiet as it gets, steadily. (The lows are let 15 dB over the
    // rest: a guitar being handled thumps. A note whose highs have died away is far louder.)
    auto floorOf = [](float& floor, float now) {
        floor = std::max(floor > 0.0f ? std::min(floor * 1.0038f, now) : now, 1e-17f); // (up by 1 dB a second)
    };
    const bool nothing = all < 1e-16f; // digital silence: no guitar there to learn from
    if (!nothing)
    {
        floorOf(fHissFloor, all);
        floorOf(fLowFloor, lows);
    }
    const float still = nothing ? 0.0f : std::clamp(3.0f - all / fHissFloor, 0.0f, 1.0f)
        * std::clamp(2.0f - lows / std::max(32.0f * all, 3.0f * fLowFloor), 0.0f, 1.0f);
    fLevels[fLevelPos] = all;
    fLevelPos = (fLevelPos + 1) % 30;
    fLevelCount = std::min(fLevelCount + 1, 30);
    float lo = fLevels[0], hi = fLevels[0];
    for (int k = 1; k < fLevelCount; ++k)
    {
        lo = std::min(lo, fLevels[k]);
        hi = std::max(hi, fLevels[k]);
    }
    const float hiss = fLevelCount >= 30 && hi <= 2.5f * lo ? still : 0.0f;
    fQuiet = std::min(std::max(hum, hiss), fQuiet + 0.25f);
    ++fSinceSearch;
}

// The mains' exact frequency, from how far each harmonic turns between frames that don't overlap
void HumField::acquire()
{
    float* slot = &fOldZ[static_cast<size_t>(fOldPos * 2 * kMaxH)]; // kCycles frames ago
    if (fStandOut >= kHumStart && fOldCount >= kCycles)
    {
        for (int h = 0; h < fH; ++h)
        {
            const float ar = fZ[static_cast<size_t>(h)], ai = fZ[static_cast<size_t>(kMaxH + h)];
            const float br = slot[h], bi = slot[kMaxH + h];
            const float w = 1.0f / (std::sqrt(power(ar, ai) * power(br, bi)) + 2.0f * fOff[static_cast<size_t>(h)] + kFloorVariance);
            fTurnRe[static_cast<size_t>(h)] += w * (ar * br + ai * bi);
            fTurnIm[static_cast<size_t>(h)] += w * (ai * br - ar * bi);
        }
        ++fAcquired;
    }
    else if (fStandOut < 0.5f * kHumStart && fAcquired > 0)
    {
        fAcquired = 0;
        std::fill(fTurnRe.begin(), fTurnRe.end(), 0.0);
        std::fill(fTurnIm.begin(), fTurnIm.end(), 0.0);
    }
    std::copy(fZ.begin(), fZ.begin() + 2 * kMaxH, slot);
    fOldPos = (fOldPos + 1) % kCycles;
    fOldCount = std::min(fOldCount + 1, kCycles);
    if (fAcquired < kAcquireFrames)
        return;

    // the turn a cycle that explains them all: harmonic h turns h times as far
    double best = -1e300, at = 0.0, size = 0.0;
    for (int h = 0; h < fH; ++h)
        size += std::sqrt(fTurnRe[static_cast<size_t>(h)] * fTurnRe[static_cast<size_t>(h)]
                          + fTurnIm[static_cast<size_t>(h)] * fTurnIm[static_cast<size_t>(h)]);
    auto score = [&](double turn) {
        const double c = std::cos(2.0 * M_PI * kCycles * turn), s = std::sin(2.0 * M_PI * kCycles * turn);
        double cr = 1.0, ci = 0.0, acc = 0.0;
        for (int h = 0; h < fH; ++h)
        {
            const double next = cr * c - ci * s;
            ci = cr * s + ci * c;
            cr = next;
            acc += fTurnRe[static_cast<size_t>(h)] * cr + fTurnIm[static_cast<size_t>(h)] * ci;
        }
        return acc;
    };
    const double range = kMaxDeviationHz / fMains;
    for (double turn = -range; turn <= range; turn += 1.5e-4)
        if (const double sc = score(turn); sc > best)
        {
            best = sc;
            at = turn;
        }
    for (double step = 7.5e-5; step > 1e-7; step *= 0.5)
        for (const double turn : { at - step, at + step })
            if (const double sc = score(turn); sc > best)
            {
                best = sc;
                at = turn;
            }
    fAcquired = 0;
    std::fill(fTurnRe.begin(), fTurnRe.end(), 0.0);
    std::fill(fTurnIm.begin(), fTurnIm.end(), 0.0);
    if (best < 0.5 * size)
        return; // they don't agree: it isn't hum
    fPeriod = std::clamp(fPeriod / (1.0 + at), fSampleRate / (fMains + kMaxDeviationHz), fSampleRate / (fMains - kMaxDeviationHz));
    resetFilter(3e-5);
    if (fShapes.any())
        startSearch(true);
    else
        fMode = Mode::Track;
}

// The mix, the phase and the mains' frequency, from this frame's harmonics and whines
void HumField::fit()
{
    const int n = fShapes.count;
    constexpr int kD = kMaxShapes, kV = kMaxShapes + 1; // the phase's and the frequency's place in the filter
    // what's expected before looking: the mix fades towards nothing, the phase has turned by the frequency's error
    for (int i = 0; i < n; ++i)
    {
        fMix[i] *= static_cast<float>(kMixMemory);
        for (int j = 0; j < n; ++j)
            fCov[i][j] *= kMixMemory * kMixMemory;
        for (const int j : { kD, kV })
        {
            fCov[i][j] *= kMixMemory;
            fCov[j][i] = fCov[i][j];
        }
        fCov[i][i] += (1.0 - kMixMemory * kMixMemory) * fShapes.spread[i] + 1e-18;
    }
    for (int i = 0; i < n; ++i)
    {
        fCov[i][kD] += fCov[i][kV];
        fCov[kD][i] = fCov[i][kD];
    }
    fCov[kD][kD] += 2.0 * fCov[kD][kV] + fCov[kV][kV] + kPhaseNoise * kPhaseNoise;
    fCov[kD][kV] += fCov[kV][kV];
    fCov[kV][kD] = fCov[kD][kV];
    fCov[kV][kV] += kFrequencyNoise * kFrequencyNoise;

    std::fill(fPred.begin(), fPred.end(), 0.0f);
    for (int k = 0; k < n; ++k)
        addScaled(fPred.data(), fShapes.shape[k], fMix[k], kLen);
    measureTones();
    if (n == 0)
    {
        std::copy(fZ.begin(), fZ.end(), fLeft.begin());
        std::copy(fZ.begin(), fZ.end(), fTurn.begin());
        fMatch = 0.0f;
        return;
    }

    // the filter's own order: the mix, then the phase and the frequency
    const int m = n + 2;
    auto place = [&](int i) { return i < n ? i : kD + (i - n); };
    double cov[kStates][kStates] = {}, prior[kStates][kStates] = {}, post[kStates][kStates] = {};
    for (int i = 0; i < m; ++i)
        for (int j = 0; j < m; ++j)
            cov[i][j] = fCov[place(i)][place(j)];
    if (!invert(cov, prior, m))
    {
        resetFilter(3e-5);
        return;
    }
    float mix[kMaxShapes];
    std::copy(fMix, fMix + n, mix);
    double turn = 0.0, speed = 0.0; // the phase's error at the frame's end, in cycles, and its growth a cycle
    float* const phaseRow = fJac.data();
    for (int pass = 0; pass < 2; ++pass)
    {
        // the harmonics turned back by the phase's error (at the frame's middle), against the mix of shapes
        const double angle = -2.0 * M_PI * (turn - 0.5 * kCycles * speed);
        const double c = std::cos(angle), s = std::sin(angle);
        double cr = 1.0, ci = 0.0;
        for (int h = 0; h < fH; ++h)
        {
            const double next = cr * c - ci * s;
            ci = cr * s + ci * c;
            cr = next;
            const float zr = fZ[static_cast<size_t>(h)], zi = fZ[static_cast<size_t>(kMaxH + h)];
            fTurn[static_cast<size_t>(h)] = static_cast<float>(zr * cr - zi * ci);
            fTurn[static_cast<size_t>(kMaxH + h)] = static_cast<float>(zr * ci + zi * cr);
        }
        std::copy(fZ.begin() + kToneAt, fZ.end(), fTurn.begin() + kToneAt);
        std::fill(fPred.begin(), fPred.end(), 0.0f);
        for (int k = 0; k < n; ++k)
            addScaled(fPred.data(), fShapes.shape[k], mix[k], kLen);
        for (int i = 0; i < kLen; ++i)
            fLeft[static_cast<size_t>(i)] = fTurn[static_cast<size_t>(i)] - fPred[static_cast<size_t>(i)];

        // how far each is trusted: as its surroundings are quiet, and as it (with its neighbours) agrees
        float left[kMaxH + 2] = {};
        for (int h = 0; h < fH; ++h)
            left[h + 1] = power(fLeft[static_cast<size_t>(h)], fLeft[static_cast<size_t>(kMaxH + h)]);
        left[0] = left[1];
        left[fH + 1] = left[fH];
        std::fill(fVar.begin(), fVar.end(), 0.0f);
        for (int h = 0; h < fH; ++h)
        {
            const float w = 1.0f / (kNoiseScale * fOff[static_cast<size_t>(h)]
                                    + kLeftScale * (left[h] + left[h + 1] + left[h + 2]) / 3.0f + kFloorVariance);
            fVar[static_cast<size_t>(h)] = fVar[static_cast<size_t>(kMaxH + h)] = w;
        }
        for (int k = 0; k < fShapes.tones; ++k)
            if (const Tone& t = fTone[k]; t.weight > 0.0f)
            {
                const float e = power(fLeft[static_cast<size_t>(kToneAt + k)], fLeft[static_cast<size_t>(kToneAt + kMaxT + k)]);
                fVar[static_cast<size_t>(kToneAt + k)] = fVar[static_cast<size_t>(kToneAt + kMaxT + k)]
                    = 1.0f / (1.0f / t.weight + kLeftScale * e);
            }

        // how the harmonics change with the phase
        const float twoPi = static_cast<float>(2.0 * M_PI);
        std::fill(phaseRow, phaseRow + kLen, 0.0f);
        for (int h = 0; h < fH; ++h)
        {
            phaseRow[h] = -twoPi * static_cast<float>(h + 1) * fPred[static_cast<size_t>(kMaxH + h)];
            phaseRow[kMaxH + h] = twoPi * static_cast<float>(h + 1) * fPred[static_cast<size_t>(h)];
        }

        double info[kStates][kStates] = {}, right[kStates] = {};
        const float* rows[kStates];
        for (int k = 0; k < n; ++k)
            rows[k] = fShapes.shape[k];
        rows[n] = phaseRow;
        const double lag = -0.5 * kCycles; // (the frequency's row is the phase's, times this)
        for (int i = 0; i <= n; ++i)
        {
            for (int j = 0; j <= i; ++j)
                info[i][j] = info[j][i] = dot3(fVar.data(), rows[i], rows[j], kLen);
            right[i] = dot3(fVar.data(), rows[i], fLeft.data(), kLen);
        }
        for (int j = 0; j <= n; ++j)
            info[n + 1][j] = info[j][n + 1] = lag * info[n][j];
        info[n + 1][n + 1] = lag * lag * info[n][n];
        right[n + 1] = lag * right[n];

        // from where it's looked at (mix, turn, speed) back to what was expected (fMix, 0, 0)
        double away[kStates];
        for (int k = 0; k < n; ++k)
            away[k] = mix[k] - fMix[k];
        away[n] = turn;
        away[n + 1] = speed;
        for (int i = 0; i < m; ++i)
            for (int j = 0; j < m; ++j)
                right[i] += info[i][j] * away[j];
        for (int i = 0; i < m; ++i)
            for (int j = 0; j < m; ++j)
                info[i][j] += prior[i][j];
        if (!invert(info, post, m))
        {
            resetFilter(3e-5);
            return;
        }
        double state[kStates] = {};
        for (int i = 0; i < m; ++i)
            for (int j = 0; j < m; ++j)
                state[i] += post[i][j] * right[j];
        for (int k = 0; k < n; ++k)
            mix[k] = static_cast<float>(fMix[k] + state[k]);
        turn = std::clamp(state[n], -0.02, 0.02);
        speed = std::clamp(state[n + 1], -0.002, 0.002);
    }
    std::copy(mix, mix + n, fMix);
    for (int i = 0; i < m; ++i)
        for (int j = 0; j < m; ++j)
            fCov[place(i)][place(j)] = 0.5 * (post[i][j] + post[j][i]);

    // the frame as the shapes see it, for learning, and how well they explain it
    const double angle = -2.0 * M_PI * (turn - 0.5 * kCycles * speed);
    const double c = std::cos(angle), s = std::sin(angle);
    double cr = 1.0, ci = 0.0;
    for (int h = 0; h < fH; ++h)
    {
        const double next = cr * c - ci * s;
        ci = cr * s + ci * c;
        cr = next;
        const float zr = fZ[static_cast<size_t>(h)], zi = fZ[static_cast<size_t>(kMaxH + h)];
        fTurn[static_cast<size_t>(h)] = static_cast<float>(zr * cr - zi * ci);
        fTurn[static_cast<size_t>(kMaxH + h)] = static_cast<float>(zr * ci + zi * cr);
    }
    std::fill(fPred.begin(), fPred.end(), 0.0f);
    for (int k = 0; k < n; ++k)
        addScaled(fPred.data(), fShapes.shape[k], fMix[k], kLen);
    double agree = 0.0, heard = 0.0, expected = 0.0;
    for (int h = 0; h < fH; ++h)
    {
        const float zr = fTurn[static_cast<size_t>(h)], zi = fTurn[static_cast<size_t>(kMaxH + h)];
        const float pr = fPred[static_cast<size_t>(h)], pi = fPred[static_cast<size_t>(kMaxH + h)];
        const float w = 1.0f / (power(zr, zi) + 2.0f * fOff[static_cast<size_t>(h)] + kFloorVariance);
        agree += w * (zr * pr + zi * pi);
        heard += w * power(zr, zi);
        expected += w * power(pr, pi);
    }
    fMatch = heard > 0.0 && expected > 0.0 ? static_cast<float>(std::max(agree, 0.0) / std::sqrt(heard * expected)) : 0.0f;
    for (int i = 0; i < kLen; ++i)
        fLeft[static_cast<size_t>(i)] = fTurn[static_cast<size_t>(i)] - fPred[static_cast<size_t>(i)];

    // the phase moves to where it should be over the next stretch, the frequency at once
    fNudgeLeft = 8 * kTick;
    fNudge = turn / fNudgeLeft;
    fPeriod = std::clamp(fPeriod / (1.0 + speed), fSampleRate / (fMains + kMaxDeviationHz), fSampleRate / (fMains - kMaxDeviationHz));

    // hum it can't explain: the phase is somewhere else (samples were lost), or it's another pickup's. Look for it
    // before learning anything from it.
    if (fMatch >= 0.55f)
        fUnfamiliar = 0;
    else if (fUnfamiliar > 0)
        --fUnfamiliar;
    const bool unknown = fUnfamiliar == 0 && fHumness >= 0.7f && fMatch < (fLayerCount > 1 ? 0.7f : 0.4f)
        && (fCount > 30.0 || fLayerCount > 0);
    fLost = unknown ? fLost + 1 : 0;
    if (fLost >= 6 && fSinceSearch > 20)
        startSearch(false);
}

// What the frame holds of each whine: its line's shape in the spectrum, with the harmonics' taken away
void HumField::measureTones()
{
    const int tones = fShapes.tones;
    for (int k = 0; k < tones; ++k)
    {
        Tone& t = fTone[k];
        const double bins = t.omega / (2.0 * M_PI) * kCycles * fFramePeriod;
        const double at = toneTheta(t, fFrameEnd) - 2.0 * M_PI * bins;
        const int b0 = static_cast<int>(std::lround(bins));
        double re = 0.0, im = 0.0, size = 0.0;
        for (int b = b0 - 2; b <= b0 + 2; ++b)
        {
            if (b <= 0 || b >= kFrame / 2)
                continue;
            double er = fRe[static_cast<size_t>(b)], ei = fIm[static_cast<size_t>(b)];
            // the harmonic beside it (its line's shape is 1 in its own bin, -1/2 in the ones beside that): as measured,
            // or for one too near to tell apart in a frame, as the mix expects it
            const int h = (b + kCycles / 2) / kCycles, off = b - h * kCycles;
            const bool near = h >= 1 && std::abs(bins - h * kCycles) < 0.45;
            if (off == 0 && !near)
                continue;
            if (off >= -1 && off <= 1 && h >= 1 && h <= fH)
            {
                const float* const line = near ? fPred.data() : fZ.data();
                const double g = off == 0 ? 1.0 : -0.5;
                er -= g * line[h - 1];
                ei -= g * line[kMaxH + h - 1];
                if (near && off == 0) // (measure() took what's expected of the whine out of this bin)
                {
                    er += t.takenRe;
                    ei += t.takenIm;
                }
            }
            const double d = bins - b, w = hannAt(d), angle = at + M_PI * d;
            const double wr = w * std::cos(angle), wi = w * std::sin(angle);
            re += er * wr + ei * wi;
            im += ei * wr - er * wi;
            size += w * w;
        }
        const int h = std::clamp(static_cast<int>(std::lround(bins / kCycles)), 1, fH);
        const float noise = fOff[static_cast<size_t>(h - 1)];
        if (size < 0.1)
        {
            t.weight = 0.0f;
            t.obsRe = t.obsIm = 0.0f;
            continue;
        }
        t.obsRe = static_cast<float>(re / size);
        t.obsIm = static_cast<float>(im / size);
        t.weight = t.learnt >= kToneWarmup && t.locking == 0
            ? 1.0f / (kNoiseScale * noise / static_cast<float>(size) + kFloorVariance) : 0.0f;
        fZ[static_cast<size_t>(kToneAt + k)] = t.obsRe;
        fZ[static_cast<size_t>(kToneAt + kMaxT + k)] = t.obsIm;
    }
}

// The shapes take in what the frame holds beyond them: the best kMaxShapes directions of everything heard so far, the
// old ones weighing as much as they were heard
void HumField::learn()
{
    if (fHold || fLost > 0 || fHumness <= 0.0f || fQuiet <= 0.0f)
        return;
    const int n = fShapes.count;
    const float weight = std::min(fQuiet, fHumness);

    // the frame, but for harmonics something else is on (a finger's thump, a note's last partial): those as expected
    float* const y = fRotated.data();
    std::copy(fPred.begin(), fPred.end(), y);
    for (int h = 0; h < fH; ++h)
    {
        const size_t r = static_cast<size_t>(h), i = static_cast<size_t>(kMaxH + h);
        const float e = power(fLeft[r], fLeft[i]);
        float g = 1.0f;
        if (n > 0 && fCount >= 30.0)
        {
            float usual = 2.0f * fOff[r];
            for (int k = 0; k < n; ++k)
                usual += fShapes.spread[k] * power(fShapes.shape[k][h], fShapes.shape[k][kMaxH + h]);
            g = std::min(1.0f, 9.0f * usual / (e + kFloorVariance));
        }
        y[h] += g * fLeft[r];
        y[kMaxH + h] += g * fLeft[i];
    }

    // y as so much of each shape and a direction of its own
    constexpr int kN = 2 * kMaxH;
    double p[kMaxShapes + 1] = {};
    for (int k = 0; k < n; ++k)
        p[k] = dot(y, fShapes.shape[k], kN);
    for (int k = 0; k < n; ++k)
        addScaled(y, fShapes.shape[k], static_cast<float>(-p[k]), kN);
    for (int k = 0; k < n; ++k) // (once more, against rounding)
    {
        const float r = dot(y, fShapes.shape[k], kN);
        p[k] += r;
        addScaled(y, fShapes.shape[k], -r, kN);
    }
    const double own = std::sqrt(std::max(double(dot(y, y, kN)), 0.0));
    const int m = own > 1e-12 ? n + 1 : n;
    if (m == 0)
        return;
    if (m > n)
    {
        const float g = static_cast<float>(1.0 / own);
        for (int i = 0; i < kN; ++i)
            y[i] *= g;
        std::fill(y + kN, y + kLen, 0.0f);
        p[n] = own;
    }

    const double most = fMemory * fMains / 2.0; // (every other frame)
    fCount = std::min(fCount + weight, most);
    const double share = weight / std::max(fCount, double(weight));
    double g[kMaxShapes + 1][kMaxShapes + 1] = {}, v[kMaxShapes + 1][kMaxShapes + 1];
    for (int i = 0; i < m; ++i)
        for (int j = 0; j < m; ++j)
            g[i][j] = share * p[i] * p[j] + (i == j && i < n ? (1.0 - share) * fShapes.spread[i] : 0.0);
    eigen(g, v, m);
    int order[kMaxShapes + 1];
    for (int i = 0; i < m; ++i)
        order[i] = i;
    std::sort(order, order + m, [&](int a, int b) { return g[a][a] > g[b][b]; });
    const int keep = std::min(m, kMaxShapes);

    // the shapes, and everything measured along them, turned to the new directions (a stretch at a time, in place)
    for (int from = 0; from < kLen; from += 8)
    {
        float in[kMaxShapes + 1][8], out[kMaxShapes][8] = {};
        for (int k = 0; k < n; ++k)
            std::copy(fShapes.shape[k] + from, fShapes.shape[k] + from + 8, in[k]);
        if (m > n)
            std::copy(y + from, y + from + 8, in[n]);
        for (int o = 0; o < keep; ++o)
            for (int k = 0; k < m; ++k)
            {
                const float w = static_cast<float>(v[k][order[o]]);
                for (int l = 0; l < 8; ++l)
                    out[o][l] += w * in[k][l];
            }
        for (int o = 0; o < keep; ++o)
            std::copy(out[o], out[o] + 8, fShapes.shape[o] + from);
    }
    auto turnVector = [&](double* a, double extra) {
        double in[kMaxShapes + 1] = {}, out[kMaxShapes] = {};
        std::copy(a, a + n, in);
        if (m > n)
            in[n] = extra;
        for (int o = 0; o < keep; ++o)
            for (int k = 0; k < m; ++k)
                out[o] += v[k][order[o]] * in[k];
        std::copy(out, out + keep, a);
    };
    auto turnMatrix = [&](auto& a, double extra) {
        double in[kMaxShapes + 1][kMaxShapes + 1] = {}, half[kMaxShapes + 1][kMaxShapes] = {};
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j)
                in[i][j] = a[i][j];
        if (m > n)
            in[n][n] = extra;
        for (int i = 0; i < m; ++i)
            for (int o = 0; o < keep; ++o)
                for (int k = 0; k < m; ++k)
                    half[i][o] += in[i][k] * v[k][order[o]];
        for (int o = 0; o < keep; ++o)
            for (int q = 0; q < keep; ++q)
            {
                double sum = 0.0;
                for (int k = 0; k < m; ++k)
                    sum += v[k][order[o]] * half[k][q];
                a[o][q] = sum;
            }
    };
    double mix[kMaxShapes] = {};
    std::copy(fMix, fMix + n, mix);
    turnVector(mix, m > n ? p[n] * weight : 0.0);
    for (int k = 0; k < keep; ++k)
        fMix[k] = static_cast<float>(mix[k]);
    turnMatrix(fCov, own * own);
    for (int j = kMaxShapes; j < kStates; ++j)
    {
        double column[kMaxShapes] = {};
        for (int k = 0; k < n; ++k)
            column[k] = fCov[k][j];
        turnVector(column, 0.0);
        for (int k = 0; k < keep; ++k)
            fCov[k][j] = fCov[j][k] = column[k];
    }
    for (int k = 0; k < fShapes.tones; ++k)
    {
        turnMatrix(fTone[k].cov, 0.0);
        turnVector(fTone[k].crossRe, 0.0);
        turnVector(fTone[k].crossIm, 0.0);
    }
    for (int k = 0; k < keep; ++k)
        fShapes.spread[k] = static_cast<float>(std::max(g[order[k]][order[k]], 0.0));
    fShapes.count = keep;
    fShapes.hz = frequency();
}

// The whines: how each goes with the mix (least squares, kept up to date), its phase and frequency
void HumField::learnTones()
{
    const int n = fShapes.count;
    const float quiet = fMode == Mode::Track ? fQuiet : 0.0f;
    // new ones
    if (fFinder.found() > 0)
    {
        for (int f = 0; f < fFinder.found(); ++f)
            addTone(fFinder.foundHz(f), fFinder.foundLevel(f));
        fFinder.clearFound();
    }
    fFinder.setMains(frequency());
    for (int k = 0; k < fShapes.tones; ++k)
    {
        Tone& t = fTone[k];
        // (theta from now on: from this frame's end)
        t.theta = std::remainder(toneTheta(t, fFrameEnd), 2.0 * M_PI);
        t.at = fFrameEnd;
        double pr = 0.0, pi = 0.0;
        for (int s = 0; s < n; ++s)
        {
            pr += double(fMix[s]) * fShapes.shape[s][kToneAt + k];
            pi += double(fMix[s]) * fShapes.shape[s][kToneAt + kMaxT + k];
        }
        const double expected = pr * pr + pi * pi;
        const double noise = 2.0 * fOff[static_cast<size_t>(std::clamp(static_cast<int>(std::lround(t.omega / (2.0 * M_PI) * fFramePeriod)), 1, fH) - 1)];
        const double left = std::pow(t.obsRe - pr, 2) + std::pow(t.obsIm - pi, 2);
        const double sure = expected / (expected + noise + 0.5 * left + 1e-18);

        if (t.locking > 0)
        {
            // its phase is anywhere: what it goes on from is known, so a few quiet frames say how far it has turned
            // (once the guitar points where it's heard)
            if (quiet > 0.5f && expected > noise)
            {
                t.lockRe += t.obsRe * pr + t.obsIm * pi;
                t.lockIm += t.obsIm * pr - t.obsRe * pi;
                if (--t.locking == 0)
                    t.theta += std::atan2(t.lockIm, t.lockRe);
                t.coasting = 0;
            }
            continue;
        }
        if (t.learnt >= kToneWarmup)
        {
            // follow it, under notes too where it's clear of them
            const double off = (t.obsIm * pr - t.obsRe * pi) / (expected + 1e-30);
            const double turn = std::clamp(off, -0.5, 0.5) * sure;
            t.theta += 0.05 * turn;
            t.omega += 0.0008 * turn / fFramePeriod;
            t.coasting = sure > 0.3 ? 0 : t.coasting + 1;
            if (t.coasting > kToneCoast)
            {
                t.locking = kToneLockFrames;
                t.lockRe = t.lockIm = 0.0;
                continue;
            }
        }
        if (fHold || quiet < 0.5f || n == 0 || (t.weight == 0.0f && t.obsRe == 0.0f && t.obsIm == 0.0f))
            continue;
        const double keep = 1.0 - 1.0 / std::min(t.count + 2.0, 600.0);
        t.count = std::min(t.count + 1.0, 600.0);
        for (int i = 0; i < n; ++i)
        {
            for (int j = 0; j < n; ++j)
                t.cov[i][j] = keep * t.cov[i][j] + (1.0 - keep) * fMix[i] * fMix[j];
            t.crossRe[i] = keep * t.crossRe[i] + (1.0 - keep) * fMix[i] * t.obsRe;
            t.crossIm[i] = keep * t.crossIm[i] + (1.0 - keep) * fMix[i] * t.obsIm;
        }
        double a[kMaxShapes][kMaxShapes], inverse[kMaxShapes][kMaxShapes] = {};
        const double ridge = 0.02 + 1.0 / (t.count + 1.0);
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j)
                a[i][j] = t.cov[i][j] + (i == j ? ridge * fShapes.spread[i] + 1e-6 * fShapes.spread[0] + 1e-24 : 0.0);
        if (invert(a, inverse, n))
            for (int i = 0; i < n; ++i)
            {
                double re = 0.0, im = 0.0;
                for (int j = 0; j < n; ++j)
                {
                    re += inverse[i][j] * t.crossRe[j];
                    im += inverse[i][j] * t.crossIm[j];
                }
                fShapes.shape[i][kToneAt + k] = static_cast<float>(re);
                fShapes.shape[i][kToneAt + kMaxT + k] = static_cast<float>(im);
            }
        ++t.learnt;
        const float slow = 0.01f * static_cast<float>(t.learnt < 100 ? 1.0 : expected / (expected + noise)); // (while it's heard)
        t.powerSum += slow * (power(t.obsRe, t.obsIm) - t.powerSum);
        t.leftSum += slow * (static_cast<float>(left) - t.leftSum);
        fShapes.toneHz[k] = t.omega / (2.0 * M_PI) * fSampleRate;
    }
    // one that hardly goes with the mix, has gone, or is one of the mains' harmonics after all, is let go
    if (!fHold)
        for (int k = 0; k < fShapes.tones;)
        {
            const double h = toneFrequency(k) / frequency();
            const bool harmonic = std::abs(h - std::round(h)) * frequency() < 0.03;
            if (fTone[k].learnt > 240 && (harmonic || fTone[k].leftSum > 0.85f * fTone[k].powerSum))
                dropTone(k);
            else
                ++k;
        }
}

void HumField::addTone(double hz, float level)
{
    if (!(hz >= 100.0 && hz < std::min(kTopHz + 2000.0, 0.45 * fSampleRate)) || !(level > 0.0f))
        return;
    for (int k = 0; k < fShapes.tones; ++k)
        if (std::abs(toneFrequency(k) - hz) < 1.5)
            return;
    int k = fShapes.tones;
    if (k >= kMaxTones)
    {
        // in place of the weakest, if that's weaker
        k = 0;
        for (int j = 1; j < kMaxTones; ++j)
            if (fShapes.toneLevel(j) < fShapes.toneLevel(k))
                k = j;
        if (fShapes.toneLevel(k) >= level)
            return;
    }
    else
        ++fShapes.tones;
    fTone[k] = Tone {};
    fTone[k].omega = 2.0 * M_PI * hz / fSampleRate;
    fTone[k].at = fFrameEnd;
    fShapes.toneHz[k] = hz;
    for (int s = 0; s < kMaxShapes; ++s)
        fShapes.shape[s][kToneAt + k] = fShapes.shape[s][kToneAt + kMaxT + k] = 0.0f;
    fAmpC[k] = fAmpS[k] = 0.0f;
}

void HumField::dropTone(int k)
{
    const int last = --fShapes.tones;
    fTone[k] = fTone[last];
    fShapes.toneHz[k] = fShapes.toneHz[last];
    for (int s = 0; s < kMaxShapes; ++s)
        for (const int part : { kToneAt, kToneAt + kMaxT })
        {
            fShapes.shape[s][part + k] = fShapes.shape[s][part + last];
            fShapes.shape[s][part + last] = 0.0f;
        }
    for (float* v : { fOscC, fOscS, fTurnC, fTurnS, fAmpC, fAmpS, fRampC, fRampS })
    {
        v[k] = v[last];
        v[last] = 0.0f;
    }
}

// The waveform the mix makes, to fade to over the rest of the cycle; and the whines' amplitudes
void HumField::render()
{
    fTableNow = 1 - fTableNow;
    std::fill(fPred.begin(), fPred.end(), 0.0f);
    for (int k = 0; k < fShapes.count; ++k)
        addScaled(fPred.data(), fShapes.shape[k], fMix[k], kLen);
    std::fill(fTableRe.begin(), fTableRe.end(), 0.0f);
    std::fill(fTableIm.begin(), fTableIm.end(), 0.0f);
    float sum = 0.0f;
    for (int h = 0; h < fH; ++h)
    {
        fTableRe[static_cast<size_t>(h + 1)] = kTable * fPred[static_cast<size_t>(h)];
        fTableIm[static_cast<size_t>(h + 1)] = kTable * fPred[static_cast<size_t>(kMaxH + h)];
        sum += power(fPred[static_cast<size_t>(h)], fPred[static_cast<size_t>(kMaxH + h)]);
    }
    fLevel = std::sqrt(2.0f * sum);
    float* const table = fTables[fTableNow].data();
    fTableFft->ifft(table + 1, fTableRe.data(), fTableIm.data());
    table[0] = table[kTable];
    table[kTable + 1] = table[1];
    table[kTable + 2] = table[2];
    const float length = static_cast<float>(0.6 * fPeriod);
    fFade = 0.0f;
    fFadeStep = 1.0f / length;

    fRampLeft = static_cast<int>(length);
    for (int k = 0; k < fShapes.tones; ++k)
    {
        const Tone& t = fTone[k];
        const double theta = toneTheta(t, static_cast<double>(fNow));
        fOscC[k] = static_cast<float>(std::cos(theta));
        fOscS[k] = static_cast<float>(std::sin(theta));
        fTurnC[k] = static_cast<float>(std::cos(t.omega));
        fTurnS[k] = static_cast<float>(std::sin(t.omega));
        const bool ready = t.learnt >= kToneWarmup && t.locking == 0;
        const float re = ready ? 2.0f * fPred[static_cast<size_t>(kToneAt + k)] : 0.0f;
        const float im = ready ? 2.0f * fPred[static_cast<size_t>(kToneAt + kMaxT + k)] : 0.0f;
        fRampC[k] = (re - fAmpC[k]) / static_cast<float>(fRampLeft);
        fRampS[k] = (im - fAmpS[k]) / static_cast<float>(fRampLeft);
    }
}

// The phase could be anywhere, or it's another pickup's hum: the next frame is tried at every phase, against every
// layer. stop: nothing is taken away meanwhile (it's surely out of step)
void HumField::startSearch(bool stop)
{
    fMode = Mode::Search;
    fSearchStop = stop;
    fLost = 0;
    if (stop)
        mute();
}

// One shape of one layer: how far the frame agrees with it at each phase, all at once through an inverse FFT. Every
// harmonic that stands out counts the same (the low ones, by far the loudest, hardly say anything about the phase), and
// a shape as much as it was heard.
void HumField::searchStep()
{
    const Shapes& s = fLayerCount > 1 ? *fLayers[fSearchLayer] : fShapes;
    const int layers = fLayerCount > 1 ? fLayerCount : 1;
    std::fill(fTableRe.begin(), fTableRe.end(), 0.0f);
    std::fill(fTableIm.begin(), fTableIm.end(), 0.0f);
    for (int h = 0; h < fH; ++h)
    {
        const float zr = fZ[static_cast<size_t>(h)], zi = fZ[static_cast<size_t>(kMaxH + h)];
        const float off = fOff[static_cast<size_t>(h)] + kFloorVariance;
        float usual = off;
        for (int k = 0; k < s.count; ++k)
            usual += s.spread[k] * power(s.shape[k][h], s.shape[k][kMaxH + h]);
        const float w = 0.5f * kTable * std::sqrt(s.spread[fSearchShape] / (usual * (power(zr, zi) + 2.0f * off)));
        const float br = s.shape[fSearchShape][h], bi = s.shape[fSearchShape][kMaxH + h];
        // z's agreement with the shape turned by p is the sum of Re(z conj(b) e^(-j 2 pi h p)): the inverse FFT of conj
        fTableRe[static_cast<size_t>(h + 1)] = w * (zr * br + zi * bi);
        fTableIm[static_cast<size_t>(h + 1)] = -w * (zi * br - zr * bi);
    }
    // (fTime is free until the next frame)
    fTableFft->ifft(fTime.data(), fTableRe.data(), fTableIm.data());
    for (int p = 0; p < kTable; ++p)
        fScore[static_cast<size_t>(p)] += fTime[static_cast<size_t>(p)] * fTime[static_cast<size_t>(p)];
    if (++fSearchShape < s.count)
        return;
    if (fSearchLayer == (fLayerCount > 1 ? fLayer : 0))
        for (int p = -2; p <= 2; ++p)
            fNowScore = std::max(fNowScore, fScore[static_cast<size_t>((p + kTable) % kTable)]);
    for (int p = 0; p < kTable; ++p)
        if (fScore[static_cast<size_t>(p)] > fBestScore)
        {
            fBestScore = fScore[static_cast<size_t>(p)];
            fBestPhase = p;
            fBestLayer = fSearchLayer;
        }
    fSearchShape = 0;
    std::fill(fScore.begin(), fScore.end(), 0.0f);
    if (++fSearchLayer >= layers)
        finishSearch();
}

void HumField::finishSearch()
{
    fStage = -1;
    fSinceSearch = 0;
    float chance = 0.0f; // what a score is by chance, on average
    for (int h = 0; h < fH; ++h)
    {
        const float p = power(fZ[static_cast<size_t>(h)], fZ[static_cast<size_t>(kMaxH + h)]);
        chance += 0.5f * p / (p + 2.0f * (fOff[static_cast<size_t>(h)] + kFloorVariance));
    }
    const bool found = fBestScore > kSearchSure * chance;
    const bool better = fBestScore > 1.5f * fNowScore;
    if (!found && fSearchStop && fHold)
        return; // not this hum: look again at the next frame
    fMode = Mode::Track;
    if (!found || (!fSearchStop && !better))
    {
        if (fSearchStop)
            resetFilter(3e-4);
        fUnfamiliar = 120;
        return; // go on from here: another pickup's hum, to be learnt beside this one
    }
    if (fLayerCount > 1 && fBestLayer != fLayer)
        useLayer(fBestLayer);
    fPhase += static_cast<double>(fBestPhase) / kTable;
    fPhase -= std::floor(fPhase);
    fNudgeLeft = 0;
    resetFilter(3e-4);
    mute();
    for (int k = 0; k < fShapes.tones; ++k)
    {
        fTone[k].locking = kToneLockFrames;
        fTone[k].lockRe = fTone[k].lockIm = 0.0;
    }
}

void HumField::powerIn(double fromHz, double toHz, float& hum, float& whines) const
{
    hum = whines = 0.0f;
    const double hz = frequency();
    const int last = std::min(fH, static_cast<int>(toHz / hz));
    for (int h = std::max(1, static_cast<int>(std::ceil(fromHz / hz))); h <= last; ++h)
        hum += 2.0f * power(fPred[static_cast<size_t>(h - 1)], fPred[static_cast<size_t>(kMaxH + h - 1)]);
    for (int k = 0; k < fShapes.tones; ++k)
        if (const double f = toneFrequency(k); f >= fromHz && f <= toHz)
            whines += 2.0f * power(fPred[static_cast<size_t>(kToneAt + k)], fPred[static_cast<size_t>(kToneAt + kMaxT + k)]);
}

void HumField::save(Shapes& shapes) const
{
    shapes = fShapes;
    shapes.hz = frequency();
}

void HumField::load(const Shapes* const* layers, int count)
{
    reset();
    fLayerCount = std::clamp(count, 0, 8);
    std::copy(layers, layers + fLayerCount, fLayers);
    if (fLayerCount == 0)
        return;
    useLayer(0);
    const double hz = std::abs(fShapes.hz - fMains) <= kMaxDeviationHz ? fShapes.hz : fMains;
    fPeriod = fSampleRate / hz;
    resync();
}

void HumField::useLayer(int layer)
{
    fLayer = layer;
    fShapes = *fLayers[layer];
    fShapes.count = std::clamp(fShapes.count, 0, kMaxShapes);
    fShapes.tones = std::clamp(fShapes.tones, 0, kMaxTones);
    fCount = 0.5 * fMemory * fMains / 2.0;
    for (int k = 0; k < fShapes.tones; ++k)
    {
        Tone& t = fTone[k];
        t = Tone {};
        t.omega = 2.0 * M_PI * fShapes.toneHz[k] / fSampleRate;
        t.at = static_cast<double>(fNow);
        t.learnt = kToneWarmup;
        t.count = 300.0;
        t.locking = kToneLockFrames;
        // the sums that give the fit it was saved with
        for (int i = 0; i < fShapes.count; ++i)
        {
            t.cov[i][i] = fShapes.spread[i];
            t.crossRe[i] = double(fShapes.spread[i]) * fShapes.shape[i][kToneAt + k];
            t.crossIm[i] = double(fShapes.spread[i]) * fShapes.shape[i][kToneAt + kMaxT + k];
        }
        const float level = 0.5f * fShapes.toneLevel(k);
        t.powerSum = level * level;
    }
    for (int k = 0; k < kMaxT; ++k)
        fAmpC[k] = fAmpS[k] = fRampC[k] = fRampS[k] = 0.0f;
}

} // namespace lunarrig
