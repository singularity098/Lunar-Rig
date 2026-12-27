// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/blocks/LaserWhammyBlock.hpp"

#include "engine/TempoSync.hpp"
#include "engine/blocks/NoteStarts.hpp"
#include "engine/blocks/NoteThreshold.hpp"
#include "engine/blocks/PitchVoices.hpp"
#include "engine/blocks/TrackedInput.hpp"
#include "engine/dsp/ChordShifter.hpp"
#include "engine/dsp/Lfo.hpp"
#include "engine/dsp/Smoother.hpp"
#include "engine/dsp/Svf.hpp"

#include <algorithm>
#include <cmath>
#include <memory>

namespace lunarrig {

namespace {

// Never reorder, remove or add a mode once released (a Choice), without a migration like laserMigrate()'s
constexpr LaserMode kModes[] = {
    //  name           move               pitch heel, toe  ring heel, toe (Hz), amount  detune dry    wait  time    rate  shape random
    { "Laser",        LaserMove::Shot,     0.0f,  24.0f,  1200.0f, 6000.0f, 0.0f, 0.5f,  12.0f, false, 0.0f, 250.0f,  1.0f, 0, 0.0f },
    { "Pew Pew",      LaserMove::Shots,    0.0f,  24.0f,  2000.0f, 8000.0f, 0.0f, 0.35f,  0.0f, false, 0.0f, 160.0f,  4.5f, 0, 20.0f },
    { "Zap",          LaserMove::Shot,     0.0f,  36.0f,  1000.0f, 6000.0f, 0.0f, 0.6f,  20.0f, false, 0.0f,  80.0f,  1.0f, 0, 0.0f },
    { "Ray Gun",      LaserMove::Cycle,    0.0f,   0.0f,    80.0f, 2400.0f, 1.0f, 1.0f,   0.0f, false, 0.0f,  10.0f,  6.0f, 3, 0.0f },
    { "Scream",       LaserMove::Sweep,    0.0f,  24.0f,     0.0f,    0.0f, 0.0f, 0.0f,   0.0f, false, 0.3f, 700.0f,  1.0f, 0, 0.0f },
    { "Dive Bomb",    LaserMove::Sweep,    0.0f, -36.0f,     0.0f,    0.0f, 0.0f, 0.0f,   0.0f, false, 0.0f, 1800.0f, 1.0f, 0, 0.0f },
    { "Liftoff",      LaserMove::Rise,     0.0f, -36.0f,     0.0f,    0.0f, 0.0f, 0.0f,   0.0f, false, 0.0f, 1200.0f, 1.0f, 0, 0.0f },
    { "Dips",         LaserMove::Dips,     0.0f,  -1.0f,     0.0f,    0.0f, 0.0f, 0.0f,   0.0f, false, 1.0f, 350.0f,  0.8f, 0, 30.0f },
    { "Flutter",      LaserMove::Flutter, -0.8f,  0.8f,     0.0f,    0.0f, 0.0f, 0.0f,   0.0f, false, 0.12f, 700.0f, 22.0f, 0, 20.0f },
    { "Scoop",        LaserMove::Rise,     0.0f,  -2.0f,     0.0f,    0.0f, 0.0f, 0.0f,   0.0f, false, 0.0f, 140.0f,  1.0f, 0, 0.0f },
    { "Vibrato",      LaserMove::Wobble,  -0.35f,  0.35f,    0.0f,    0.0f, 0.0f, 0.0f,   0.0f, false, 0.4f, 500.0f,  5.5f, 0, 10.0f },
    { "Siren",        LaserMove::Cycle,    0.0f,   7.0f,     0.0f,    0.0f, 0.0f, 0.0f,   0.0f, false, 0.0f,  10.0f,  0.7f, 0, 0.0f },
    { "Sci-Fi",       LaserMove::Cycle,  -12.0f,  24.0f,   300.0f, 2400.0f, 0.5f, 0.5f,   0.0f, false, 0.0f,  10.0f,  0.4f, 0, 0.0f },
    { "Warp",         LaserMove::Sweep,   12.0f, -12.0f,   500.0f,   50.0f, 0.4f, 0.4f,  25.0f, false, 0.0f, 900.0f,  1.0f, 0, 0.0f },
    { "Tractor Beam", LaserMove::Sweep,  -12.0f,   0.0f,    30.0f,   90.0f, 0.6f, 0.0f,   0.0f, false, 0.0f, 1500.0f, 1.0f, 0, 0.0f },
    { "Droid",        LaserMove::Steps,    0.0f,  24.0f,   400.0f, 3000.0f, 0.0f, 0.35f,  0.0f, false, 0.0f,  30.0f,  8.0f, 0, 25.0f },
    { "Robot",        LaserMove::Hold,   -12.0f, -12.0f,   100.0f,  200.0f, 0.7f, 0.7f,   0.0f, false, 0.0f, 250.0f,  1.0f, 0, 0.0f },
    { "Ring Low",     LaserMove::Cycle,    0.0f,   0.0f,    20.0f,  300.0f, 1.0f, 1.0f,   0.0f, false, 0.0f,  10.0f,  0.4f, 0, 0.0f },
    { "Ring High",    LaserMove::Shot,     0.0f,   0.0f,   400.0f, 4000.0f, 1.0f, 1.0f,   0.0f, false, 0.0f, 600.0f,  1.0f, 0, 0.0f },
    { "Octave Up",    LaserMove::Hold,     0.0f,  12.0f,     0.0f,    0.0f, 0.0f, 0.0f,   0.0f, true,  0.0f, 250.0f,  1.0f, 0, 0.0f },
    { "Octave Down",  LaserMove::Hold,     0.0f, -12.0f,     0.0f,    0.0f, 0.0f, 0.0f,   0.0f, true,  0.0f, 250.0f,  1.0f, 0, 0.0f },
    { "Fifth Up",     LaserMove::Hold,     0.0f,   7.0f,     0.0f,    0.0f, 0.0f, 0.0f,   0.0f, true,  0.0f, 250.0f,  1.0f, 0, 0.0f },
    { "Doubler",      LaserMove::Hold,     0.0f,  -0.08f,    0.0f,    0.0f, 0.0f, 0.0f,  16.0f, true,  0.0f, 250.0f,  1.0f, 0, 0.0f },
    // (owner, 2026-12-27: from the open G string up)
    { "Slam",         LaserMove::Slam,     0.0f,  12.0f,     0.0f,    0.0f, 0.0f, 0.0f,   0.0f, false, 0.0f,  40.0f,  1.0f, 0, 0.0f, 55 },
};
constexpr int kModeCount = sizeof(kModes) / sizeof(kModes[0]);
constexpr const char* kModeNames[] = { "Laser",   "Pew Pew",  "Zap",          "Ray Gun", "Scream",   "Dive Bomb",
                                       "Liftoff", "Dips",     "Flutter",      "Scoop",   "Vibrato",  "Siren",
                                       "Sci-Fi",  "Warp",     "Tractor Beam", "Droid",   "Robot",    "Ring Low",
                                       "Ring High", "Octave Up", "Octave Down", "Fifth Up", "Doubler", "Slam" };
static_assert(sizeof(kModeNames) / sizeof(kModeNames[0]) == kModeCount);
// Dive Bomb is the default mode (owner, 2026-12-27; was Dips), with its own settings: the descriptor's defaults
constexpr int kDefaultMode = 5;
static_assert(kModes[kDefaultMode].move == LaserMove::Sweep && kModes[kDefaultMode].pitchToe == -36.0f);

// The modes until 2026-12-25, in their order, as they are now; and the sources
constexpr int kOldModes[] = { 0, 1, 3, 14, 12, 2, 13, 16, 17, 18, 4, 5, 19, 20, 21, 22 };
constexpr int kOldModeCount = sizeof(kOldModes) / sizeof(kOldModes[0]);
constexpr int kOldSources[] = { kLaserSourceEnvelope, kLaserSourceLfo, kLaserSourcePedal };
// The modes from then until 2026-12-27: all but Slam, in the same places
constexpr int kModeCountBeforeSlam = 23;
int fromModesBeforeSlam(float normalized)
{
    return std::clamp(static_cast<int>(std::lround(normalized * (kModeCountBeforeSlam - 1))), 0, kModeCountBeforeSlam - 1);
}
int fromOldMode(float normalized)
{
    return kOldModes[std::clamp(static_cast<int>(std::lround(normalized * (kOldModeCount - 1))), 0, kOldModeCount - 1)];
}
// Rate went up to 10 Hz (a flutter is faster): its old values as new ones. Synced, they're places among the note values,
// which stayed
constexpr float kMinRate = 0.05f, kMaxRate = 40.0f, kOldMaxRate = 10.0f;
float fromOldRate(float normalized, bool synced)
{
    return synced ? normalized : normalized * std::log(kOldMaxRate / kMinRate) / std::log(kMaxRate / kMinRate);
}
int fromOldSource(float normalized) { return kOldSources[std::clamp(static_cast<int>(std::lround(normalized * 2.0f)), 0, 2)]; }

constexpr float kSensitivityDb = 15.0f; // the Envelope's (owner, 2026-12-11)
constexpr float kMaxSensitivityDb = 40.0f;
constexpr int kLaserLastNote = 88; // E6
constexpr int kThresholdSteps = kLaserLastNote - kLaserFirstNote + 1;
int thresholdStep(int note) { return note <= 0 ? 0 : std::clamp(note - kLaserFirstNote + 1, 0, kThresholdSteps); }
constexpr const char* kSourceNames[] = { "Pick", "Envelope", "LFO", "Pedal" };
constexpr const char* kDirectionNames[] = { "Normal", "Reverse" };
constexpr const char* kShapeNames[] = { "Sine", "Triangle", "Ramp Up", "Ramp Down", "Square" };
constexpr LfoShape kShapes[] = { LfoShape::Sine, LfoShape::Triangle, LfoShape::SawUp, LfoShape::SawDown, LfoShape::Square };
// The envelope opens the pedal over this many dB, up to Sensitivity below full scale
constexpr float kEnvelopeRangeDb = 30.0f;
constexpr double kMaxShift = 36.0; // semitones either way (CapoShifter::kMaxRatio)

// How far each kind of move goes back and forth for itself: turned over (Reverse) its pitch goes the other way; the
// others are played backwards
bool turnsAbout(LaserMove move)
{
    return move == LaserMove::Dips || move == LaserMove::Cycle || move == LaserMove::Wobble || move == LaserMove::Steps
           || move == LaserMove::Flutter || move == LaserMove::Hold || move == LaserMove::Slam;
}
bool repeats(LaserMove move)
{
    return move == LaserMove::Shots || move == LaserMove::Dips || move == LaserMove::Cycle || move == LaserMove::Wobble
           || move == LaserMove::Steps;
}

// The pedal, moved by the notes (Source: Pick). In steps of a chunk (0.7 ms)
class NoteMove {
public:
    struct Knobs {
        double wait = 0.0, time = 0.25, rate = 1.0; // s, s, Hz
        double shake = 1.0;                         // Hz: Rate, never synced (a bar shakes as fast as its springs do)
        LfoShape shape = LfoShape::Sine;
        float random = 0.0f;
    };

