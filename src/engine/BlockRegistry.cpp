// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/BlockRegistry.hpp"

#include "engine/blocks/AcousticBlock.hpp"
#include "engine/blocks/AmbientBlocks.hpp"
#include "engine/blocks/AnalogDelayBlock.hpp"
#include "engine/blocks/BarberPoleBlock.hpp"
#include "engine/blocks/BitcrusherBlock.hpp"
#include "engine/blocks/ChorusBlock.hpp"
#include "engine/blocks/CloudBlocks.hpp"
#include "engine/blocks/CompBlocks.hpp"
#include "engine/blocks/CompressorBlock.hpp"
#include "engine/blocks/DelayBlock.hpp"
#include "engine/blocks/DelayFxBlocks.hpp"
#include "engine/blocks/DiBlocks.hpp"
#include "engine/blocks/DoppelgangerBlock.hpp"
#include "engine/blocks/DoublerBlock.hpp"
#include "engine/blocks/DriveBlocks.hpp"
#include "engine/blocks/EchoBlocks.hpp"
#include "engine/blocks/EnhancerBlock.hpp"
#include "engine/blocks/EqBlocks.hpp"
#include "engine/blocks/PickupSwapBlock.hpp"
#include "engine/blocks/FeedbackBlock.hpp"
#include "engine/blocks/FilterBlock.hpp"
#include "engine/blocks/FlangerBlock.hpp"
#include "engine/blocks/GateBlock.hpp"
#include "engine/blocks/HumEliminatorBlock.hpp"
#include "engine/blocks/InstrumentBlocks.hpp"
#include "engine/blocks/SamplerBlock.hpp"
#include "engine/blocks/IrBlock.hpp"
#include "engine/blocks/LaserWhammyBlock.hpp"
#include "engine/blocks/LooperBlock.hpp"
#include "engine/blocks/MidiOutBlock.hpp"
#include "engine/blocks/ModSweeperBlock.hpp"
#include "engine/blocks/MoreSynthBlocks.hpp"
#include "engine/blocks/NamBlock.hpp"
#include "engine/blocks/OctaveBlock.hpp"
#include "engine/blocks/PhaserBlock.hpp"
#include "engine/blocks/OrganBlock.hpp"
#include "engine/blocks/PitchBlocks.hpp"
#include "engine/blocks/PlayedBlocks.hpp"
#include "engine/blocks/ResonatorBlocks.hpp"
#include "engine/blocks/ReverbBlock.hpp"
#include "engine/blocks/RetuneBlock.hpp"
#include "engine/blocks/ReverseReverbBlock.hpp"
#include "engine/blocks/RhythmBlocks.hpp"
#include "engine/blocks/RingModBlock.hpp"
#include "engine/blocks/RotaryBlock.hpp"
#include "engine/blocks/SpringReverbBlock.hpp"
#include "engine/blocks/SynthBlock.hpp"
#include "engine/blocks/SynthBlocks.hpp"
#include "engine/blocks/TalkBoxBlock.hpp"
#include "engine/blocks/TextureBlocks.hpp"
#include "engine/blocks/TimeFxBlocks.hpp"
#include "engine/blocks/TremoloBlock.hpp"
#include "engine/blocks/VolumeBlocks.hpp"
#include "engine/blocks/WahBlocks.hpp"
#include "engine/blocks/WarbleBlock.hpp"

