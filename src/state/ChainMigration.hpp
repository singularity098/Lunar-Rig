// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"
#include "engine/looper/Looper.hpp"
#include "state/ChainState.hpp"

#include <array>
#include <optional>
#include <vector>

namespace lunarrig {

// What every chain from outside (a project, a preset) goes through before it's used: the UI does it, and the DSP
// too when it loads a preset for a MIDI Program Change itself.

// Controls added to a block type after it was released: blocks saved before them lack the config key, and their
// new controls hold the host's unused values (0), so the DSP ignores them until the key is there
struct Migration {
    const BlockDescriptor* type;
    const char* key;
    int first, last; // the controls added
    // A control's list changed as well: turns a block's old host values into the new ones' (once)
    void (*remap)(std::array<float, kParamsPerSlot>& params) = nullptr;
};

// A block's migration: the slot and which one (a type can have several)
struct MigratedSlot {
    int slot;
    const Migration* migration;
};

// Sets a migrated block's new controls to their defaults (NAM tone: 0 dB, flat), and brings its old ones up to date
// (Migration::remap): only ever on the values it was saved with
void setMigratedDefaults(BlockState& block, const Migration& migration);

// Blocks from before their type's later controls get them at their defaults, and the config marks them, so the DSP
// applies them. Returns the migrations done.
std::vector<MigratedSlot> migrateBlocks(ChainState& chain);

// A new block has its type's later controls already: sets their config keys, so migrateBlocks() leaves it alone
void markMigrated(BlockState& block);

// The retired Looper block's settings as the global looper's, in LooperParam order (real values); the footswitches
// are left out
using LooperSettings = std::array<float, kLooperParamCount>;

// Takes Looper blocks out of a chain (owner, 2026-11-01: the looper is global now): MIDI mappings to their controls
// move to the global looper's, and the first one's settings are returned (as it had them: one saved before Count In
// or Latency existed gets Free mode and the default latency, as the DSP ran it)
std::optional<LooperSettings> retireLoopers(ChainState& chain);

// The Poly Chip block was removed on 2026-11-10 (owner: every pedal that follows notes has a Poly mode instead). Its
// blocks become Chip Synths with Poly tracking (config "poly"), keeping its Wave, Quantize, Crush, Octave, Mix, Pick
// Filter and Track (the same ranges, so the same normalized values), the Arp off and no vibrato (it had none); Voices,
// Focus and Release go, and so do MIDI mappings to them. Mappings to the others follow them. Returns the slots
// changed, whose host parameters the caller must set from the block's params.
std::vector<int> retirePolyChips(ChainState& chain);

// The removed Poly Chip's typeId
inline constexpr const char* kRetiredPolyChipType = "polychip";

// The Capo block was removed on 2026-12-20 (owner: the capo is a global control now, before the chain, "always
// available regardless of profile"). Its blocks are taken out of a chain and the first one that's on gives the global
// capo its Shift and Fine (one that's bypassed gives 0, as it sounded); its Dry, Window and Timbre go. MIDI mappings to
// Shift and Fine move to the global Capo and Capo Fine, the rest go. Nothing (nullopt) when the chain had none.
// (Since 2026-12-21 the global capo is Retune, a global pedal: the mappings go to its Shift, Fine and Timbre, and the
// caller gives it the settings, retuneValues().)
struct CapoSettings {
    float semitones = 0.0f;
    float cents = 0.0f;
    float timbre = 100.0f; // %: Retune's default (owner, 2026-12-21)
};
std::optional<CapoSettings> retireCapos(ChainState& chain);

// A host parameter and the value it's set to
struct HostValue {
    uint32_t param = 0;
    float value = 0.0f;
};

// Retune's host values for a capo's settings: on, with that Shift, Fine and Timbre
std::vector<HostValue> retuneValues(const CapoSettings& capo);

// The Hum Eliminator became a global pedal on 2026-12-21 (owner: before Retune, whatever the preset). Its blocks are
// taken out of a chain, and the first one that's on (else the first) gives the global Hum Eliminator its settings and
// what it learnt; MIDI mappings to its controls move to the global pedal's. Nothing (nullopt) when the chain had none.
struct RetiredPedal {
    std::vector<HostValue> values; // the global pedal's bypass and controls, for the host
    nlohmann::json config;         // its config (the learnt hum, the profile), for ChainState::pedals
};
std::optional<RetiredPedal> retireHumEliminators(ChainState& chain);

// The Drum Trigger was removed on 2026-12-23 (owner: not much hope for it). Its blocks are taken out of a chain, with
// their MIDI mappings, and the guitar goes on past where they were. True when the chain had any.
bool retireDrumTriggers(ChainState& chain);
inline constexpr const char* kRetiredDrumTriggerType = "drumtrigger";

// The removed Capo's typeId
inline constexpr const char* kRetiredCapoType = "capo";

} // namespace lunarrig