    void reset()
    {
        fPlaying = false;
        fAmount = 0.0f;
    }

    void start(LaserMove move, const Knobs& knobs)
    {
        fPlaying = true;
        fSince = -knobs.wait;
        fEvent = -1.0;
        // a cycle begins at the heel, or in the middle, on the note; a falling ramp at the toe
        fPhase = move == LaserMove::Wobble || move == LaserMove::Flutter || knobs.shape == LfoShape::SawUp || knobs.shape == LfoShape::SawDown ? 0.0 : -0.25;
        draw(knobs);
    }
    // the note is over: back to where it starts, so a pick that isn't heard as one never comes out three octaves down
    void stop() { fPlaying = false; }
    bool playing() const { return fPlaying; }

    // `dt` seconds on: where the pedal is now
    float advance(LaserMove move, const Knobs& knobs, double dt)
    {
        if (move == LaserMove::Hold)
            return 1.0f;
        const float home = move == LaserMove::Wobble || move == LaserMove::Flutter ? 0.5f : 0.0f;
        if (!fPlaying)
            return home;
        fSince += dt;
        if (fSince < 0.0)
            return home;
        const double time = std::max(knobs.time, 0.001);
        switch (move)
        {
        case LaserMove::Slam:
        case LaserMove::Sweep: return ease(fSince / time);
        case LaserMove::Rise:  return 1.0f - ease(fSince / time);
        case LaserMove::Shot:
        case LaserMove::Shots: {
            event(dt, move == LaserMove::Shot ? 1e9 : fGap / knobs.rate, knobs);
            const double x = std::min(fEvent / (time * fLength), 1.0);
            return static_cast<float>((std::exp(-4.0 * x) - std::exp(-4.0)) / (1.0 - std::exp(-4.0))) * fSize;
        }
        case LaserMove::Dips: {
            // (never one before the last is over)
            event(dt, std::max(fGap / knobs.rate, 1.1 * time * fLength), knobs);
            const double x = std::min(fEvent / (time * fLength), 1.0);
            return static_cast<float>(0.5 - 0.5 * std::cos(2.0 * M_PI * x)) * fSize;
        }
        case LaserMove::Flutter: {
            // a floating bridge flicked: down first, then about the note as its springs swing it, until it's still
            const double x = std::min(fSince / (time * fLength), 1.0);
            const double left = (std::exp(-3.5 * x) - std::exp(-3.5)) / (1.0 - std::exp(-3.5));
            fPhase += dt * knobs.shake * (1.0 + 0.25 * (fGap - 1.0));
            return 0.5f - 0.5f * static_cast<float>(std::sin(2.0 * M_PI * fPhase) * left) * fSize;
        }
        case LaserMove::Cycle:
        case LaserMove::Wobble: {
            const double before = std::floor(fPhase);
            fPhase += dt * knobs.rate / fGap;
            if (std::floor(fPhase) != before)
                draw(knobs);
            const float in = static_cast<float>(std::min(fSince / time, 1.0)) * fSize;
            const float wave = 0.5f * Lfo::shape(knobs.shape, fPhase);
            return move == LaserMove::Wobble ? 0.5f + wave * in : (0.5f + wave) * in;
        }
        case LaserMove::Steps:
            if (event(dt, fGap / knobs.rate, knobs))
                fAmount = uniform();
            return fAmount;
        case LaserMove::Hold: break;
        }
        return home;
    }

private:
    // Slow at first and slow to arrive: a dive leaves the note as a hand on the bar does
    static float ease(double x)
    {
        const double c = std::clamp(x, 0.0, 1.0);
        return static_cast<float>(c * c * (3.0 - 2.0 * c));
    }
    // The next of a move that comes again, `every` seconds after the last; true when one begins
    bool event(double dt, double every, const Knobs& knobs)
    {
        if (fEvent >= 0.0)
        {
            fEvent += dt;
            if (fEvent < every)
                return false;
        }
        fEvent = 0.0;
        draw(knobs);
        return true;
    }
    // How this one differs from the rest: up to half as long or half again, down to a third as deep, and the next up to
    // 60% sooner or later
    void draw(const Knobs& knobs)
    {
        const double r = knobs.random;
        fLength = 1.0 + r * (uniform() - 0.5);
        fSize = 1.0f - static_cast<float>(r) * 0.67f * uniform();
        fGap = 1.0 + r * 1.2 * (uniform() - 0.5);
    }
    float uniform()
    {
        fRandom ^= fRandom << 13;
        fRandom ^= fRandom >> 17;
        fRandom ^= fRandom << 5;
        return static_cast<float>(fRandom >> 8) / 16777216.0f;
    }

