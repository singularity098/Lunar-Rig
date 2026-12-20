// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/MidiOutput.hpp"
#include "engine/Params.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>

namespace xythos {

// Add Block dialog categories, in display order
enum class Category {
    Nam,
    Ir,
    Di,
    Distortion,
    Dynamics,
    Eq,
    Modulation,
    Reverb,
    Delay,
    Pitch,
    Synth,
    Filter,
    Wah,
};

enum class ParamScale {
    Linear,
    Log,     // min and max must be > 0
    Toggle,
    Choice,  // integer steps from min to max
    Momentary, // 0/1 like a toggle, but the UI shows a button that is 1 only while held (footswitch actions)
    Stepped, // a knob in whole steps from min to max (was the Capo block's semitones; owner, 2026-12-20)
};

// One block parameter. The host sees every slot parameter as 0..1; the spec maps that to the real value.
// The levels normalized NAM and IR blocks are brought to (Settings > Normalized levels; owner, 2026-11-25)
struct NormalizeLevels {
    float namDb = -18.0f; // a NAM model's stored loudness becomes this (the NAM plugin's -18 dB by default)
    float irDb = 0.0f;    // an IR's gain on a guitar amp's spectrum (unity by default)

    static constexpr float kNamMinDb = -30.0f, kNamMaxDb = -6.0f;
    static constexpr float kIrMinDb = -12.0f, kIrMaxDb = 12.0f;
};

struct ParamSpec {
    const char* name = nullptr;
    const char* unit = "";
    float min = 0.0f;
    float max = 1.0f;
    float def = 0.0f;
    ParamScale scale = ParamScale::Linear;
    const char* const* choices = nullptr; // Choice only: one label per step, from min to max

    float toValue(float normalized) const
    {
        const float n = normalized < 0.0f ? 0.0f : (normalized > 1.0f ? 1.0f : normalized);
        switch (scale)
        {
        case ParamScale::Log:
            return min * std::pow(max / min, n);
        case ParamScale::Toggle:
        case ParamScale::Momentary:
            return n >= 0.5f ? 1.0f : 0.0f;
        case ParamScale::Choice:
        case ParamScale::Stepped:
            return std::round(min + n * (max - min));
        case ParamScale::Linear:
            break;
        }
        return min + n * (max - min);
    }

    float toNormalized(float value) const
    {
        float n;
        switch (scale)
        {
        case ParamScale::Log:
            n = std::log(value / min) / std::log(max / min);
            break;
        case ParamScale::Toggle:
        case ParamScale::Momentary:
            n = value >= 0.5f ? 1.0f : 0.0f;
            break;
        default:
            n = (value - min) / (max - min);
            break;
        }
        return n < 0.0f ? 0.0f : (n > 1.0f ? 1.0f : n);
    }
};

// Base class for every block in the signal chain.
// Blocks always support up to two channels; in mono mode only the first is processed.
class Block {
public:
    virtual ~Block() = default;

    // Non-RT. Called before first use, and again whenever the sample rate or maximum buffer size changes.
    virtual void prepare(double sampleRate, uint32_t maxFrames) = 0;

    // Non-RT. Applies block settings that aren't host parameters (e.g. a NAM file path).
    // Returns false if the block can't be used with this config.
    virtual bool configure(const nlohmann::json& /*config*/) { return true; }

    // RT. `value` is the real value (already mapped through the ParamSpec).
    virtual void setParam(int index, float value) = 0;

    // RT. Processes in place. numChannels is 1 or 2.
    virtual void process(float* const* io, uint32_t numChannels, uint32_t frames) = 0;

    // RT. The host tempo, called before every process(). 120 BPM when the host doesn't report one.
    virtual void setTempo(double /*bpm*/) {}

    // RT. While the host's transport plays: the song position at the start of the coming process() buffer, in
    // quarter notes from the start of the song. Tempo-synced LFOs lock their phase to it, so they land on the beat.
    virtual void setSongPosition(double /*beats*/) {}

    // RT. A level the UI shows on the block (e.g. a compressor's gain reduction in dB); read after process().
    virtual float meter() const { return 0.0f; }

    // RT. Footswitches a press has latched on (with a Latch control), as bits: bit i is parameter i (a Momentary
    // one). They aren't host parameters, so the engine reports them (slotLatchParam()) and the chain state saves them.
    virtual uint32_t latched() const { return 0; }

    // RT, or non-RT before the block runs. Restores what latched() reported (from a preset or a saved project).
    // A block keeps them while its Latch control is off, and clears them only when Latch is switched off, so the
    // order in which the host restores Latch doesn't matter.
    virtual void setLatched(uint32_t /*bits*/) {}

    // Latency in samples this block adds. May only change across a configure()/prepare() call.
    virtual uint32_t latency() const { return 0; }

    // RT. Clears internal state (delay lines, tails).
    virtual void reset() {}

    // RT. The block runs again after being bypassed: process() wasn't called meanwhile, however long that was, so
    // anything it keeps in step with its input (the Hum Eliminator's phase) is out of step. Called before the
    // process() that starts the bypass crossfade.
    virtual void resume() {}

    // Non-RT, any thread, while the audio thread runs the block. What the block has learnt from its input (the Hum
    // Eliminator's hum), for a saved project to keep in its config under kLearntKey; null when nothing. configure()
    // takes it back. The engine never compares it when deciding whether a block can be kept.
    virtual nlohmann::json learnt() const { return nullptr; }

