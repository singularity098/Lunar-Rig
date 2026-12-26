// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "DistrhoPlugin.hpp"
#include "DistrhoPluginUtils.hpp"

#include "engine/Engine.hpp"
#include "engine/BlockRegistry.hpp"
#include "engine/blocks/HumEliminatorBlock.hpp"
#include "state/AudioFile.hpp"
#include "state/ChainExchange.hpp"
#include "state/ChainMigration.hpp"
#include "state/HumProfiles.hpp"
#include "state/Library.hpp"
#include "state/Paths.hpp"
#include "state/Preset.hpp"
#include "state/Settings.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <thread>

START_NAMESPACE_DISTRHO

using namespace lunarrig;

// Plugin state keys
static constexpr const char* kStateChain = "chain";

enum StateIndex : uint32_t {
    kStateIndexChain,
    kStateCount
};

class LunarRigPlugin : public Plugin
{
public:
    LunarRigPlugin()
        : Plugin(kParamCount, 0, kStateCount)
    {
        fEngine.prepare(getSampleRate(), getBufferSize());

        std::random_device random;
        fInstanceId = 1 + random() % kMaxExchangeValue;
        fEngine.setParameter(kParamInstanceId, static_cast<float>(fInstanceId));
        followSettings(); // before the host switches anything on: the Hum Eliminator's default profile
        fExchangeThread = std::thread([this] { watchExchange(); });
        fTunerThread = std::thread([this] { runTuner(); });
    }

    ~LunarRigPlugin() override
    {
        fStopExchange = true;
        if (fExchangeThread.joinable())
            fExchangeThread.join();
        if (fTunerThread.joinable())
            fTunerThread.join();
        removeChainExchange(fInstanceId);
    }

protected:
    const char* getLabel() const override { return "Lunar Rig"; }
    const char* getDescription() const override { return "Neural Amp Modeler guitar rig"; }
    const char* getMaker() const override { return DISTRHO_PLUGIN_BRAND; }
    const char* getHomePage() const override { return DISTRHO_PLUGIN_URI; }
    const char* getLicense() const override { return "MIT"; }
    uint32_t getVersion() const override
    {
        return d_version(LUNAR_RIG_VERSION_MAJOR, LUNAR_RIG_VERSION_MINOR, LUNAR_RIG_VERSION_PATCH);
    }

    void initAudioPort(const bool input, const uint32_t index, AudioPort& port) override
    {
        port.groupId = kPortGroupStereo;
        Plugin::initAudioPort(input, index, port);
    }

    void initParameter(const uint32_t index, Parameter& parameter) override
    {
        if (!isSlotParam(index))
        {
            const GlobalParamSpec& spec = globalParamSpec(index);
            parameter.name = spec.name;
            parameter.symbol = spec.symbol;
            parameter.unit = spec.unit;
            parameter.ranges.min = spec.min;
            parameter.ranges.max = spec.max;
            parameter.ranges.def = spec.def;
            parameter.hints = (spec.flags & kParamFlagOutput) ? kParameterIsOutput : kParameterIsAutomatable;
            if (spec.flags & kParamFlagToggle)
                parameter.hints |= kParameterIsBoolean | kParameterIsInteger;
            if (spec.flags & kParamFlagInteger)
                parameter.hints |= kParameterIsInteger;
            if (spec.flags & kParamFlagHidden)
                parameter.hints = (parameter.hints & ~kParameterIsAutomatable) | kParameterIsHidden;
            if (index == kParamBypass)
                parameter.designation = kParameterDesignationBypass;
            return;
        }

        // Slot parameters: generic names, because the block in a slot changes (docs/Architecture.md 4.3)
        const uint32_t offset = index - kSlotParamBase;
        const int slot = static_cast<int>(offset / kSlotParamCount);
        const int param = static_cast<int>(offset % kSlotParamCount);
        char name[32];
        char symbol[32];
        if (param == 0)
        {
            std::snprintf(name, sizeof(name), "Slot %02d Bypass", slot + 1);
            std::snprintf(symbol, sizeof(symbol), "s%02d_bypass", slot + 1);
            parameter.hints = kParameterIsAutomatable | kParameterIsBoolean | kParameterIsInteger;
        }
        else
        {
            std::snprintf(name, sizeof(name), "Slot %02d P%d", slot + 1, param);
            std::snprintf(symbol, sizeof(symbol), "s%02d_p%d", slot + 1, param);
            parameter.hints = kParameterIsAutomatable;
        }
        parameter.name = name;
        parameter.symbol = symbol;
        parameter.ranges.min = 0.0f;
        parameter.ranges.max = 1.0f;
        parameter.ranges.def = 0.0f;
    }