    bool fPlaying = false;
    double fSince = 0.0; // since the wait was over
    double fEvent = -1.0;
    double fPhase = 0.0;
    double fLength = 1.0, fGap = 1.0;
    float fSize = 1.0f, fAmount = 0.0f;
    uint32_t fRandom = 0x9d2c5681u;
};

class LaserWhammyBlock : public Block {
public:
    LaserWhammyBlock()
    {
        fMix.snap(1.0f);
        fLevel.snap(1.0f);
    }

    bool configure(const nlohmann::json& config) override
    {
        fMoves = config.is_object() && config.contains(kLaserMovesKey);
        updateRate();
        fThresholds = config.is_object() && config.contains(kLaserThresholdKey);
        const double lookahead = config.is_object() ? config.value(TrackedInput::kConfigKey, 0.0) : 0.0;
        fInput.configure({ { "poly", false }, { TrackedInput::kConfigKey, lookahead } });
        fInput.setTrackRig(1.0f);
        applyChoices();
        return true;
    }

    void prepare(double sampleRate, uint32_t /*maxFrames*/) override
    {
        fSampleRate = sampleRate;
        fInput.prepare(sampleRate);
        fStarts.prepare(sampleRate);
        fThreshold.prepare(sampleRate);
        fGateStep = static_cast<float>(1.0 / (0.003 * sampleRate));
        fMix.prepare(sampleRate);
        fLevel.prepare(sampleRate);
        fLfo.prepare(sampleRate);
        fTreadle.prepare(sampleRate);
        fVoices.prepare(sampleRate);
        updateRate();
        updateEnvelope();
        reset();
    }