namespace lunarrig {

const char* categoryName(Category category)
{
    switch (category)
    {
    case Category::Nam:             return "NAM";
    case Category::Ir:              return "IR";
    case Category::Di:              return "DI";
    case Category::Distortion:      return "Distortion";
    case Category::Dynamics:        return "Dynamics";
    case Category::Eq:              return "EQ";
    case Category::Modulation:      return "Modulation";
    case Category::Reverb:          return "Reverb";
    case Category::Delay:           return "Delay";
    case Category::Pitch:           return "Pitch";
    case Category::Synth:           return "Synth";
    case Category::Filter:          return "Filter";
    case Category::Wah:             return "Wah";
    }
    return "";
}

BlockRegistry::BlockRegistry(std::vector<const BlockDescriptor*> types)
    : fTypes(std::move(types))
{
}

const BlockRegistry& BlockRegistry::builtin()
{
    // One line per block type, in Add Block dialog order within each category
    static const BlockRegistry registry({
        &kNamBlockDescriptor,
        &kIrBlockDescriptor,
        &kStudioDiBlockDescriptor,
        &kValveDiBlockDescriptor,
        &kOptoDiBlockDescriptor,
        &kHiFiPreampBlockDescriptor,
        &kTubePreampBlockDescriptor,
        &kBritishPreampBlockDescriptor,
        &kDriverDiBlockDescriptor,
        &kDualDriveBlockDescriptor,
        &kModernDriveBlockDescriptor,
        &kCrossoverDriveBlockDescriptor,
        &kBoostBlockDescriptor,
        &kOverdriveBlockDescriptor,
        &kDistortionBlockDescriptor,
        &kChainsawBlockDescriptor,
        &kFuzzBlockDescriptor,
        &kBenderBlockDescriptor,
        &kGatedFuzzBlockDescriptor,
        &kEnvDriveBlockDescriptor,
        &kBitcrusherBlockDescriptor,
        &kJawariBlockDescriptor,
        &kCompressorBlockDescriptor,
        &kDiodeBridgeBlockDescriptor,
        &kConsoleCompBlockDescriptor,
        &kOptoLevelerBlockDescriptor,
        &kOptoStompBlockDescriptor,
        &kFetLimiterBlockDescriptor,
        &kSquashCompBlockDescriptor,
        &kMultiCompBlockDescriptor,
        &kGateBlockDescriptor,
        &kHumEliminatorBlockDescriptor,
        &kVolumeBlockDescriptor,
        &kSwellBlockDescriptor,
        &kKillSwitchBlockDescriptor,
        &kGraphicEqBlockDescriptor,
        &kGraphicEq10BlockDescriptor,
        &kGraphicEq15BlockDescriptor,
        &kParametricEqBlockDescriptor,
        &kEnhancerBlockDescriptor,
        &kPickupSwapBlockDescriptor,
        &kAcousticBlockDescriptor,
        &kChorusBlockDescriptor,
        &kFlangerBlockDescriptor,
        &kPhaserBlockDescriptor,
        &kBarberPoleBlockDescriptor,
        &kModSweeperBlockDescriptor,
        &kTremoloBlockDescriptor,
        &kRotaryBlockDescriptor,
        &kDoublerBlockDescriptor,
        &kRingModBlockDescriptor,
        &kWarbleBlockDescriptor,
        &kSlicerBlockDescriptor,
        &kSwarmBlockDescriptor,
        &kChaosModBlockDescriptor,
        &kReverbBlockDescriptor,
        &kSpringReverbBlockDescriptor,
        &kShimmerBlockDescriptor,
        &kFreezeBlockDescriptor,
        &kBloomReverbBlockDescriptor,
        &kGatedReverbBlockDescriptor,
        &kReverseReverbBlockDescriptor,
        &kSympatheticBlockDescriptor,
        &kDelayBlockDescriptor,
        &kDoppelgangerBlockDescriptor,
        &kTapeEchoBlockDescriptor,
        &kAnalogDelayBlockDescriptor,
        &kDuckingDelayBlockDescriptor,
        &kReverseDelayBlockDescriptor,
        &kPitchDelayBlockDescriptor,
        &kBeatRepeatBlockDescriptor,
        &kGrainCloudBlockDescriptor,
        &kTapeStopBlockDescriptor,
        &kBounceDelayBlockDescriptor,
        &kPatternDelayBlockDescriptor,
        &kLooperBlockDescriptor,
        &kOctaveBlockDescriptor,
        &kPolyOctaveBlockDescriptor,
        &kPitchShifterBlockDescriptor,
        &kWhammyBlockDescriptor,
        &kLaserWhammyBlockDescriptor,
        &kHarmonizerBlockDescriptor,
        &kStrumBlockDescriptor,
        &kHardTuneBlockDescriptor,
        &kDetuneBlockDescriptor,
        &kRetuneBlockDescriptor,
        &kFeedbackBlockDescriptor,
        &kArpeggiatorBlockDescriptor,
        &kOrganBlockDescriptor,
        &kSynthBlockDescriptor,
        &kSuperSawBlockDescriptor,
        &kFmSynthBlockDescriptor,
        &kFoldSynthBlockDescriptor,
        &kAcidSynthBlockDescriptor,
        &kStringSynthBlockDescriptor,
        &kChipSynthBlockDescriptor,
        &kThereminBlockDescriptor,
        &kSyncLeadBlockDescriptor,
        &kPdSynthBlockDescriptor,
        &kWavetableBlockDescriptor,
        &kSubBassBlockDescriptor,
        &kLaserBlockDescriptor,
        &kDroneBlockDescriptor,
        &kHarmonicPainterBlockDescriptor,
        &kBassBlockDescriptor,
        &kTrumpetBlockDescriptor,
        &kSaxophoneBlockDescriptor,
        &kViolinBlockDescriptor,
        &kPianoBlockDescriptor,
        &kHarmonicaBlockDescriptor,
        &kXylophoneBlockDescriptor,
        &kBanjoBlockDescriptor,
        &kFartBlockDescriptor,
        &kSamplerBlockDescriptor,
        &kMidiOutBlockDescriptor,
        &kFilterBlockDescriptor,
        &kRobotFilterBlockDescriptor,
        &kWahBlockDescriptor,
        &kAutoWahBlockDescriptor,
        &kTalkBoxBlockDescriptor,
    });
    return registry;
}

const BlockDescriptor* BlockRegistry::find(std::string_view typeId) const
{
    for (const BlockDescriptor* type : fTypes)
    {
        if (typeId == type->typeId)
            return type;
    }
    return nullptr;
}

const BlockDescriptor& globalPedalType(int pedal)
{
    return pedal == kRetunePedal ? kRetuneBlockDescriptor : kHumEliminatorBlockDescriptor;
}

int globalPedalOf(const BlockDescriptor* type)
{
    for (int pedal = 0; pedal < kPedalCount; ++pedal)
        if (type == &globalPedalType(pedal))
            return pedal;
    return -1;
}

} // namespace lunarrig