    void initState(const uint32_t index, State& state) override
    {
        switch (index)
        {
        case kStateIndexChain:
            state.key = kStateChain;
            state.defaultValue = "";
            // Not DSP-only: the UI edits the chain and needs it back when it opens
            state.hints = 0;
            break;
        }
    }

    float getParameterValue(const uint32_t index) const override
    {
        return fEngine.getParameter(index);
    }

    void setParameterValue(const uint32_t index, const float value) override
    {
        if (index == kParamInstanceId || index == kParamMidiLastCc || index == kParamMidiCcCount
            || index == kParamMidiLastValue || index == kParamMidiLastProgram || index == kParamMidiProgramCount
            || index == kParamMidiProgramValue || index == kParamPresetProgram)
            return; // outputs, owned by the plugin
        fEngine.setParameter(index, value);
    }

    void setState(const char* const key, const char* const value) override
    {
        if (std::strcmp(key, kStateChain) == 0)
            applyChain(value);
    }

    String getState(const char* const key) const override
    {
        if (std::strcmp(key, kStateChain) != 0)
            return String();
        std::string json;
        {
            const std::lock_guard<std::mutex> lock(fChainMutex);
            json = fChainJson;
        }
        return String(withLiveLatches(json).c_str());
    }

    // Hosts may call this on any thread, and DPF already counts the plugin as active while it runs, so the audio
    // thread can call run() meanwhile (DPF's VST3 process() also activates the plugin itself). The two never
    // overlap: this waits for a run() in progress, and run() outputs silence while this prepares.
    void activate() override
    {
        const std::lock_guard<std::mutex> lock(fActivateMutex);
        fPreparing.store(true);
        while (fRunning.load())
            std::this_thread::yield();
        fEngine.prepare(getSampleRate(), getBufferSize());
        fPreparing.store(false);
    }

