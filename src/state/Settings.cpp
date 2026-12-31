// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "state/Settings.hpp"

#include "engine/blocks/NoteThreshold.hpp"
#include "state/ChainState.hpp" // jsonFloat()
#include "state/Paths.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>

namespace lunarrig {

using nlohmann::json;

// Stored as [{ "program": n, "path": "..." }], since JSON object keys are strings
static json programPresetsJson(const std::map<int, std::string>& programs)
{
    json list = json::array();
    for (const auto& [program, path] : programs)
        list.push_back({ { "program", program }, { "path", path } });
    return list;
}

std::string Settings::toJson() const
{
    json root {
        { "version", kVersion },
        { "namDir", namDir },
        { "irDir", irDir },
        { "a2Lite", a2Lite },
        { "normalize", normalize },
        { "namLevel", namLevel },
        { "irLevel", irLevel },
        { "parallel", parallel },
        { "theme", theme },
        { "themeBase", themeBase },
        { "instrument", instrument },
        { "tunings", tunings },
        { "favorites", favorites },
        { "embedFiles", embedFiles },
        { "defaultPreset", defaultPreset },
        { "defaultHumProfile", defaultHumProfile },
        { "recentPresets", recentPresets },
        { "updateChannel", updateChannel },
        { "touchMode", touchMode },
        { "tone3000", tone3000 },
        { "tourSeen", tourSeen },
        { "dismissedBuild", dismissedBuild },
        { "cabImages", cabImages },
        { "pedalImages", pedalImages },
        { "ampImages", ampImages },
        { "ampColours", ampColours },
        { "blockDefaults", blockDefaults },
        { "programPresets", programPresetsJson(programPresets) },
    };
    if (updateCheck)
        root["updateCheck"] = *updateCheck;
    return dumpJson(root, 2);
}

namespace {

// The built-in models were Magnetar 3844 until 2026-12-25, which is in the files, so their content hashes changed with
// their name: what the user picked for them follows
void followRenamedModels(Settings& settings)
{
    constexpr std::pair<const char*, const char*> kHashes[] = {
        { "8bd0655b27c5c2102e2b1a3e36814958", "a0ba2cd458e2047a77e568979e834ea7" }, // Magnetar 5420 Combo Green I
        { "2597caaaae90bf1363cbc4e75cbc35c1", "e9673bf921d8fb348b0743961ab16aa7" }, // Magnetar 5420 Combo Green II
        { "c5236633ec7a092d640e1837e867d1c9", "021a8a3be523f543d591f0110ebe7288" }, // Magnetar 5420 Combo Green III
        { "aa33592681ed5de52cde720abcd51fe7", "590dc4622a99b9f53395b073a7583d2b" }, // Magnetar 5420 Combo Red I
        { "d5a1325522373d75847e6c49d395a5dd", "dd629ce5b33e2efedf86ef0da74dded2" }, // Magnetar 5420 Combo Red II
        { "f6dabe5fa6f422e8f351c9b936961c78", "fc1af35e4badd1106bbe177b66638c20" }, // Magnetar 5420 Combo Red III
    };
    for (const auto& [before, now] : kHashes)
        if (settings.favorites.erase(before) != 0)
            settings.favorites.insert(now);
    for (auto* picks : { &settings.ampImages, &settings.ampColours })
        if (auto pick = picks->extract("magnetar3844"); !pick.empty())
        {
            pick.key() = "magnetar5420"; // ampKeyOf()
            picks->insert(std::move(pick));
        }
}

// Before version 2 the Threshold's steps began at E2: the user's own defaults keep their note
void lowerThresholds(Settings& settings)
{
    for (const char* type : { "autowah", "talkbox", "laserwhammy" }) // (not the compressors', in dB)
        if (const auto controls = settings.blockDefaults.find(type); controls != settings.blockDefaults.end())
            if (const auto step = controls->second.find(kThresholdSpec.name); step != controls->second.end())
                step->second = static_cast<float>(thresholdStepNow(
                    static_cast<int>(std::lround(std::clamp(step->second, 0.0f, static_cast<float>(kThresholdOldSteps))))));
}

} // namespace

Settings Settings::fromJson(std::string_view text)
{
    Settings settings;
    try
    {
        const json root = parseJson(text);
        if (!root.is_object())
            return settings;
        auto get = [&root](const char* key, auto& value) {
            const auto it = root.find(key);
            if (it == root.end())
                return;
            try
            {
                using T = std::remove_reference_t<decltype(value)>;
                if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool>)
                    value = jsonInt<T>(*it);
                else
                    value = it->get<T>();
            }
            catch (const json::exception&)
            {
            }
        };
        get("namDir", settings.namDir);
        get("irDir", settings.irDir);
        get("a2Lite", settings.a2Lite);
        get("normalize", settings.normalize);
        auto getLevel = [&root](const char* key, float& value, float lo, float hi) {
            const auto it = root.find(key);
            if (it == root.end() || !it->is_number())
                return;
            value = std::clamp(jsonFloat(*it), lo, hi);
        };
        getLevel("namLevel", settings.namLevel, kNamLevelMin, kNamLevelMax);
        getLevel("irLevel", settings.irLevel, kIrLevelMin, kIrLevelMax);
        get("parallel", settings.parallel);
        get("theme", settings.theme);
        get("themeBase", settings.themeBase);
        get("instrument", settings.instrument);
        settings.instrument = instrumentNamed(settings.instrument).id;
        if (const auto tunings = root.find("tunings"); tunings != root.end() && tunings->is_object())
        {
            for (const Instrument& instrument : instruments())
            {
                const auto notes = tunings->find(instrument.id);
                if (notes == tunings->end() || !notes->is_array())
                    continue;
                try
                {
                    OpenStrings strings;
                    for (const json& note : *notes)
                        strings.push_back(jsonInt<int>(note));
                    if (validStrings(instrument, strings))
                        settings.tunings[instrument.id] = std::move(strings);
                }
                catch (const json::exception&)
                {
                }
            }
        }
        get("favorites", settings.favorites);
        get("embedFiles", settings.embedFiles);
        get("defaultPreset", settings.defaultPreset);
        get("defaultHumProfile", settings.defaultHumProfile);
        get("recentPresets", settings.recentPresets);
        if (const auto it = root.find("updateCheck"); it != root.end() && it->is_boolean())
            settings.updateCheck = it->get<bool>();
        // before build channels the check was "checkUpdates", always written and on by default: only off was a choice
        else if (const auto old = root.find("checkUpdates"); old != root.end() && old->is_boolean() && !old->get<bool>())
            settings.updateCheck = false;
        get("updateChannel", settings.updateChannel);
        if (settings.updateChannel != "release" && settings.updateChannel != "dev")
            settings.updateChannel.clear();
        get("touchMode", settings.touchMode);
        get("tone3000", settings.tone3000);
        settings.tourSeen = true; // a file without it is from before the tour
        get("tourSeen", settings.tourSeen);
        get("dismissedBuild", settings.dismissedBuild);
        get("cabImages", settings.cabImages);
        get("pedalImages", settings.pedalImages);
        get("ampImages", settings.ampImages);
        get("ampColours", settings.ampColours);
        followRenamedModels(settings);
        if (const auto programs = root.find("programPresets"); programs != root.end() && programs->is_array())
        {
            for (const json& item : *programs)
            {
                try
                {
                    const int program = jsonInt<int>(item.at("program"));
                    const std::string path = item.at("path").get<std::string>();
                    if (program >= 0 && program <= 127 && !path.empty())
                        settings.programPresets[program] = path;
                }
                catch (const json::exception&)
                {
                }
            }
        }
        if (const auto defaults = root.find("blockDefaults"); defaults != root.end())
        {
            try
            {
                std::map<std::string, std::map<std::string, float>> read;
                if (!defaults->is_object())
                    throw json::type_error::create(302, "blockDefaults isn't an object", nullptr);
                for (const auto& [typeId, controls] : defaults->items())
                {
                    if (!controls.is_object())
                        throw json::type_error::create(302, "a block's defaults aren't an object", nullptr);
                    for (const auto& [control, value] : controls.items())
                        read[typeId][control] = jsonFloat(value);
                }
                settings.blockDefaults = std::move(read);
                int version = 1;
                get("version", version);
                if (version < 2)
                    lowerThresholds(settings);
            }
            catch (const json::exception&)
            {
            }
        }
    }
    catch (const json::exception&)
    {
    }
    return settings;
}

