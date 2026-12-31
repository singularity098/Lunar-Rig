// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "state/ChainMigration.hpp"

#include "state/Library.hpp"

#include "engine/blocks/DriveBlocks.hpp"
#include "engine/blocks/FeedbackBlock.hpp"
#include "engine/blocks/HumEliminatorBlock.hpp"
#include "engine/blocks/InstrumentBlocks.hpp"
#include "engine/blocks/LaserWhammyBlock.hpp"
#include "engine/blocks/LooperBlock.hpp"
#include "engine/blocks/MidiOutBlock.hpp"
#include "engine/blocks/NamBlock.hpp"
#include "engine/blocks/NoteThreshold.hpp"
#include "engine/blocks/OrganBlock.hpp"
#include "engine/blocks/RetuneBlock.hpp"
#include "engine/blocks/SynthBlocks.hpp"
#include "engine/blocks/TalkBoxBlock.hpp"
#include "engine/blocks/VolumeBlocks.hpp"
#include "engine/blocks/WahBlocks.hpp"

namespace lunarrig {

namespace {

// The Threshold's steps from E2 as those from A0, which start lower for basses and 7-strings (owner, 2026-12-31)
template <int Param>
void lowerThreshold(std::array<float, kParamsPerSlot>& params)
{
    params[Param] = thresholdFromE2(params[Param]);
}

// (the Auto Whammy's shares its slot with Sensitivity, which stays as it is; after the migrations that set its Source)
void lowerLaserThreshold(std::array<float, kParamsPerSlot>& params)
{
    if (static_cast<int>(kLaserWhammyBlockDescriptor.params[kLaserWhammyParamSource].toValue(params[kLaserWhammyParamSource])) == kLaserSourcePick)
        lowerThreshold<kLaserWhammyParamSensitivity>(params);
}

constexpr Migration kMigrations[] = {
    { &kNamBlockDescriptor, kNamToneKey, kNamParamBass, kNamParamTreble }, // NamBlock.hpp
    { &kAutoWahBlockDescriptor, kAutoWahSourceKey, kAutoWahParamType, kAutoWahParamSync }, // WahBlocks.hpp
    { &kVolumeBlockDescriptor, kVolumeAutoKey, kVolumeParamSource, kVolumeParamDirection }, // VolumeBlocks.hpp
    { &kHumEliminatorBlockDescriptor, kHumBurstsKey, kHumParamHiss, kHumParamHiss }, // HumEliminatorBlock.hpp
    { &kTrumpetBlockDescriptor, kPerformedRoomKey, kTrumpetParamRoom, kTrumpetParamRoom }, // InstrumentBlocks.hpp
    { &kViolinBlockDescriptor, kPerformedRoomKey, kViolinParamRoom, kViolinParamRoom },
    { &kOrganBlockDescriptor, kOrganKeysKey, kOrganParamType, kOrganParamTrack }, // OrganBlock.hpp
    { &kTalkBoxBlockDescriptor, kTalkHumanKey, kTalkParamHuman, kTalkParamDrive }, // TalkBoxBlock.hpp
    { &kMidiOutBlockDescriptor, kMidiOutPolyKey, kMidiOutParamMode, kMidiOutParamMode }, // MidiOutBlock.hpp
    { &kFeedbackBlockDescriptor, kFeedbackTrackKey, kFeedbackParamTrack, kFeedbackParamTrack }, // FeedbackBlock.hpp
    { &kChipSynthBlockDescriptor, kChipChannelsKey, kChipParamDuty, kChipParamEcho, chipMigrate }, // ChipSynthBlock.hpp
    { &kLaserWhammyBlockDescriptor, kLaserMovesKey, kLaserWhammyParamWait, kLaserWhammyParamRandom, laserMigrate }, // LaserWhammyBlock.hpp
    // (no controls of its own to set, only a changed list and a shared slot)
    { &kLaserWhammyBlockDescriptor, kLaserThresholdKey, 1, 0, laserThresholdMigrate },
    { &kLaserWhammyBlockDescriptor, kThresholdLowKey, 1, 0, lowerLaserThreshold }, // NoteThreshold.hpp
    { &kAutoWahBlockDescriptor, kThresholdLowKey, 1, 0, lowerThreshold<kAutoWahParamThreshold> },
    { &kTalkBoxBlockDescriptor, kThresholdLowKey, 1, 0, lowerThreshold<kTalkParamThreshold> },
    { &kDistortionBlockDescriptor, kDriveBlendKey, kDistParamBlend, kDistParamBlend }, // DriveBlocks.hpp
    { &kFuzzBlockDescriptor, kDriveBlendKey, kFuzzParamBlend, kFuzzParamBlend },
    { &kEnvDriveBlockDescriptor, kDriveBlendKey, kEnvDriveParamBlend, kEnvDriveParamBlend },
    { &kGatedFuzzBlockDescriptor, kDriveBlendKey, kGatedFuzzParamBlend, kGatedFuzzParamBlend },
};

} // namespace

void setMigratedDefaults(BlockState& block, const Migration& migration)
{
    if (migration.remap != nullptr)
        migration.remap(block.params);
    for (int p = migration.first; p <= migration.last; ++p)
    {
        const ParamSpec& spec = migration.type->params[static_cast<size_t>(p)];
        block.params[static_cast<size_t>(p)] = spec.toNormalized(spec.def);
    }
}

std::vector<MigratedSlot> migrateBlocks(ChainState& chain)
{
    // built-in NAM models renamed since (the DSP finds them by the old name too)
    for (BlockState& block : chain.blocks)
        if (const auto path = block.config.find("path"); path != block.config.end() && path->is_string())
            if (const std::string old = path->get<std::string>(), now = builtinPathNow(old); now != old)
            {
                *path = now;
                if (const std::optional<std::string> hash = hashLibraryFile(now))
                    block.config["hash"] = *hash;
            }

    std::vector<MigratedSlot> changed;
    for (BlockState& block : chain.blocks)
    {
        for (const Migration& migration : kMigrations)
        {
            if (block.typeId != migration.type->typeId || block.config.contains(migration.key))
                continue;
            setMigratedDefaults(block, migration);
            block.config[migration.key] = true;
            changed.push_back({ static_cast<int>(block.slot), &migration });
        }
    }
    return changed;
}

void markMigrated(BlockState& block)
{
    for (const Migration& migration : kMigrations)
        if (block.typeId == migration.type->typeId)
            block.config[migration.key] = true;
}

std::optional<LooperSettings> retireLoopers(ChainState& chain)
{
    std::optional<LooperSettings> settings;
    for (int i = static_cast<int>(chain.blocks.size()) - 1; i >= 0; --i)
    {
        const BlockState& block = chain.blocks[static_cast<size_t>(i)];
        if (block.typeId != kLooperBlockDescriptor.typeId)
            continue;
        LooperSettings values {};
        for (int p = 0; p < kLooperParamCount; ++p)
            values[static_cast<size_t>(p)] = kLooperBlockDescriptor.params[static_cast<size_t>(p)].toValue(block.params[static_cast<size_t>(p)]);
        if (!block.config.contains(kLooperCountInKey))
        {
            for (int p = kLooperParamMode; p <= kLooperParamClick; ++p)
                values[static_cast<size_t>(p)] = kLooperBlockDescriptor.params[static_cast<size_t>(p)].def;
            values[kLooperParamMode] = 1.0f; // it was a Free looper
        }
        if (!block.config.contains(kLooperLatencyKey))
            values[kLooperParamLatency] = kLooperBlockDescriptor.params[kLooperParamLatency].def;
        settings = values; // the first one's, as the loop goes from the last to the first
        for (MidiMapping& mapping : chain.midi)
            for (int p = 0; p < kLooperParamCount; ++p)
                if (mapping.param == slotParam(block.slot, p))
                    mapping.param = looperParam(p);
        chain.remove(i);
    }
    return settings;
}

std::vector<int> retirePolyChips(ChainState& chain)
{
    // the Poly Chip's controls, in its slot order, and where each went on the Chip Synth (-1: gone)
    constexpr int kWent[] = {
        kChipParamWave,       // Wave
        -1,                   // Voices
        -1,                   // Focus
        -1,                   // Arp (Off, Up, Down: not the Chip Synth's)
        -1,                   // Arp Rate
        -1,                   // Release
        kChipParamCrush,      // Crush
        kChipParamOctave,     // Octave
        kChipParamMix,        // Mix
        kChipParamQuantize,   // Quantize
        kChipParamPickFilter, // Pick Filter
        kChipParamTrack,      // Track
    };
    constexpr int kOldCount = static_cast<int>(sizeof(kWent) / sizeof(kWent[0]));
    const BlockDescriptor& chip = kChipSynthBlockDescriptor;
    std::vector<int> changed;
    for (BlockState& block : chain.blocks)
    {
        if (block.typeId != kRetiredPolyChipType)
            continue;
        std::array<float, kParamsPerSlot> params {};
        for (int p = 0; p < chip.numParams; ++p)
        {
            const ParamSpec& spec = chip.params[static_cast<size_t>(p)];
            params[static_cast<size_t>(p)] = spec.toNormalized(spec.def);
        }
        params[kChipParamVibrato] = chip.params[kChipParamVibrato].toNormalized(0.0f);
        for (int p = 0; p < kOldCount; ++p)
            if (kWent[p] >= 0)
                params[static_cast<size_t>(kWent[p])] = block.params[static_cast<size_t>(p)];
        block.params = params;
        block.typeId = chip.typeId;
        if (!block.config.is_object())
            block.config = nlohmann::json::object();
        block.config["poly"] = true;
        block.latched = 0;
        // MIDI mappings follow the controls; ones to controls that went go too
        for (size_t m = chain.midi.size(); m-- > 0;)
        {
            MidiMapping& mapping = chain.midi[m];
            for (int p = 0; p < kParamsPerSlot; ++p)
            {
                if (mapping.param != slotParam(block.slot, p))
                    continue;
                const int to = p < kOldCount ? kWent[p] : -1;
                if (to >= 0)
                    mapping.param = slotParam(block.slot, to);
                else
                    chain.midi.erase(chain.midi.begin() + static_cast<std::ptrdiff_t>(m));
                break;
            }
        }
        changed.push_back(block.slot);
    }
    return changed;
}

bool retireDrumTriggers(ChainState& chain)
{
    bool any = false;
    for (int i = static_cast<int>(chain.blocks.size()) - 1; i >= 0; --i)
    {
        const BlockState& block = chain.blocks[static_cast<size_t>(i)];
        if (block.typeId != kRetiredDrumTriggerType)
            continue;
        const uint32_t first = slotBypassParam(block.slot);
        std::erase_if(chain.midi, [first](const MidiMapping& m) { return m.param >= first && m.param < first + kSlotParamCount; });
        chain.remove(i);
        any = true;
    }
    return any;
}

std::optional<CapoSettings> retireCapos(ChainState& chain)
{
    // the Capo's Shift and Fine as they were (its slots 0 and 1)
    const ParamSpec shift { "Shift", "st", -12.0f, 12.0f, -1.0f, ParamScale::Stepped };
    const ParamSpec fine { "Fine", "ct", -50.0f, 50.0f, 0.0f, ParamScale::Linear };
    const ParamSpec timbre { "Timbre", "%", 0.0f, 100.0f, 0.0f, ParamScale::Linear };
    const int retune = pedalSlot(kRetunePedal);
    std::optional<CapoSettings> settings;
    bool fromOne = false; // settings came from a Capo that was on
    for (int i = static_cast<int>(chain.blocks.size()) - 1; i >= 0; --i)
    {
        const BlockState& block = chain.blocks[static_cast<size_t>(i)];
        if (block.typeId != kRetiredCapoType)
            continue;
        // the first one that's on wins (the loop goes from the last to the first)
        if (!block.bypass)
        {
            settings = CapoSettings { shift.toValue(block.params[0]), fine.toValue(block.params[1]),
                                      timbre.toValue(block.params[4]) };
            fromOne = true;
        }
        else if (!fromOne)
            settings = CapoSettings {};
        for (size_t m = chain.midi.size(); m-- > 0;)
        {
            MidiMapping& mapping = chain.midi[m];
            if (mapping.param == slotParam(block.slot, 0))
                mapping.param = slotParam(retune, kRetuneParamShift);
            else if (mapping.param == slotParam(block.slot, 1))
                mapping.param = slotParam(retune, kRetuneParamFine);
            else if (mapping.param == slotParam(block.slot, 4))
                mapping.param = slotParam(retune, kRetuneParamTimbre);
            else if (mapping.param >= slotBypassParam(block.slot) && mapping.param < slotBypassParam(block.slot) + kSlotParamCount)
                chain.midi.erase(chain.midi.begin() + static_cast<std::ptrdiff_t>(m));
        }
        chain.remove(i);
    }
    return settings;
}

std::vector<HostValue> retuneValues(const CapoSettings& capo)
{
    const int slot = pedalSlot(kRetunePedal);
    const auto& params = kRetuneBlockDescriptor.params;
    return {
        { slotBypassParam(slot), 0.0f },
        { slotParam(slot, kRetuneParamShift), params[kRetuneParamShift].toNormalized(std::round(capo.semitones)) },
        { slotParam(slot, kRetuneParamFine), params[kRetuneParamFine].toNormalized(capo.cents) },
        { slotParam(slot, kRetuneParamTimbre), params[kRetuneParamTimbre].toNormalized(capo.timbre) },
    };
}

std::optional<RetiredPedal> retireHumEliminators(ChainState& chain)
{
    const BlockDescriptor& type = kHumEliminatorBlockDescriptor;
    const int pedal = pedalSlot(kHumPedal);
    std::optional<RetiredPedal> retired;
    bool fromOne = false; // from one that was on
    for (int i = static_cast<int>(chain.blocks.size()) - 1; i >= 0; --i)
    {
        const BlockState& block = chain.blocks[static_cast<size_t>(i)];
        if (block.typeId != type.typeId)
            continue;
        // the first one that's on wins (the loop goes from the last to the first)
        if (!block.bypass || !fromOne)
        {
            fromOne = !block.bypass;
            RetiredPedal settings;
            settings.config = block.config.is_object() ? block.config : nlohmann::json::object();
            std::array<float, kParamsPerSlot> params = block.params;
            // a block saved before Bursts had 0 in its slot: its default, as the DSP ran it (ChainMigration's rule)
            if (!settings.config.contains(kHumBurstsKey))
            {
                params[kHumParamHiss] = type.params[kHumParamHiss].toNormalized(type.params[kHumParamHiss].def);
                settings.config[kHumBurstsKey] = true;
            }
            params[kHumParamLearn] = 0.0f;
            settings.values.push_back({ slotBypassParam(pedal), block.bypass ? 1.0f : 0.0f });
            for (int p = 0; p < type.numParams; ++p)
                settings.values.push_back({ slotParam(pedal, p), params[static_cast<size_t>(p)] });
            retired = std::move(settings);
        }
        for (MidiMapping& mapping : chain.midi)
        {
            if (mapping.param >= slotBypassParam(block.slot) && mapping.param < slotBypassParam(block.slot) + kSlotParamCount)
                mapping.param = slotBypassParam(pedal) + (mapping.param - slotBypassParam(block.slot));
        }
        chain.remove(i);
    }
    // (two blocks mapped alike now map the same control: one mapping each is kept)
    for (size_t m = chain.midi.size(); m-- > 0;)
    {
        for (size_t k = 0; k < m; ++k)
        {
            if (chain.midi[k].param == chain.midi[m].param)
            {
                chain.midi.erase(chain.midi.begin() + static_cast<std::ptrdiff_t>(m));
                break;
            }
        }
    }
    return retired;
}

} // namespace lunarrig