    uint32_t latency() const override { return fInput.latency(); }

    void setRigInput(const float* const* input, uint32_t numChannels) override { fInput.setRig(input, numChannels); }

    void setParam(int index, float value) override
    {
        switch (index)
        {
        case kLaserWhammyParamMode:
            fModeValue = value;
            applyChoices();
            break;
        case kLaserWhammyParamPosition: fRest = std::clamp(value / 100.0f, 0.0f, 1.0f); break;
        case kLaserWhammyParamSource:
            fSourceValue = value;
            applyChoices();
            break;
        case kLaserWhammyParamSensitivity: 
            fSensitivityDb = value;
            fStep = static_cast<int>(std::lround(value / kMaxSensitivityDb * kThresholdSteps));
            fThreshold.setNote(laserThresholdNote(fThresholds ? fStep : 0));
            break;
        case kLaserWhammyParamAttack:
            fAttackMs = value;
            updateEnvelope();
            break;
        case kLaserWhammyParamDecay:
            fDecayMs = value;
            updateEnvelope();
            break;
        case kLaserWhammyParamDirection: fReverse = value >= 0.5f; break;
        case kLaserWhammyParamRate:
            fRateHz = value;
            updateRate();
            break;
        case kLaserWhammyParamSync:
            fSync = value >= 0.5f;
            updateRate();
            break;
        case kLaserWhammyParamShape: fKnobs.shape = kShapes[std::clamp(static_cast<int>(value), 0, 4)]; break;
        case kLaserWhammyParamMix:   fMix.setTarget(value / 100.0f); break;
        case kLaserWhammyParamLevel: fLevel.setTarget(dbToGain(value)); break;
        case kLaserWhammyParamWait:  fKnobs.wait = value; break;
        case kLaserWhammyParamTime:  fKnobs.time = value / 1000.0; break;
        case kLaserWhammyParamDepth: fDepth = value / 100.0f; break;
        case kLaserWhammyParamRandom: fKnobs.random = value / 100.0f; break;
        }
    }

    void setTempo(double bpm) override
    {
        if (bpm != fBpm)
        {
            fBpm = bpm;
            updateRate();
        }
    }

    void setSongPosition(double beats) override
    {
        // synced: lock the LFO to the song, so each cycle starts on the beat (a note's own moves start with the note)
        if (fSync)
        {
            const ParamSpec& spec = kLaserWhammyBlockDescriptor.params[kLaserWhammyParamRate];
            fLfo.syncTo(songPhase(beats, rateNoteBeats(rateNoteIndex(spec.toNormalized(fRateHz)))));
        }
    }