void Settings::addRecentPreset(const std::string& path)
{
    std::erase(recentPresets, path);
    recentPresets.insert(recentPresets.begin(), path);
    if (recentPresets.size() > kMaxRecentPresets)
        recentPresets.resize(kMaxRecentPresets);
}

const OpenStrings& Settings::openStrings() const
{
    const Instrument& played = instrumentNamed(instrument);
    const auto tuned = tunings.find(played.id);
    return tuned != tunings.end() && validStrings(played, tuned->second) ? tuned->second : played.standard();
}

void Settings::setOpenStrings(const OpenStrings& strings)
{
    const Instrument& played = instrumentNamed(instrument);
    if (validStrings(played, strings))
        tunings[played.id] = strings;
}

int Settings::programFor(const std::string& presetPath) const
{
    for (const auto& [program, path] : programPresets)
    {
        if (path == presetPath)
            return program;
    }
    return -1;
}

void Settings::assignProgram(const std::string& presetPath, int program)
{
    std::erase_if(programPresets, [&presetPath](const auto& entry) { return entry.second == presetPath; });
    if (program >= 0 && program <= 127 && !presetPath.empty())
        programPresets[program] = presetPath;
}

std::filesystem::path Settings::defaultPath()
{
    return configDir() / "settings.json";
}

Settings Settings::load(const std::filesystem::path& path)
{
    const std::optional<std::string> text = readFile(path);
    return text ? fromJson(*text) : Settings {};
}

bool Settings::save(const std::filesystem::path& path) const
{
    return writeFileAtomic(path, toJson());
}

} // namespace lunarrig