    void run(const float** const inputs, float** const outputs, const uint32_t frames,
             const MidiEvent* const midiEvents, const uint32_t midiEventCount) override
    {
        // the handshake with activate(): announce the run, then check (both sequentially consistent, so one of the
        // two always sees the other)
        fRunning.store(true);
        if (fPreparing.load())
        {
            fRunning.store(false);
            for (int ch = 0; ch < 2; ++ch)
                std::memset(outputs[ch], 0, sizeof(float) * frames);
            return;
        }
        runEngine(inputs, outputs, frames, midiEvents, midiEventCount);
        fRunning.store(false);
    }

private:
    void runEngine(const float** const inputs, float** const outputs, const uint32_t frames,
                   const MidiEvent* const midiEvents, const uint32_t midiEventCount)
    {
        // MIDI CCs and Program Changes (learn and mapped controls), applied at the start of the buffer
        for (uint32_t i = 0; i < midiEventCount; ++i)
        {
            const MidiEvent& event = midiEvents[i];
            const uint8_t status = event.data[0] & 0xf0;
            if (event.size == 3 && status == 0xb0)
            {
                const Engine::CcResult result = fEngine.midiCc(event.data[0] & 0x0f, event.data[1], event.data[2]);
                if (result.param >= 0)
                    requestParameterValueChange(static_cast<uint32_t>(result.param), result.value);
            }
            else if (event.size >= 2 && status == 0xc0)
            {
                const Engine::ProgramResult result = fEngine.midiProgram(event.data[0] & 0x0f, event.data[1] & 0x7f);
                if (result.param >= 0)
                    requestParameterValueChange(static_cast<uint32_t>(result.param), result.value);
                else if (!result.mapped)
                    fPendingProgram.store(event.data[1] & 0x7f, std::memory_order_relaxed); // a preset's, maybe
            }
        }

        // The host's transport: tempo for tempo-synced blocks, and the metronome's DAW sync
        const TimePosition& time = getTimePosition();
        if (time.bbt.valid)
            fEngine.setTempo(time.bbt.beatsPerMinute);
        HostPosition position;
        if (time.bbt.valid)
            position = { static_cast<double>(time.bbt.bar), static_cast<double>(time.bbt.beat), time.bbt.tick,
                         time.bbt.ticksPerBeat, time.bbt.beatsPerBar, time.bbt.beatType, time.bbt.beatsPerMinute };
        const Transport transport = hostTransport(position, fHostBeats, time.playing);

        const int64_t start = fEngine.midiTime();
        fEngine.process(inputs, outputs, frames, &transport);

        // the MIDI Out block's notes, at their frames in this buffer
        fEngine.drainMidi(start + frames, [&](const MidiMessage& message) {
            MidiEvent event {};
            event.frame = static_cast<uint32_t>(std::clamp<int64_t>(message.time - start, 0, frames - 1));
            event.size = message.size;
            std::memcpy(event.data, message.data, message.size);
            writeMidiEvent(event);
        });

        // the values a preset loaded for a Program Change set, for the host (requests only work from here)
        if (fNotifyPending.exchange(false, std::memory_order_acquire))
        {
            int sent = 0;
            for (uint32_t index = 0; index < kParamCount; ++index)
            {
                if (!fNotifyHost[index].load(std::memory_order_relaxed))
                    continue;
                if (sent == kMaxNotifyPerRun)
                {
                    fNotifyPending.store(true, std::memory_order_relaxed); // the rest next time
                    break;
                }
                fNotifyHost[index].store(false, std::memory_order_relaxed);
                requestParameterValueChange(index, fEngine.getParameter(index));
                ++sent;
            }
        }

        const uint32_t latency = fEngine.latency();
        if (latency != fReportedLatency)
        {
            fReportedLatency = latency;
            setLatency(latency);
        }
    }

    // Non-RT. Builds the chain and keeps its JSON for getState() and the exchange file. One at a time: the host's
    // thread (setState()) and the exchange thread both come here.
    void applyChain(const char* const json)
    {
        const std::lock_guard<std::mutex> applying(fApplyMutex);
        // An edit of the UI's still waiting in its file was of the chain before this one. (Where this is the UI's own
        // state message and a newer edit waits, that one's message is on its way too.)
        if (applyChainNow(json))
            discardChainEdit(fInstanceId);
    }

    // The exchange thread: the UI's edit in the exchange file, if there's one. False if it has to try again.
    bool applyChainEdit()
    {
        const std::lock_guard<std::mutex> applying(fApplyMutex);
        bool busy = false;
        const std::optional<std::string> json = takeChainEdit(fInstanceId, busy);
        if (json)
        {
            applyChainNow(json->c_str());
            finishChainEdit(fInstanceId);
        }
        return !busy;
    }