    void process(float* const* io, uint32_t numChannels, uint32_t frames) override
    {
        const LaserMode& mode = kModes[fMode];
        if (fSnap)
        {
            fSnap = false;
            fPosition = fSource == kLaserSourcePedal ? fRest
                        : fSource == kLaserSourcePick ? pickPosition(fMove.advance(mode.move, fKnobs, 0.0))
                                                      : laserPedalPosition(fRest, 0.0f, fReverse);
            fMix.snap(fMix.target());
            fLevel.snap(fLevel.target());
            fTreadle.park(fRest);
            fGate = gated() ? 0.0f : 1.0f;
        }
        fTreadle.process(fRest, frames);
        // (a saved block without the new controls has nothing in them)
        const float depth = fMoves ? fDepth : 1.0f;
        // turned over, a move about the note goes the other way in pitch
        const float way = fSource == kLaserSourcePick && fReverse && turnsAbout(mode.move) ? -1.0f : 1.0f;
        const double heel = std::clamp<double>(mode.pitchHeel * depth * way, -kMaxShift, kMaxShift);
        const double toe = std::clamp<double>(mode.pitchToe * depth * way, -kMaxShift, kMaxShift);
        const bool shifts = heel != 0.0 || toe != 0.0;
        const bool detuned = mode.detune != 0.0f;
        const bool rings = mode.ringAtHeel > 0.0f || mode.ringAtToe > 0.0f;
        const float ringOctaves = rings ? std::log2(mode.ringToe / mode.ringHeel) * depth : 0.0f;
        const double nyquist = 0.45 * fSampleRate;
        const bool gate = gated();
        for (uint32_t start = 0; start < frames; start += kChunk)
        {
            const uint32_t n = std::min(kChunk, frames - start);
            float wanted = fRest;
            if (fSource == kLaserSourcePick)
                wanted = pickPosition(listen(mode, io, numChannels, start, n));
            else if (fInput.latency() > 0)
                for (uint32_t i = start; i < start + n; ++i)
                    fInput.process(io, numChannels, i); // (for its delay)
            // under the Threshold the guitar goes through as it is, whatever the mode does at the heel
            const float open = !gate || fThreshold.up() ? 1.0f : 0.0f;
            const float glide = glideFor(mode.move);
            // the pedal, the ring modulator and the levels move every sample; the shift a chunk (0.7 ms) at a time,
            // from where the pedal is at the chunk's end
            for (uint32_t k = 0; k < n; ++k)
            {
                const uint32_t i = start + k;
                const float in = numChannels > 1 ? 0.5f * (io[0][i] + io[1][i]) : io[0][i];
                const float moved = target(in);
                fPosition += ((fSource == kLaserSourceEnvelope || fSource == kLaserSourceLfo ? moved : wanted) - fPosition) * glide;
                fGate = open > fGate ? std::min(open, fGate + fGateStep) : std::max(open, fGate - fGateStep);
                fMixes[k] = fMix.next() * fGate;
                fLevels[k] = fLevel.next();
                float ringGain = 1.0f;
                if (rings)
                {
                    const double hz = std::min(mode.ringHeel * std::exp2(ringOctaves * fPosition), static_cast<float>(nyquist));
                    fRingPhase += hz / fSampleRate;
                    fRingPhase -= std::floor(fRingPhase);
                    // the carrier at sqrt 2, so the ring modulated sound is about as loud as what goes in
                    const float carrier = static_cast<float>(M_SQRT2) * Lfo::shape(LfoShape::Sine, fRingPhase);
                    const float amount = mode.ringAtHeel + (mode.ringAtToe - mode.ringAtHeel) * fPosition;
                    ringGain = 1.0f - amount + amount * carrier;
                }
                fRings[k] = ringGain;
            }

            const double semitones = heel + (toe - heel) * fPosition;
            // At rest only between notes. From a note's start its voice is on the tap, though it may wait a second for its
            // move: getting there is a splice, which isn't heard in the pick but is in a ringing note, and the moves
            // that come back to the note do so without another
            // (with a Threshold it's always on the tap: nothing of it is heard until a note is high enough)
            const bool mayRest = fSource == kLaserSourcePick ? !fMove.playing() && !gate : restsAt(semitones, n);
            if (fSource == kLaserSourcePick && !mayRest)
                fRatio.leave();
            fVoices.set(0, fRatio.next(semitones, mayRest), shifts || detuned);
            fVoices.set(1, semitonesToRatio(std::min(semitones + mode.detune / 100.0, kMaxShift)), detuned);
            fVoices.run(io, numChannels, start, n);
            for (uint32_t ch = 0; ch < numChannels; ++ch)
                for (uint32_t k = 0; k < n; ++k)
                {
                    const float x = io[ch][start + k];
                    float shifted = x;
                    if (shifts || detuned)
                    {
                        shifted = fVoices.out(0, ch, k);
                        if (detuned)
                            shifted = 0.7071f * (shifted + fVoices.out(1, ch, k));
                    }
                    float wet = shifted * fRings[k];
                    if (mode.dry)
                        wet = 0.7071f * (x + wet);
                    io[ch][start + k] = (x + (wet - x) * fMixes[k]) * fLevels[k];
                }
        }
    }

    // Moved by itself, it leaves the picks alone: they come through before the shift. Left somewhere by hand, it's as
    // late as that shift is.
    double lateness(double before) const override
    {
        const LaserMode& mode = kModes[fMode];
        if (fSource != kLaserSourcePedal || mode.dry || !leads(fMix.target(), 1.0f - fMix.target()))
            return before;
        const double depth = fMoves ? fDepth : 1.0;
        const double semitones = (mode.pitchHeel + (mode.pitchToe - mode.pitchHeel) * (fSnap ? fRest : fTreadle.position())) * depth;
        return before + CapoShifter::attackDelay(fSampleRate, movingRatio(std::clamp(semitones, -kMaxShift, kMaxShift)));
    }

