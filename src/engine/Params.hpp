// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <cstdint>

namespace lunarrig {

constexpr int kMaxBlocks = 32;
constexpr int kParamsPerSlot = 16;
constexpr int kSlotParamCount = 1 + kParamsPerSlot; // bypass + block parameters

// The global pedals (owner, 2026-12-21): blocks that run before the chain, whatever the preset, with controls in the
// bottom bar and the whole pedal in a popup: the Hum Eliminator, then Retune (the tuner between them). Each has a
// slot of its own past the chain's, kMaxBlocks + pedal, whose host parameters come after the others (kParamPedalBase):
// slotParam() and the rest take those slots too. Neither is ever in presets.
enum GlobalPedal : int {
    kHumPedal,
    kRetunePedal,
    kPedalCount
};

constexpr int pedalSlot(int pedal)
{
    return kMaxBlocks + pedal;
}

constexpr bool isPedalSlot(int slot)
{
    return slot >= kMaxBlocks && slot < kMaxBlocks + kPedalCount;
}

// Host parameter indices. These are the DAW's automation IDs, so existing indices must never move:
// parameters added in later milestones go after the slots (see kFirstLaterParam).
enum GlobalParam : uint32_t {
    kParamInputMode,        // 0 = mono, 1 = stereo
    kParamInput,            // dB
    kParamBass,             // dB; hidden and unused since 2026-12-21 (owner: redundant), as are Middle and Treble
    kParamMiddle,           // dB
    kParamTreble,           // dB
    kParamOutput,           // dB
    kParamBypass,           // global bypass
    kParamLimiter,          // output limiter on/off

    // outputs (DSP -> UI)
    kParamInPeakL,          // dBFS
    kParamInPeakR,
    kParamOutPeakL,
    kParamOutPeakR,
    kParamInClip,           // 1 while the input has recently clipped
    kParamOutClip,
    kParamLimiterReduction, // dB of gain reduction (positive)

    kGlobalParamCount
};

constexpr uint32_t kSlotParamBase = kGlobalParamCount;

// Learnt Export's slot part (see kParamLearntExport): the chain's slots and the global pedals'
constexpr uint32_t kLearntExportSlots = 64;
static_assert(kMaxBlocks + kPedalCount <= static_cast<int>(kLearntExportSlots));
constexpr uint32_t kFirstLaterParam = kSlotParamBase + kMaxBlocks * kSlotParamCount;

// Parameters added after the slot block. Append only.
enum LaterParam : uint32_t {
    // outputs: which slots have a block running in the audio engine, as two 16-bit masks (floats hold these exactly)
    kParamRunningSlotsLow = kFirstLaterParam,
    kParamRunningSlotsHigh,

    // chain exchange for hosts that don't deliver UI state (see state/ChainExchange.hpp)
    kParamInstanceId,       // output: this plugin instance's random ID
    kParamChainRevision,    // input, hidden: bumped by the UI after writing the exchange file

    // outputs: one meter per slot, for blocks that show a level (Block::meter(), e.g. compressor gain reduction)
    kParamSlotMeterBase,
    kParamSlotMeterEnd = kParamSlotMeterBase + kMaxBlocks,

    // MIDI learn: the UI asks for learning by setting kParamMidiLearn to 1; the DSP reports every CC it receives
    // as channel * 128 + cc in kParamMidiLastCc (value in kParamMidiLastValue) and bumps kParamMidiCcCount, so the
    // UI can map it, and can pass mapped values on to the host in formats where the DSP can't
    kParamMidiLearn = kParamSlotMeterEnd, // input, hidden
    kParamMidiLastCc,                     // output, hidden
    kParamMidiCcCount,                    // output, hidden
    kParamMidiLastValue,                  // output, hidden: 0..127