    // RT. The rig's input (after the input level, before the chain), called before every process() with the same
    // frame count; for blocks that listen to it, like a noise gate keyed from the guitar. numChannels is 1 or 2.
    virtual void setRigInput(const float* const* /*input*/, uint32_t /*numChannels*/) {}

    // RT. Where the block sends MIDI (MIDI Out), called before every process(); its frames are the buffer's.
    virtual void setMidiOutput(MidiOutput* /*output*/) {}

    // RT. A mono buffer, called before every process() with its frames, that the engine adds to the plugin's output
    // with the metronome: past the blocks after this one and the output level, so a click (the looper's count-in)
    // isn't distorted by an amp after it or turned down with the guitar. Blocks add to it, never overwrite it.
    virtual void setClickOutput(float* /*click*/) {}

    // RT. The levels normalized blocks are brought to (Settings), called before every process(); blocks that
    // normalize (NAM, IR) follow a change smoothly.
    virtual void setNormalizeLevels(const NormalizeLevels& /*levels*/) {}
};

enum class MeterStyle {
    Reduction, // dB, positive
    Looper,    // LooperStatus::encode()
    Percent,   // 0..100, how far along (the Hum Eliminator's learning)
};

// The block config key for what the block learnt (Block::learnt())
constexpr const char* kLearntKey = "learnt";
// The name of the saved profile what it learnt came from (the Hum Eliminator's; owner, 2026-12-20). Shown by the UI
// only: like kLearntKey, the engine never compares it when deciding whether a block can be kept. Loading a profile
// changes kProfileStampKey too, which it does compare, so the block is made again and takes the profile's learnt.
constexpr const char* kProfileKey = "profile";
constexpr const char* kProfileStampKey = "profileStamp";

struct BlockDescriptor {
    const char* typeId;      // stored in presets and plugin state; never rename
    const char* displayName;
    Category category;
    int numParams;
    std::array<ParamSpec, kParamsPerSlot> params;
    std::unique_ptr<Block> (*create)();

    // Optional UI hints.
    // A Toggle that makes `syncedParam` pick a note value (TempoSync) instead of its own unit; the knob's top is
    // the longest note for a time and the shortest for a rate.
    int syncParam = -1;
    int syncedParam = -1;
    bool syncedIsRate = false;
    // The UI shows meter() as a gain reduction in dB (0..meterRange) under this name, or as the looper's status
    const char* meterName = nullptr;
    float meterRange = 24.0f;
    MeterStyle meterStyle = MeterStyle::Reduction;
    // The block follows the played note and takes the "lookahead" config (ms; blocks/TrackedInput.hpp): the UI
    // shows a Lookahead button
    bool lookahead = false;
    // The block makes a stereo sound from a mono one (ping-pong echoes): in Mono mode the chain turns stereo at it
    bool stereo = false;
    // The block has an HQ mode (spectral pitch shifting, dsp/SpectralShifter.hpp) and takes the "hq" config: the UI
    // shows a Quality button
    bool hq = false;
    // The block follows the played note and has a Poly mode (owner, 2026-11-10): the "poly" config picks the chord
    // finder (dsp/PolyNoteFinder.hpp) over the single-note tracker; the UI shows a Tracking button (Mono, the default,
    // or Poly)
    bool poly = false;
};

// The "hq" block config (BlockDescriptor::hq): true for the HQ mode; absent, false or not an object: the standard one
inline bool hqFromConfig(const nlohmann::json& config)
{
    if (!config.is_object())
        return false;
    const auto it = config.find("hq");
    if (it == config.end())
        return false;
    if (it->is_boolean())
        return it->get<bool>();
    return it->is_number() && it->get<double>() >= 0.5;
}

// HQ's latencies (owner, 2026-12-07: 150 ms wasn't playable): the Quality menu offers HQ at each of these (ms), and
// the "hqLatency" block config picks one (dsp/SpectralShifter.hpp has each step's window). A shorter one smears
// chords and low notes more. Blocks saved before the steps have no "hqLatency" and keep 150 ms, the last step. Never
// remove or change one: the values are stored.
inline constexpr int kHqLatenciesMs[] = { 25, 40, 60, 75, 150 };
inline constexpr int kHqLegacyLatencyMs = 150;

// The "hqLatency" block config: the listed latency nearest to it; absent or not a number: 150 ms
inline int hqLatencyFromConfig(const nlohmann::json& config)
{
    if (!config.is_object())
        return kHqLegacyLatencyMs;
    const auto it = config.find("hqLatency");
    if (it == config.end() || !it->is_number())
        return kHqLegacyLatencyMs;
    const double ms = it->get<double>();
    if (!std::isfinite(ms))
        return kHqLegacyLatencyMs;
    int best = kHqLatenciesMs[0];
    for (const int step : kHqLatenciesMs)
        if (std::abs(step - ms) < std::abs(best - ms))
            best = step;
    return best;
}

// The "poly" block config (BlockDescriptor::poly): true for Poly tracking; absent, false or not an object: Mono
inline bool polyFromConfig(const nlohmann::json& config)
{
    if (!config.is_object())
        return false;
    const auto it = config.find("poly");
    if (it == config.end())
        return false;
    if (it->is_boolean())
        return it->get<bool>();
    return it->is_number() && it->get<double>() >= 0.5;
}

} // namespace xythos