    // False if it's no valid chain (the one before plays on)
    bool applyChainNow(const char* const json)
    {
        // Settings > Parallel processing (the UI resends the chain when it changes)
        const bool parallel = Settings::load().parallel;
        {
            // the same chain often arrives twice (state message and exchange file)
            const std::lock_guard<std::mutex> lock(fChainMutex);
            if (fChainJson == json && fParallel == parallel)
                return true;
        }
        fEngine.setParallelProcessing(parallel);
        std::string error;
        std::optional<ChainState> chain = ChainState::fromJson(json, &error);
        // a project's Poly Chips (removed) are Chip Synths in Poly now: the host gets their controls
        std::string converted;
        if (chain)
        {
            const std::vector<int> slots = retirePolyChips(*chain);
            for (const BlockState& block : chain->blocks)
            {
                if (std::find(slots.begin(), slots.end(), block.slot) == slots.end())
                    continue;
                for (int p = 0; p < kParamsPerSlot; ++p)
                    setLoadedValue(slotParam(block.slot, p), block.params[static_cast<size_t>(p)]);
            }
            // and its Capo blocks (removed) give Retune their shift, and its Hum Eliminator blocks give the global one
            // their settings and hum
            const std::optional<CapoSettings> capo = retireCapos(*chain);
            if (capo)
                for (const HostValue& value : retuneValues(*capo))
                    setLoadedValue(value.param, value.value);
            const std::optional<RetiredPedal> hum = retireHumEliminators(*chain);
            if (hum)
            {
                for (const HostValue& value : hum->values)
                    setLoadedValue(value.param, value.value);
                chain->pedals[kHumPedal] = hum->config;
            }
            const bool drums = retireDrumTriggers(*chain);
            if (!slots.empty() || capo || hum || drums)
            {
                converted = chain->toJson();
                fNotifyPending.store(true, std::memory_order_release);
            }
        }
        if (!chain || !fEngine.setChain(*chain, &error))
        {
            d_stderr2("Lunar Rig: ignoring invalid chain state: %s", error.c_str());
            return false;
        }
        const std::string kept = converted.empty() ? std::string(json) : converted;
        {
            const std::lock_guard<std::mutex> lock(fChainMutex);
            fChainJson = kept;
            fParallel = parallel;
        }
        writeChainExchange(fInstanceId, kept);
        return true;
    }

    // Non-RT. The chain with the footswitches latched now, which only the blocks know (Block::latched()), and what
    // they have learnt (Block::learnt()), so a saved project keeps them
    std::string withLiveLatches(const std::string& json) const
    {
        if (json.empty())
            return json;
        std::optional<ChainState> chain = ChainState::fromJson(json);
        if (!chain)
            return json;
        chain->restoreLatches = false;
        for (BlockState& block : chain->blocks)
        {
            if (block.slot < 0 || block.slot >= kMaxBlocks)
                continue;
            block.latched = static_cast<uint32_t>(fEngine.getParameter(slotLatchParam(block.slot)));
            // and what blocks have learnt (the Hum Eliminator's hum), which only they know too
            if (nlohmann::json learnt = fEngine.learntOf(block.slot); !learnt.is_null() && block.config.is_object())
                block.config[kLearntKey] = std::move(learnt);
        }
        // the global pedals' too
        for (int pedal = 0; pedal < kPedalCount; ++pedal)
        {
            if (nlohmann::json learnt = fEngine.learntOf(pedalSlot(pedal)); !learnt.is_null())
            {
                nlohmann::json& config = chain->pedals[static_cast<size_t>(pedal)];
                if (!config.is_object())
                    config = nlohmann::json::object();
                config[kLearntKey] = std::move(learnt);
                // its default profile, taken when it was switched on: under its name
                if (const std::string name = pedal == kHumPedal ? heldHumDefault() : std::string(); !name.empty())
                    config[kProfileKey] = name;
            }
        }
        return chain->toJson();
    }

    // Non-RT. Builds the current chain again with fresh blocks, after one broke (Engine::takeChainFault())
    void rebuildChain()
    {
        const std::lock_guard<std::mutex> applying(fApplyMutex);
        std::string json;
        {
            const std::lock_guard<std::mutex> lock(fChainMutex);
            json = fChainJson;
        }
        if (json.empty())
            return;
        d_stderr2("Lunar Rig: a block's output went NaN; rebuilding the chain");
        // what the blocks have learnt and latched, before they're forgotten: the Hum Eliminator's hum went with them
        const std::string kept = withLiveLatches(json);
        fEngine.forgetBlocks();
        if (const std::optional<ChainState> chain = ChainState::fromJson(kept))
            fEngine.setChain(*chain);
        // the broken blocks play until the new ones swap in: their reports are old news
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        fEngine.takeChainFault();
    }

    // Non-RT. Sets a parameter for a preset being loaded, and has run() tell the host
    void setLoadedValue(uint32_t index, float value)
    {
        fEngine.setParameter(index, value);
        fNotifyHost[index].store(true, std::memory_order_relaxed);
    }