    // merge of the split (M6)
    kParamMergeBalance,     // -100 (only A) .. 100 (only B) %; both at full level in the middle
    kParamMergeLevelA,      // dB
    kParamMergeLevelB,
    kParamMergePanA,        // -100 (left) .. 100 (right) %; the chain is stereo after a merge, in Mono mode too
    kParamMergePanB,
    kParamMergeInvertA,     // phase invert
    kParamMergeInvertB,

    // tuner (M8)
    kParamTuner,            // on/off
    kParamTunerMute,        // mute the guitar while the tuner is on
    kParamTunerReference,   // A4 in Hz
    kParamTunerStrobe,      // hidden, unused: picked the Aurora strobe over the Arc needle, until Aurora was removed (owner, 2026-12-21)
    kParamTunerFrequency,   // output: detected frequency in Hz, 0 when there's no clear note
    kParamTunerClarity,     // output: 0..1

    // metronome (M9). Tempo, volume, on/off and sync are automatable; the rest are hidden settings.
    kParamMetronome,        // on/off (start/stop, or armed to follow the DAW's transport)
    kParamMetroTempo,       // BPM
    kParamMetroVolume,      // %
    kParamMetroSync,        // follow the DAW's tempo, meter and transport
    kParamMetroBeats,       // beats per bar, 1..16
    kParamMetroNoteValue,   // 0..3: the beat is a half, quarter, eighth or sixteenth note
    kParamMetroGrouping,    // UI only: bit i set = a group starts at beat i (0 = no grouping)
    kParamMetroSubdivision, // MetroSubdivision
    kParamMetroSound,       // 0 Classic, 1 Digital, 2 Beep
    kParamMetroSubVolume,   // %, relative to the volume
    kParamMetroTrainer,     // 0 off, 1 step, 2 gradual
    kParamMetroTrainerStart, // BPM
    kParamMetroTrainerEnd,   // BPM
    kParamMetroTrainerStep,  // BPM per step
    kParamMetroTrainerEvery, // bars per step
    kParamMetroTrainerBars,  // bars for the gradual ramp
    kParamMetroGap,         // gap trainer on/off
    kParamMetroGapPlay,     // bars
    kParamMetroGapMute,     // bars
    kParamMetroAccent1,     // 16 beats: 0 mute, 1 soft, 2 normal, 3 accent
    kParamMetroAccent16 = kParamMetroAccent1 + 15,
    kParamMetroBeat,        // output: beat being heard (0-based), -1 when stopped
    kParamMetroBeatCount,   // output: counts beats, so the UI can pulse on every one
    kParamMetroBar,         // output: bar (0-based)
    kParamMetroLiveTempo,   // output: tempo being played (the trainer changes it; the DAW's in sync mode)
    kParamMetroSilent,      // output: 1 while the gap trainer mutes the click

    kParamMergeAlign,       // ms: > 0 delays branch B, < 0 delays branch A, to line up two amps' timing

    // Outputs, hidden: each slot's latched footswitches (Block::latched(), bit i = parameter i), so the UI can show
    // them and save them in presets
    kParamSlotLatchBase,
    kParamSlotLatchEnd = kParamSlotLatchBase + kMaxBlocks,

    // added after the latches (each new one goes last: the indices are DAW automation IDs)
    kParamTunerRunes = kParamSlotLatchEnd, // hidden, unused: the Runes view (owner, 2026-10-31), until it was removed (owner, 2026-12-21)
    kParamTunerChevrons,    // hidden, unused: picked Chevrons over Hive, until Hive was removed (owner, 2026-11-01)