    void reset() override
    {
        fVoices.reset();
        fInput.reset();
        fStarts.reset();
        fThreshold.reset();
        fMove.reset();
        fEnvelope.reset();
        fLfo.reset();
        fRingPhase = 0.0;
        fOff = fStill = 0;
        fRatio.reset();
        fGlideMs = 0.0;
        fSnap = true;
    }

    // Where the treadle is (0 heel .. 1 toe), whatever moves it: the UI rocks the pedal's treadle with it
    // (under the Threshold: at rest)
    float meter() const override { return std::clamp(fRest + (fPosition - fRest) * fGate, 0.0f, 1.0f); }

private:
    // The Threshold is on: only notes from there up move the pedal
    bool gated() const { return fThresholds && fSource == kLaserSourcePick && fStep > 0; }

    // The pedal still, at a place that doesn't shift: for a while, or it's an LFO passing by
    bool restsAt(double semitones, uint32_t n)
    {
        fStill = std::fabs(semitones) < 0.005 ? std::min(fStill + static_cast<int>(n), 1 << 30) : 0;
        return fStill > static_cast<int>(0.15 * fSampleRate);
    }

    // Mode and Source as saved: until the UI has brought an old block up to date (kLaserMovesKey) the host's values are
    // the old lists', which come here as the new ones' nearest
    void applyChoices()
    {
        const int mode = std::clamp(static_cast<int>(fModeValue), 0, kModeCount - 1);
        const int source = std::clamp(static_cast<int>(fSourceValue), 0, 3);
        const int before = fSource, moved = fMode;
        fMode = !fMoves         ? fromOldMode(fModeValue / (kModeCount - 1))
                : !fThresholds ? fromModesBeforeSlam(fModeValue / (kModeCount - 1))
                               : mode;
        fThreshold.setNote(laserThresholdNote(fThresholds ? fStep : 0));
        fSource = fMoves ? source : fromOldSource(fSourceValue / 3.0f);
        if (fSource == kLaserSourcePick && (before != fSource || moved != fMode))
        {
            // a new move waits for the next note
            fMove.stop();
            if (before != fSource)
            {
                fInput.reset();
                fStarts.reset();
            }
            fThreshold.reset();
        }
    }

    // The notes over a chunk, and where the mode's move has the pedal at its end
    float listen(const LaserMode& mode, float* const* io, uint32_t numChannels, uint32_t start, uint32_t n)
    {
        const bool gate = gated(), stays = mode.move == LaserMove::Slam || mode.move == LaserMove::Hold;
        if (gate || mode.move == LaserMove::Slam)
        {
            // By whether what's played is up at the Threshold (any note at all, for a Slam without one). A note picked while it
            // is moves the pedal at once, on the guess that it's as high as the last; one that then turns out low lets
            // it go. Coming from below, it waits until the note is known.
            for (uint32_t i = start; i < start + n; ++i)
            {
                const NoteTracker::Note& note = fInput.process(io, numChannels, i);
                const bool picked = fStarts.process(fInput.heard(), note);
                const bool before = fThreshold.up(), up = fThreshold.process(note, fStarts.level());
                if (up && (!before || (picked && !stays)))
                    fMove.start(mode.move, fKnobs);
                else if (!up)
                    fMove.stop();
            }
        }
        else if (mode.move != LaserMove::Hold)
        {
            for (uint32_t i = start; i < start + n; ++i)
            {
                const NoteTracker::Note& note = fInput.process(io, numChannels, i);
                if (fStarts.process(fInput.heard(), note))
                    fMove.start(mode.move, fKnobs);
                fOff = note.on ? 0 : std::min(fOff + 1, 1 << 30);
            }
            if (fMove.playing() && (fStarts.level() < 0.0015f || fOff > static_cast<int>(0.4 * fSampleRate))
                && fStarts.sinceStart() > static_cast<int>(0.1 * fSampleRate))
                fMove.stop();
        }
        else if (fInput.latency() > 0)
        {
            for (uint32_t i = start; i < start + n; ++i)
                fInput.process(io, numChannels, i); // (for its delay)
        }
        return fMove.advance(mode.move, fKnobs, n / fSampleRate);
    }

    // How fast the pedal gets where it's sent: a glide, so steps don't click; a shot starts at once
    float glideFor(LaserMove move)
    {
        const double ms = fSource != kLaserSourcePick  ? 5.0
                          : move == LaserMove::Steps   ? std::max(1.0, fKnobs.time * 1000.0 / 3.0)
                          : !fMove.playing()           ? (gated() || move == LaserMove::Slam ? 4.0 : 30.0)
                                                       : 1.0;
        if (ms != fGlideMs)
        {
            fGlideMs = ms;
            fGlide = 1.0f - EnvelopeFollower::coef(fSampleRate, ms);
        }
        return fGlide;
    }

    float pickPosition(float amount) const
    {
        const LaserMove move = kModes[fMode].move;
        // played backwards: only while it plays, so it waits at the heel too
        const bool back = fReverse && !turnsAbout(move) && fMove.playing();
        return laserPedalPosition(fRest, amount, back);
    }