    // Non-RT (the exchange thread). A Program Change no MIDI mapping took: loads the preset assigned to it
    // (Settings::programPresets), the way the UI opens one, so a footswitch changes presets with the window closed.
    // An open UI sees Preset Program change and takes the chain from the exchange file.
    void loadProgramPreset(int program)
    {
        const Settings settings = Settings::load();
        const auto assigned = settings.programPresets.find(program);
        if (assigned == settings.programPresets.end())
            return;
        const std::string& path = assigned->second;

        // a file that moved is found by its content, as the UI does, in the libraries' last scans
        LibraryIndex nam, ir;
        nam.load(LibraryIndex::defaultPath(LibraryKind::Nam));
        ir.load(LibraryIndex::defaultPath(LibraryKind::Ir));
        std::string error;
        std::optional<LoadedPreset> loaded = loadPresetFile(path, [&](const std::string& hash) {
            for (const LibraryIndex* index : { &nam, &ir })
            {
                if (const LibraryEntry* entry = index->findByHash(hash); entry && libraryFileExists(entry->path))
                    return entry->path;
            }
            return std::string();
        }, &error);
        std::optional<CapoSettings> capo;
        std::optional<RetiredPedal> hum;
        if (loaded)
        {
            retirePolyChips(loaded->preset.chain);
            retireDrumTriggers(loaded->preset.chain);
            capo = retireCapos(loaded->preset.chain); // a preset from before the global capo, with a Capo block
            hum = retireHumEliminators(loaded->preset.chain); // ... or before the global Hum Eliminator, with one
        }
        if (!loaded || !loaded->preset.chain.validate(BlockRegistry::builtin(), &error))
        {
            d_stderr2("Lunar Rig: couldn't load the preset for program %d: %s", program, error.c_str());
            return;
        }
        if (capo)
            for (const HostValue& value : retuneValues(*capo))
                setLoadedValue(value.param, value.value);

        ChainState chain = std::move(loaded->preset.chain);
        // the global pedals stay as they are (a preset never has them), with what they have learnt; one from an old
        // preset's Hum Eliminator block takes its place
        {
            std::string json;
            {
                const std::lock_guard<std::mutex> lock(fChainMutex);
                json = fChainJson;
            }
            if (const std::optional<ChainState> current = ChainState::fromJson(withLiveLatches(json)))
                chain.pedals = current->pedals;
        }
        if (hum)
        {
            for (const HostValue& value : hum->values)
                setLoadedValue(value.param, value.value);
            chain.pedals[kHumPedal] = hum->config;
        }
        retireLoopers(chain); // a preset's Looper block: the global looper keeps its own settings
        migrateBlocks(chain);
        for (uint32_t index : presetGlobalParams())
        {
            // values a preset doesn't have go back to their defaults
            const GlobalParamSpec& spec = globalParamSpec(index);
            const auto it = loaded->preset.globals.find(spec.symbol);
            setLoadedValue(index, it != loaded->preset.globals.end() ? it->second : spec.def);
        }
        for (const BlockState& block : chain.blocks)
        {
            setLoadedValue(slotBypassParam(block.slot), block.bypass ? 1.0f : 0.0f);
            for (int p = 0; p < kParamsPerSlot; ++p)
                setLoadedValue(slotParam(block.slot, p), block.params[static_cast<size_t>(p)]);
        }
        fNotifyPending.store(true, std::memory_order_release);
        chain.restoreLatches = true;
        applyChain(chain.toJson().c_str());

        fPresetLoads = (fPresetLoads + 1) % (kMaxExchangeValue / 128);
        fEngine.setParameter(kParamPresetProgram, static_cast<float>(fPresetLoads * 128 + static_cast<uint32_t>(program)));
    }