    // The global looper (owner, 2026-11-01; was a block): its 16 controls in LooperParam order, real values. The
    // footswitches (Rec/Dub, Play/Stop, Clear, Tap) are 1 while held and act on the press. Then its outputs.
    kParamLooperBase,
    kParamLooperEnd = kParamLooperBase + 16,
    kParamLooperState = kParamLooperEnd, // output, hidden: LooperReport::encodeState()
    kParamLooperPosition,   // output, hidden: 0..1 round the loop (a timed recording: how much is done)
    kParamLooperCount,      // output, hidden: counting in, the click being counted (1..); else 0
    kParamLooperLength,     // output, hidden: the loop's length in seconds
    kParamLooperCellBase,   // outputs, hidden: waveform cells (encodeLooperCell()), the first the one written last
    kParamLooperCellEnd = kParamLooperCellBase + 8,
    // hidden, internal: the UI pulses it (1, then 0 again) when the looper's page opens, so the DSP reserves the
    // loop's memory (23 MB) in this run only. Owner, 2026-11-01: not in instances that never use the looper, and
    // the looper is ephemeral: nothing about it survives a save, so a reopened project starts without the memory.
    kParamLooperWake = kParamLooperCellEnd,
    // saving the loop to a file (owner, 2026-11-01): the UI bumps Looper Export (input, hidden, a counter); the DSP
    // writes the loop to looperExportFile() and answers in Looper Exported (output, hidden: counter * 2 + 1 if it
    // wrote it, counter * 2 if there was nothing to write)
    kParamLooperExport,
    kParamLooperExported,
    // the looper page's edits (owner, 2026-11-01), hidden, each a request the DSP acts on when it changes (a
    // counter, so the same request twice still is one): Looper Delete deletes a pass (counter * 8 + its lane, from 0);
    // Looper Start sets where Play starts the loop (counter * 1001 + where, 0..1000 of the way round)
    kParamLooperDelete,
    kParamLooperStart,

    // MIDI Program Change (owner, 2026-11-02: footswitches like the M-Vave Chocolate send only those), outputs,
    // hidden. The DSP reports every Program Change as channel * 128 + program in MIDI Last Program and bumps MIDI
    // Program Count, for MIDI learn as with CCs; a learned one sets its parameter to MIDI Program Value, which the
    // UI passes on to the host in formats where the DSP can't. When the DSP has loaded a preset for a Program Change
    // (Settings::programPresets), Preset Program says so: count * 128 + program, the count bumped each time.
    // (the count comes last: hosts tend to report changes in index order, and the UI acts on the count)
    kParamMidiLastProgram,
    kParamMidiProgramValue,
    kParamMidiProgramCount,
    kParamPresetProgram,

    // Hum Eliminator profiles (owner, 2026-12-20), hidden: the UI asks for what the block in a slot has learnt by
    // bumping Learnt Export (input: counter * kLearntExportSlots + slot, a global pedal's slot included); the DSP
    // writes it to learntExportFile() and answers in Learnt Exported (output: counter * 2 + 1 if it wrote it,
    // counter * 2 if the block had learnt nothing)
    kParamLearntExport,
    kParamLearntExported,

    // The capo (owner, 2026-12-20; was a block): the whole rig shifted by whole semitones plus Fine, before the chain
    // (dsp/CapoShifter.hpp). Not in presets: like a real capo it belongs to the guitar, not the tone. Hidden and
    // unused since 2026-12-21: Retune, a global pedal, took its place (the UI moves a project's values over).
    kParamCapo,             // semitones, whole
    kParamCapoFine,         // cents

    // The global pedals (owner, 2026-12-21; GlobalPedal): each a slot's worth, bypass then 16 controls, normalized
    // like a slot's; then their meters (outputs)
    kParamPedalBase,
    kParamPedalEnd = kParamPedalBase + kPedalCount * kSlotParamCount,
    kParamPedalMeterBase = kParamPedalEnd,
    kParamPedalMeterEnd = kParamPedalMeterBase + kPedalCount,

    // Output, hidden (owner, 2026-12-24): while the Hum Eliminator holds its default profile, which it took when it was
    // switched on, the profile's humProfileId(), so the UI can show it; else 0
    kParamHumDefault = kParamPedalMeterEnd,

    // Outputs, hidden (owner, 2026-12-25): the latency the host is told (Engine::latency()), in samples and in ms, for
    // the top bar
    kParamLatencySamples,
    kParamLatencyMs,