    // The pedal position the envelope or the LFO asks for now; the envelope follows the input whatever the source, so
    // switching to it doesn't start from silence
    float target(float in)
    {
        const float env = fEnvelope.process(in);
        const double phase = fLfo.advance();
        if (fSource == kLaserSourceLfo)
            return laserPedalPosition(fRest, 0.5f + 0.5f * Lfo::shape(fKnobs.shape, phase), fReverse);
        if (fSource != kLaserSourceEnvelope)
            return fRest;
        const float envDb = env > 1e-7f ? 20.0f * std::log10(env) : -140.0f;
        const float amount = std::clamp((envDb + fSensitivityDb + kEnvelopeRangeDb) / kEnvelopeRangeDb, 0.0f, 1.0f);
        return laserPedalPosition(fRest, amount, fReverse);
    }

    void updateEnvelope() { fEnvelope.prepare(fSampleRate, fAttackMs, fDecayMs); }

    void updateRate()
    {
        const ParamSpec& spec = kLaserWhammyBlockDescriptor.params[kLaserWhammyParamRate];
        // (a block not brought up to date yet has the old range's value)
        const float hz = fMoves ? fRateHz : spec.toValue(fromOldRate(spec.toNormalized(fRateHz), false));
        fKnobs.rate = fSync ? rateNoteHz(rateNoteIndex(spec.toNormalized(fRateHz)), fBpm) : hz;
        fKnobs.shake = hz;
        fLfo.setRate(fKnobs.rate);
    }

    static constexpr uint32_t kChunk = ChordShifter<2>::kChunk;

    ParkedTreadle fTreadle; // fRest, for lateness()