    // Non-RT. What of the settings the engine follows: Settings > Normalized levels, and the Hum Eliminator's default
    // profile. The files are shared by every instance, so this follows changes made in any of them, with this one's
    // window closed too.
    void followSettings()
    {
        std::error_code error;
        const auto time = std::filesystem::last_write_time(Settings::defaultPath(), error);
        if (!fSettingsRead || (!error && time != fSettingsTime))
        {
            fSettingsRead = true;
            fSettingsTime = error ? std::filesystem::file_time_type {} : time;
            const Settings settings = Settings::load();
            fEngine.setNormalizeLevels({ settings.namLevel, settings.irLevel });
            fHumDefaultName = settings.defaultHumProfile;
        }

        // the default profile: another one, or its file saved again
        std::filesystem::file_time_type fileTime {};
        if (const std::optional<std::filesystem::path> file = humProfilePath(humProfilesDir(), fHumDefaultName))
        {
            fileTime = std::filesystem::last_write_time(*file, error);
            if (error)
                fileTime = {}; // (deleted: there's no default, until it's back)
        }
        if (fHumDefaultName == fHumDefaultGiven && fileTime == fHumDefaultTime)
            return;
        fHumDefaultGiven = fHumDefaultName;
        fHumDefaultTime = fileTime;
        const std::optional<nlohmann::json> learnt = readHumProfile(humProfilesDir(), fHumDefaultName);
        fEngine.setHumDefault(learnt ? *learnt : nlohmann::json(nullptr), learnt ? humProfileId(fHumDefaultName) : 0);
    }

    // The default profile's name while the Hum Eliminator holds it, else ""
    std::string heldHumDefault() const
    {
        return humProfileWithId(humProfilesDir(), static_cast<int>(fEngine.getParameter(kParamHumDefault)));
    }

    // Non-RT. The Hum Eliminator took its default profile: its Mains and Learning (Hold) controls follow, as when a
    // profile is loaded by hand. (The UI does this too, for LV2 hosts, which take no values from the plugin.)
    void followHumDefault()
    {
        const int held = static_cast<int>(fEngine.getParameter(kParamHumDefault));
        if (held == std::exchange(fHumDefaultHeld, held) || held == 0)
            return;
        const std::optional<nlohmann::json> learnt = readHumProfile(humProfilesDir(), heldHumDefault());
        if (!learnt)
            return;
        const int slot = pedalSlot(kHumPedal);
        const double mains = humProfileMains(*learnt);
        const HostValue values[] = { { slotParam(slot, kHumParamMains), mains == 50.0 ? 1.0f : 0.0f },
                                     { slotParam(slot, kHumParamLearning), 1.0f } };
        for (const HostValue& value : values)
            if (fEngine.getParameter(value.param) != value.value)
            {
                setLoadedValue(value.param, value.value);
                fNotifyPending.store(true, std::memory_order_release);
            }
    }