    // Output, hidden: counts 1..999 round, a step every half second of audio processed. It stands still while the host
    // isn't running the plugin (switched off, or its audio engine stopped), so the UI can say why a chain isn't running
    kParamAudioHeartbeat,

    kParamCount
};

// (a global pedal's slot, isPedalSlot(), gives its parameters after the others)
constexpr uint32_t slotBypassParam(int slot)
{
    return slot >= kMaxBlocks ? kParamPedalBase + static_cast<uint32_t>((slot - kMaxBlocks) * kSlotParamCount)
                              : kSlotParamBase + static_cast<uint32_t>(slot * kSlotParamCount);
}

constexpr uint32_t slotParam(int slot, int param)
{
    return slotBypassParam(slot) + 1 + static_cast<uint32_t>(param);
}

constexpr uint32_t slotMeterParam(int slot)
{
    return slot >= kMaxBlocks ? kParamPedalMeterBase + static_cast<uint32_t>(slot - kMaxBlocks)
                              : kParamSlotMeterBase + static_cast<uint32_t>(slot);
}

constexpr uint32_t slotLatchParam(int slot)
{
    return kParamSlotLatchBase + static_cast<uint32_t>(slot);
}

constexpr uint32_t looperParam(int param)
{
    return kParamLooperBase + static_cast<uint32_t>(param);
}

// A chain slot's parameter (not a global pedal's)
constexpr bool isSlotParam(uint32_t index)
{
    return index >= kSlotParamBase && index < kFirstLaterParam;
}

// A global pedal's parameter (its bypass or a control)
constexpr bool isPedalParam(uint32_t index)
{
    return index >= kParamPedalBase && index < kParamPedalEnd;
}

// The slot whose bypass or control a parameter is (a global pedal's slot for theirs), -1 for others; `param` gets the
// control (-1 for the bypass)
constexpr int slotOfParam(uint32_t index, int& param)
{
    uint32_t offset = 0;
    int base = 0;
    if (isSlotParam(index))
        offset = index - kSlotParamBase;
    else if (isPedalParam(index))
    {
        offset = index - kParamPedalBase;
        base = kMaxBlocks;
    }
    else
    {
        param = -1;
        return -1;
    }
    param = static_cast<int>(offset % kSlotParamCount) - 1;
    return base + static_cast<int>(offset / kSlotParamCount);
}

// The value (as the host sees it) a CC value 0..127 sets a mapped parameter to
float midiCcToValue(uint32_t index, int ccValue);

// Parameters a MIDI controller can be mapped to: the user-facing inputs (globals, slots and the looper's)
constexpr bool isMidiMappable(uint32_t index)
{
    return (index < kParamInPeakL && (index < kParamBass || index > kParamTreble)) || isSlotParam(index) || (index >= kParamLooperBase && index < kParamLooperEnd)
        || isPedalParam(index);
}

// What a learned Program Change does to a parameter: nothing (a knob has no use for one), flip a switch, or press a
// footswitch control (1 for one buffer, then 0 again: the looper's Rec/Dub, Play/Stop, Clear and Tap)
enum class ProgramAction : uint8_t { None, Flip, Press };

// For parameters outside the slots; a slot's depends on its block (ChainState::programAction())
ProgramAction globalProgramAction(uint32_t index);

// The value a flip sets a parameter at `current` to (a slot parameter's is normalized)
float flippedValue(uint32_t index, float current);

enum ParamFlags : uint32_t {
    kParamFlagNone    = 0,
    kParamFlagOutput  = 1 << 0,
    kParamFlagToggle  = 1 << 1,
    kParamFlagInteger = 1 << 2,
    kParamFlagHidden  = 1 << 3,
};

struct GlobalParamSpec {
    const char* name;
    const char* symbol;
    const char* unit;
    float min, max, def;
    uint32_t flags;
};

// Spec for any parameter that isn't a slot parameter (globals and later parameters)
const GlobalParamSpec& globalParamSpec(uint32_t index);

} // namespace lunarrig