    double fSampleRate = 48000.0;
    ChordShifter<2> fVoices;
    TrackedInput fInput;  // Source: Pick only
    NoteStarts fStarts;
    NoteThreshold fThreshold;
    int fStep = 0;         // the Threshold's: 0 Off
    float fGate = 1.0f, fGateStep = 1.0f; // 0 under it
    NoteMove fMove;
    NoteMove::Knobs fKnobs;
    int fOff = 0; // samples since the tracker had a note
    int fStill = 0; // ... since the pedal came to rest where nothing is shifted
    RestingRatio fRatio;
    float fMixes[kChunk] {}, fLevels[kChunk] {}, fRings[kChunk] {};
    bool fMoves = true; // the block has the controls and lists of 2026-12-25 (one configure() finds without isn't new)
    bool fThresholds = true; // ... and those of 2026-12-27
    float fModeValue = kDefaultMode, fSourceValue = 0.0f;
    int fMode = kDefaultMode;
    float fRest = 0.0f;
    int fSource = kLaserSourcePick;
    float fSensitivityDb = kSensitivityDb;
    float fAttackMs = 10.0f;
    float fDecayMs = 300.0f;
    bool fReverse = false;
    float fRateHz = 1.0f;
    bool fSync = false;
    float fDepth = 1.0f;
    double fBpm = 120.0;
    double fRingPhase = 0.0;
    EnvelopeFollower fEnvelope;
    Lfo fLfo;
    Smoother fMix, fLevel;
    float fPosition = 0.0f, fGlide = 1.0f;
    double fGlideMs = 0.0;
    bool fSnap = true;
};

} // namespace

void laserMigrate(std::array<float, kParamsPerSlot>& params)
{
    params[kLaserWhammyParamMode] = static_cast<float>(fromOldMode(params[kLaserWhammyParamMode])) / (kModeCountBeforeSlam - 1);
    params[kLaserWhammyParamSource] = static_cast<float>(fromOldSource(params[kLaserWhammyParamSource])) / 3.0f;
    params[kLaserWhammyParamRate] = fromOldRate(params[kLaserWhammyParamRate], params[kLaserWhammyParamSync] >= 0.5f);
}

void laserThresholdMigrate(std::array<float, kParamsPerSlot>& params)
{
    params[kLaserWhammyParamMode] = static_cast<float>(fromModesBeforeSlam(params[kLaserWhammyParamMode])) / (kModeCount - 1);
    if (static_cast<int>(kLaserWhammyBlockDescriptor.params[kLaserWhammyParamSource].toValue(params[kLaserWhammyParamSource])) == kLaserSourcePick)
        params[kLaserWhammyParamSensitivity] = 0.0f;
}

const ParamSpec kLaserThresholdSpec { "Threshold", "", 0.0f, static_cast<float>(kThresholdSteps), 0.0f, ParamScale::Stepped };

int laserThresholdNote(int step)
{
    return step <= 0 ? 0 : kLaserFirstNote + std::min(step, kThresholdSteps) - 1;
}

std::string laserThresholdText(int step)
{
    static constexpr const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const int note = laserThresholdNote(step);
    return note <= 0 ? "Off" : names[note % 12] + std::to_string(note / 12 - 1);
}

const ParamSpec& laserSpec(int param, int source)
{
    return param == kLaserWhammyParamSensitivity && source == kLaserSourcePick ? kLaserThresholdSpec
                                                                               : kLaserWhammyBlockDescriptor.params[static_cast<size_t>(param)];
}

float laserDefault(int param, int mode, int source)
{
    const ParamSpec& spec = kLaserWhammyBlockDescriptor.params[static_cast<size_t>(param)];
    if (source == kLaserSourcePick)
    {
        for (const auto& [p, value] : laserModeSettings(mode))
            if (p == param)
                return spec.toNormalized(value);
    }
    else if (param == kLaserWhammyParamSensitivity)
        return spec.toNormalized(kSensitivityDb);
    return spec.toNormalized(spec.def);
}

int laserModeCount()
{
    return kModeCount;
}

const LaserMode& laserMode(int index)
{
    return kModes[std::clamp(index, 0, kModeCount - 1)];
}

std::vector<std::pair<int, float>> laserModeSettings(int index)
{
    const LaserMode& mode = laserMode(index);
    return { { kLaserWhammyParamWait, mode.waitS },
             { kLaserWhammyParamTime, mode.timeMs },
             { kLaserWhammyParamRate, mode.rateHz },
             { kLaserWhammyParamSync, 0.0f }, // (synced, that Rate would be some note value)
             { kLaserWhammyParamShape, static_cast<float>(mode.shape) },
             { kLaserWhammyParamDepth, 100.0f },
             { kLaserWhammyParamRandom, mode.random },
             { kLaserWhammyParamDirection, 0.0f },
             // the Threshold, in its slot's own unit
             { kLaserWhammyParamSensitivity, kMaxSensitivityDb * static_cast<float>(thresholdStep(mode.note)) / kThresholdSteps } };
}

bool laserUses(int param, int mode, int source)
{
    const LaserMove move = laserMode(mode).move;
    const bool pick = source == kLaserSourcePick;
    switch (param)
    {
    case kLaserWhammyParamSensitivity: return source == kLaserSourceEnvelope || pick; // (Pick: Threshold)
    case kLaserWhammyParamAttack:
    case kLaserWhammyParamDecay:     return source == kLaserSourceEnvelope;
    case kLaserWhammyParamRate:      return source == kLaserSourceLfo || (pick && (repeats(move) || move == LaserMove::Flutter));
    case kLaserWhammyParamSync:      return source == kLaserSourceLfo || (pick && repeats(move));
    case kLaserWhammyParamShape:     return source == kLaserSourceLfo || (pick && (move == LaserMove::Cycle || move == LaserMove::Wobble));
    case kLaserWhammyParamDirection: return source != kLaserSourcePedal;
    case kLaserWhammyParamWait:
    case kLaserWhammyParamTime:      return pick && move != LaserMove::Hold;
    case kLaserWhammyParamRandom:    return pick && (repeats(move) || move == LaserMove::Shot || move == LaserMove::Flutter);
    default:                         return true;
    }
}

float laserPedalPosition(float rest, float amount, bool reverse)
{
    const float a = std::clamp(reverse ? 1.0f - amount : amount, 0.0f, 1.0f);
    return rest + (1.0f - rest) * a;
}

const BlockDescriptor kLaserWhammyBlockDescriptor = {
    "laserwhammy",
    "Auto Whammy",
    Category::Pitch,
    kLaserWhammyParamCount,
    {
        ParamSpec { "Mode", "", 0.0f, static_cast<float>(kModeCount - 1), static_cast<float>(kDefaultMode), ParamScale::Choice,
                    kModeNames },
        ParamSpec { "Position", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Source", "", 0.0f, 3.0f, 0.0f, ParamScale::Choice, kSourceNames },
        // (0: the Threshold Off, as Source starts at Pick; the UI gives it kSensitivityDb when Source leaves Pick)
        ParamSpec { "Sensitivity", "dB", 0.0f, kMaxSensitivityDb, 0.0f, ParamScale::Linear },
        ParamSpec { "Attack", "ms", 1.0f, 500.0f, 10.0f, ParamScale::Log },
        ParamSpec { "Decay", "ms", 20.0f, 2000.0f, 300.0f, ParamScale::Log },
        ParamSpec { "Direction", "", 0.0f, 1.0f, 0.0f, ParamScale::Choice, kDirectionNames },
        ParamSpec { "Rate", "Hz", kMinRate, kMaxRate, kModes[kDefaultMode].rateHz, ParamScale::Log },
        ParamSpec { "Sync", "", 0.0f, 1.0f, 0.0f, ParamScale::Toggle },
        ParamSpec { "Shape", "", 0.0f, 4.0f, 0.0f, ParamScale::Choice, kShapeNames },
        ParamSpec { "Mix", "%", 0.0f, 100.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Level", "dB", -12.0f, 12.0f, 0.0f, ParamScale::Linear },
        ParamSpec { "Wait", "s", 0.0f, 5.0f, kModes[kDefaultMode].waitS, ParamScale::Linear },
        ParamSpec { "Time", "ms", 5.0f, 5000.0f, kModes[kDefaultMode].timeMs, ParamScale::Log },
        ParamSpec { "Depth", "%", 0.0f, 200.0f, 100.0f, ParamScale::Linear },
        ParamSpec { "Random", "%", 0.0f, 100.0f, kModes[kDefaultMode].random, ParamScale::Linear },
    },
    [] { return std::unique_ptr<Block>(new LaserWhammyBlock()); },
    kLaserWhammyParamSync,
    kLaserWhammyParamRate,
    true, // syncedIsRate
    nullptr,
    24.0f,
    MeterStyle::Reduction,
    true, // lookahead
    false,
    false,
    "laser whammy dive bomb dips vibrato scoop ray gun slam threshold", // alsoFoundBy
};

} // namespace lunarrig