    // Picks up chains the UI sent through the exchange file (see state/ChainExchange.hpp), and rebuilds the chain
    // when a block broke
    void watchExchange()
    {
        uint32_t seenRevision = 0;
        uint32_t seenExport = 0;
        uint32_t seenLearntExport = 0;
        auto lastRebuild = std::chrono::steady_clock::now() - std::chrono::seconds(10);
        auto settingsCheckedAt = lastRebuild;
        while (!fStopExchange)
        {
            if (const auto checked = std::chrono::steady_clock::now(); checked - settingsCheckedAt >= std::chrono::seconds(1))
            {
                settingsCheckedAt = checked;
                followSettings();
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
            followHumDefault();
            // the looper's memory, the first time it's wanted (not reserved in instances that never use it)
            fEngine.serviceLooper();
            // the UI asks to save the loop: it goes to a file the UI then encodes as the user chose
            const auto exportRequest = static_cast<uint32_t>(fEngine.getParameter(kParamLooperExport));
            if (exportRequest != seenExport)
            {
                seenExport = exportRequest;
                const std::string wav = fEngine.looperWav();
                std::error_code error;
                std::filesystem::create_directories(cacheDir(), error);
                const bool ok = !wav.empty() && writeFileAtomic(looperExportFile(fInstanceId), wav);
                fEngine.setParameter(kParamLooperExported, static_cast<float>(exportRequest * 2 + (ok ? 1 : 0)));
            }
            // the UI saves a Hum Eliminator profile: what the block has learnt goes to a file the UI then keeps
            const auto learntRequest = static_cast<uint32_t>(fEngine.getParameter(kParamLearntExport));
            if (learntRequest != seenLearntExport)
            {
                seenLearntExport = learntRequest;
                const nlohmann::json learnt = fEngine.learntOf(static_cast<int>(learntRequest % kLearntExportSlots));
                std::error_code error;
                std::filesystem::create_directories(cacheDir(), error);
                const bool ok = learnt.is_object() && writeFileAtomic(learntExportFile(fInstanceId), dumpJson(learnt));
                fEngine.setParameter(kParamLearntExported, static_cast<float>(learntRequest / kLearntExportSlots * 2 + (ok ? 1 : 0)));
            }
            // a footswitch's Program Change for a preset
            if (const int program = fPendingProgram.exchange(-1, std::memory_order_relaxed); program >= 0)
                loadProgramPreset(program);
            // at most once a second, in case a block keeps breaking
            const auto now = std::chrono::steady_clock::now();
            if (now - lastRebuild >= std::chrono::seconds(1) && fEngine.takeChainFault())
            {
                lastRebuild = now;
                rebuildChain();
            }
            const auto revision = static_cast<uint32_t>(fEngine.getParameter(kParamChainRevision));
            if (revision == seenRevision)
                continue;
            if (applyChainEdit())
                seenRevision = revision;
        }
    }

    // The tuner's pitch analysis, off the audio thread (docs/Architecture.md 4.9)
    void runTuner()
    {
        while (!fStopExchange)
        {
            const bool on = fEngine.getParameter(kParamTuner) >= 0.5f;
            if (on || fEngine.getParameter(kParamTunerFrequency) != 0.0f)
                fEngine.analyzeTuner();
            std::this_thread::sleep_for(std::chrono::milliseconds(on ? 10 : 50));
        }
    }

    Engine fEngine;
    uint32_t fReportedLatency = 0;
    std::mutex fActivateMutex;               // activate() calls from two threads at once
    std::atomic<bool> fPreparing { false };  // activate() is preparing the engine
    std::atomic<bool> fRunning { false };    // run() is processing

    // what the host's positions count (each format its own; the engine is shared by all of them)
    const HostBeats fHostBeats = std::strcmp(getPluginFormatName(), "AudioUnit") == 0 ? HostBeats::Quarters
        : std::strcmp(getPluginFormatName(), "LV2") == 0                               ? HostBeats::SignatureTempoAsGiven
                                                                                       : HostBeats::Signature;

    uint32_t fInstanceId = 0;
    std::mutex fApplyMutex; // a chain is being built (held long; fChainMutex only for a moment)
    mutable std::mutex fChainMutex;
    std::string fChainJson;
    bool fParallel = true; // the setting the current chain was built with
    std::atomic<bool> fStopExchange { false }; // stops both threads
    std::thread fExchangeThread;
    std::thread fTunerThread;

    std::atomic<int> fPendingProgram { -1 }; // a Program Change for the exchange thread (a preset's), -1 for none
    uint32_t fPresetLoads = 0;               // presets loaded for Program Changes (exchange thread)
    // the parameters a preset loaded for a Program Change set, for run() to tell the host about
    static constexpr int kMaxNotifyPerRun = 64; // hosts' queues of parameter changes are finite
    std::array<std::atomic<bool>, kParamCount> fNotifyHost {};
    std::atomic<bool> fNotifyPending { false };

    // followSettings() and followHumDefault() (the exchange thread's, but for the constructor's first look)
    bool fSettingsRead = false;
    std::filesystem::file_time_type fSettingsTime {};
    std::string fHumDefaultName, fHumDefaultGiven; // the setting's, and the one the engine has
    std::filesystem::file_time_type fHumDefaultTime {}; // when the engine's was written
    int fHumDefaultHeld = 0; // kParamHumDefault, as last seen

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LunarRigPlugin)
};

Plugin* createPlugin()
{
    return new LunarRigPlugin();
}

END_NAMESPACE_DISTRHO
