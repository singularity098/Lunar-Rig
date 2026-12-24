// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "FileLooks.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace lunarrig {

namespace {

// Random numbers from the key: FNV-1a for the seed, then splitmix64. Both are fixed here (not std::hash), so a file
// looks the same in every build and every version.
class Dice {
public:
    explicit Dice(std::string_view key)
    {
        for (const char c : key)
        {
            fState ^= static_cast<unsigned char>(c);
            fState *= 0x100000001b3ull;
        }
    }

    uint64_t next()
    {
        uint64_t z = (fState += 0x9e3779b97f4a7c15ull);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return z ^ (z >> 31);
    }

    int below(int n) { return static_cast<int>(next() % static_cast<uint64_t>(n)); }
    float unit() { return static_cast<float>(next() >> 40) / static_cast<float>(1ull << 24); } // 0..1
    float between(float lo, float hi) { return lo + (hi - lo) * unit(); }

private:
    uint64_t fState = 0xcbf29ce484222325ull;
};

} // namespace

AmpLook ampLook(std::string_view key)
{
    AmpLook look;
    if (key.empty())
        return look;
    Dice dice(key);
    look.knobs = 3 + dice.below(5);
    look.grille = static_cast<AmpLook::Grille>(dice.below(AmpLook::kGrilles));
    look.badge = static_cast<Badge>(dice.below(kBadges));
    dice.next(); // was the body (head or combo); still drawn, so the other choices stay as they were
    // reds mostly, oranges now and then
    const float u = dice.unit();
    look.hue = AmpLook::kMinHue + (AmpLook::kMaxHue - AmpLook::kMinHue) * u * u;
    for (float& turn : look.turns)
        turn = dice.between(0.2f, 0.8f);
    return look;
}

CabLook cabLook(std::string_view key)
{
    CabLook look;
    if (key.empty())
        return look;
    Dice dice(key);
    look.cone = static_cast<CabLook::Cone>(dice.below(CabLook::kCones));
    look.cloth = static_cast<CabLook::Cloth>(dice.below(CabLook::kCloths));
    look.badge = static_cast<Badge>(dice.below(kBadges));
    look.corners = dice.below(2) == 1;
    look.hue = dice.between(-60.0f, 60.0f);
    return look;
}

std::string_view imageKind(std::string_view id)
{
    const size_t dash = id.rfind('-');
    return dash == std::string_view::npos ? std::string_view() : id.substr(0, dash);
}

std::vector<std::string> imagesOfKind(const std::vector<std::string>& ids, std::string_view kind)
{
    std::vector<std::string> result;
    for (const std::string& id : ids)
        if (imageKind(id) == kind)
            result.push_back(id);
    const auto number = [](const std::string& id) { return std::atoi(id.c_str() + id.rfind('-') + 1); };
    std::stable_sort(result.begin(), result.end(),
                     [&number](const std::string& a, const std::string& b) { return number(a) < number(b); });
    return result;
}

std::string_view cabSizeInName(std::string_view name)
{
    const auto digit = [&name](size_t i) { return i < name.size() && std::isdigit(static_cast<unsigned char>(name[i])); };
    for (size_t i = 0; i + 4 <= name.size(); ++i)
    {
        // "<count>x<inches>", not part of a longer number
        if ((i > 0 && digit(i - 1)) || digit(i + 4) || (name[i + 1] != 'x' && name[i + 1] != 'X'))
            continue;
        for (const char* size : kCabSizes)
            if (name[i] == size[0] && name[i + 2] == size[2] && name[i + 3] == size[3])
                return size;
    }
    return {};
}

std::string defaultCabImage(std::string_view key, std::string_view fileName, const std::vector<std::string>& ids)
{
    const std::vector<std::string> fours = imagesOfKind(ids, "l4x12");
    if (key.empty() && !fours.empty())
        return fours.front();
    // most IRs are of a 4x12, so the rest only when the name says so (owner, 2026-10-29; was any size)
    std::vector<std::string> pool;
    if (const std::string_view size = cabSizeInName(fileName); !size.empty())
        pool = imagesOfKind(ids, "l" + std::string(size));
    if (pool.empty())
        pool = fours;
    for (const char* size : kCabSizes)
        if (pool.empty())
            pool = imagesOfKind(ids, "l" + std::string(size));
    if (pool.empty())
        return {};
    Dice dice(key);
    return pool[static_cast<size_t>(dice.below(static_cast<int>(pool.size())))];
}

std::string defaultPedalImage(std::string_view key, const std::vector<std::string>& ids)
{
    // the generic pedals, in their numbers' order, so a new image (a higher number) only changes some files'
    // picks, never the order
    const std::vector<std::string> sorted = imagesOfKind(ids, "pedal");
    if (sorted.empty())
        return {};
    if (key.empty())
        return sorted.front();
    Dice dice(key);
    return sorted[static_cast<size_t>(dice.below(static_cast<int>(sorted.size())))];
}

namespace {

std::string lowerAscii(std::string_view text)
{
    std::string out(text);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return out;
}

bool isAlpha(char c) { return c >= 'a' && c <= 'z'; }
bool isDigit(char c) { return c >= '0' && c <= '9'; }

// Whether `word` is in `text` (lowercase) and not inside a longer word: "lead" in "Lead 2" and "lead_ch" but not in
// "pleads"; with `prefix` it may go on ("metal" in "metallica")
bool hasWord(const std::string& text, std::string_view word, bool prefix = false)
{
    for (size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1))
    {
        const size_t end = at + word.size();
        if ((at == 0 || !isAlpha(text[at - 1])) && (prefix || end >= text.size() || !isAlpha(text[end])))
            return true;
    }
    return false;
}

// The parts of a path that say what a file is, lowercase, '_' and '.' as spaces: its name without the extension, then
// up to `folders` folders, the nearest first; not the home folder ("~") or what's above it. With `keepCase` as written
std::vector<std::string> nameParts(std::string_view path, int folders, bool keepCase = false)
{
    std::vector<std::string> parts;
    for (int part = 0; part <= folders && !path.empty(); ++part)
    {
        const size_t at = path.find_last_of("/\\!"); // (a '!': inside a zip)
        std::string_view name = at == std::string_view::npos ? path : path.substr(at + 1);
        path = at == std::string_view::npos ? std::string_view() : path.substr(0, at);
        if (part == 0)
            if (const size_t dot = name.find_last_of('.'); dot != std::string_view::npos && dot > 0)
                name = name.substr(0, dot);
        if (name == "~")
            break;
        std::string text = keepCase ? std::string(name) : lowerAscii(name);
        std::replace_if(text.begin(), text.end(), [](char c) { return c == '_' || c == '.'; }, ' ');
        parts.push_back(std::move(text));
    }
    return parts;
}

// The amp models a path may name, the longer names of one before the shorter ("5150 iii" before "5150"), models before
// makers' lines. A * stands for more letters and digits ("jcm*" in "jcm800"); a space also for a hyphen or nothing
// ("ac 30": "AC30", "ac-30"), and before the end of a name with a *, too ("JCM 800").
constexpr const char* kAmpModels[] = {
    "magnetar 3844", // a built-in one (resources/nam/), always on one amp: kNamedAmps
    "5150 iii", "5153", "5150 ii", "5150", "6505*", "6534", "invective", "jsx",
    "dual rec*", "triple rec*", "rectifier", "recto", "mark iv", "mark v", "mark iic*", "mark 2c*", "mark iii", "triple crown",
    "badlander", "road king", "powerball", "savage", "invader", "fireball", "vh 4", "herbert", "hagen", "d moll",
    "slo 100", "slo", "uberschall", "ecstasy", "shiva", "be 100", "dirty shirley", "hbe", "satan", "rm100",
    "dr 103", "dr 504", "overdrive special", "ods*", "steel string singer", "twin reverb", "deluxe reverb", "super reverb", "bassman",
    "princeton", "vibrolux", "blues junior", "hot rod deville", "hot rod deluxe", "champ", "5e3", "bandmaster",
    "ironheart", "lionheart", "vh100", "gh100", "svt*", "b 15", "portaflex", "v4b", "800rb", "400rb",
    "ac 30*", "ac 15*", "ac 10*", "jc 120", "jc 40", "jazz chorus", "jcm *", "jvm *", "jmp *", "jtm *", "dsl *", "plexi",
    "silver jubilee", "2555*", "1959*", "1987x", "super lead", "rockerverb", "thunderverb", "tiny terror", "dual terror",
    "or 50", "or 120", "or 15", "th 30", "ad 30", "ht 5*", "artisan",
};

// `model` (above) in `text`, as it's written there but for spaces and hyphens ("JCM-800" -> "jcm800"); "" if it isn't
std::string modelIn(const std::string& text, std::string_view model)
{
    const auto alnum = [&](size_t i) { return i < text.size() && (isAlpha(text[i]) || isDigit(text[i])); };
    for (size_t start = 0; start < text.size(); ++start)
    {
        if (!alnum(start) || (start > 0 && alnum(start - 1)))
            continue;
        std::string found;
        size_t at = start;
        bool all = true;
        for (const char c : model)
        {
            if (c == '*')
                while (alnum(at))
                    found += text[at++];
            else if (c == ' ')
                at += at < text.size() && (text[at] == ' ' || text[at] == '-') ? 1 : 0;
            else if (at < text.size() && text[at] == c)
                found += text[at++];
            else
            {
                all = false;
                break;
            }
        }
        if (all && !alnum(at))
            return found;
    }
    return {};
}

// What a word (lowercase) of a file's name says about the sound or how it was captured: which channel or setting it is,
// not which amp
bool isChannelWord(std::string_view word)
{
    constexpr std::string_view words[] = {
        "green", "red", "amber", "orange", "yellow", "blue", "purple", "violet", "pink", "white",
        "clean", "cln", "crunch", "crnch", "rhythm", "lead", "drive", "driven", "overdrive", "od", "dist", "distortion", "dirty", "dirt",
        "edge", "breakup", "pushed", "boost", "boosted", "solo", "hot", "heavy", "metal", "djent", "chug", "tight", "modern", "vintage",
        "raw", "high", "hi", "low", "lo", "mid", "gain", "higain", "highgain", "hg", "warm", "bright", "dark", "jazz", "blues", "rock",
        "medium", "med", "more", "less", "extra", "half", "noon", "cranked", "dimed", "saturated", "saturation", "loose", "scooped", "scoop",
        "flat", "normal", "setting", "settings", "eq", "db", "oclock", "clock", "o", "am", "pm",
        "channel", "chan", "ch", "input", "vol", "volume", "bass", "middle", "treble", "presence", "resonance", "depth", "master", "on", "off",
        "max", "min", "full", "i", "ii", "iii", "iv",
        "head", "combo", "stack", "cab", "nocab", "rig", "mic", "sm57", "ts", "ts9", "ts808", "tubescreamer", "with", "without", "no", "and", "at", "w",
        "nam", "amp", "amps", "models", "captures", "profiles", "downloads", "desktop", "documents", "di", "standard", "lite", "feather",
        "nano", "esr", "epoch", "epochs", "v", "ver", "version", "final", "new", "take", "a", "b", "c", "the",
    };
    const auto known = [&](std::string_view part) {
        return std::find(std::begin(words), std::end(words), part) != std::end(words);
    };
    if (known(word))
        return true;
    // numbers and settings, one or several run together: "2", "g7", "ch1", "gain10", "5db", "g6b5m5t5", "0034"
    bool number = false;
    for (size_t at = 0; at < word.size();)
    {
        size_t end = at;
        if (isDigit(word[at]))
        {
            while (end < word.size() && isDigit(word[end]))
                ++end;
            if (end - at > 2 && word[at] != '0') // "100" may be the amp's
                return false;
            number = true;
        }
        else
        {
            while (end < word.size() && !isDigit(word[end]))
                ++end;
            if (!(end - at == 1 && isAlpha(word[at])) && !known(word.substr(at, end - at)))
                return false;
        }
        at = end;
    }
    return number;
}

// `word` (as written) without its parts that are channel words, lowercase: "KrakenRed" -> "kraken", "PowerBall" ->
// "powerball", "Green" -> ""
std::string ampWord(std::string_view word)
{
    std::string out;
    for (size_t at = 0; at < word.size();)
    {
        size_t end = at + 1;
        while (end < word.size() && !(word[end] >= 'A' && word[end] <= 'Z' && word[end - 1] >= 'a' && word[end - 1] <= 'z'))
            ++end;
        const std::string part = lowerAscii(word.substr(at, end - at));
        if (!isChannelWord(part))
            out += part;
        at = end;
    }
    return out;
}

} // namespace

namespace {

// Orange's amps among kAmpModels: they're orange without the maker's name
bool isOrangeModel(std::string_view model)
{
    constexpr std::string_view models[] = { "rockerverb", "thunderverb", "tinyterror", "dualterror", "or50", "or120", "or15", "th30", "ad30" };
    return std::find(std::begin(models), std::end(models), model) != std::end(models);
}

// What a file's name, or else its folder's, says its amp is covered in (owner, 2026-12-24): "ivory" for a white amp,
// "orange" for an orange one, or the maker of them (not "Orange Channel"); else ""
std::string_view ampCovering(std::string_view path)
{
    for (const std::string& part : nameParts(path, 1))
    {
        if (hasWord(part, "ivory") || hasWord(part, "blonde") || hasWord(part, "blond"))
            return "ivory";
        if (hasWord(part, "orange") && !hasWord(part, "orange ch", true))
            return "orange";
    }
    return {};
}

std::string ampModelOf(std::string_view path, std::string_view hash)
{
    const std::vector<std::string> parts = nameParts(path, 3);
    for (const std::string& part : parts)
        for (const char* model : kAmpModels)
            if (std::string found = modelIn(part, model); !found.empty())
                return found;
    for (const std::string& part : nameParts(path, 1, true))
    {
        std::string key;
        for (size_t at = 0; at < part.size();)
        {
            const auto in = [&](size_t k) {
                const char c = part[k];
                return isAlpha(c) || (c >= 'A' && c <= 'Z') || isDigit(c) || static_cast<unsigned char>(c) >= 0x80;
            };
            size_t end = at;
            while (end < part.size() && in(end))
                ++end;
            if (const std::string word = ampWord(std::string_view(part).substr(at, end - at)); !word.empty())
                key += (key.empty() ? "" : " ") + word;
            at = end + 1;
        }
        if (!key.empty())
            return key;
    }
    return std::string(hash);
}

} // namespace

std::string ampKeyOf(std::string_view path, std::string_view hash)
{
    const std::string model = ampModelOf(path, hash);
    const std::string_view covering = ampCovering(path);
    if (!covering.empty() && model == hash)
        return std::string(covering);
    return covering.empty() || hasWord(model, covering) || (covering == "orange" && isOrangeModel(model)) ? model : std::string(covering) + " " + model;
}

namespace {

// Amp keys (ampKeyOf()) that always show one amp, by the image's number: the built-in models, the Magnetar (owner, 2026-12-23)
struct NamedAmp {
    std::string_view key;
    std::string_view number;
};
constexpr NamedAmp kNamedAmps[] = { { "magnetar3844", "29" } };

// The amps in white and in orange, by their images' numbers, for the files that say theirs is (ampCovering())
constexpr std::string_view kWhiteAmps[] = { "19", "22", "33" }; // the Reentry, the Telemetry, the Hull
constexpr std::string_view kOrangeAmps[] = { "27" };            // the Ignition

// The amp of a key among one kind of image: the same number for every kind, as long as they have as many
std::string ampOfKind(std::string_view key, const std::vector<std::string>& ids, std::string_view kind)
{
    std::vector<std::string> sorted = imagesOfKind(ids, kind);
    if (sorted.empty())
        return {};
    if (key.empty())
        return sorted.front();
    for (const NamedAmp& amp : kNamedAmps)
        if (key == amp.key)
            if (const std::string id = std::string(kind) + "-" + std::string(amp.number);
                std::find(sorted.begin(), sorted.end(), id) != sorted.end())
                return id;
    const std::string words(key);
    const bool white = hasWord(words, "ivory"), orange = hasWord(words, "orange") || isOrangeModel(key);
    if (white || orange)
    {
        std::vector<std::string> covered;
        for (const std::string& id : sorted)
        {
            const std::string_view number = std::string_view(id).substr(kind.size() + 1);
            if (white ? std::find(std::begin(kWhiteAmps), std::end(kWhiteAmps), number) != std::end(kWhiteAmps)
                      : std::find(std::begin(kOrangeAmps), std::end(kOrangeAmps), number) != std::end(kOrangeAmps))
                covered.push_back(id);
        }
        if (!covered.empty())
            sorted = std::move(covered);
    }
    Dice dice(key);
    return sorted[static_cast<size_t>(dice.below(static_cast<int>(sorted.size())))];
}

// `combo` ("lcombo-<n>"), or the amp's 2x12 one if it has both (owner, 2026-12-24) and the file's name doesn't say one speaker
std::string comboFor(std::string combo, const std::vector<std::string>& ids, std::string_view fileName)
{
    const std::string name = lowerAscii(fileName);
    if (combo.empty() || hasWord(name, "1x10") || hasWord(name, "1x12") || hasWord(name, "1x15"))
        return combo;
    const std::string twin = "ltwin" + combo.substr(combo.rfind('-'));
    return std::find(ids.begin(), ids.end(), twin) != ids.end() ? twin : combo;
}

} // namespace

std::string ampLabel(std::string_view id)
{
    const std::string_view kind = imageKind(id);
    const char* const letter = kind == "lhead" ? "H" : kind == "lcombo" ? "C" : kind == "lstack" ? "S" : kind == "lfull" ? "F"
                             : kind == "ltwin" ? "T" : nullptr;
    return letter == nullptr ? std::string() : letter + std::string(id.substr(kind.size() + 1));
}

std::string defaultAmpImage(std::string_view ampKey, const std::vector<std::string>& ids)
{
    return ampOfKind(ampKey, ids, "lhead");
}

bool comboInName(std::string_view name)
{
    const std::string text = lowerAscii(name);
    for (const std::string_view word : { "combo", "1x10", "1x12", "2x10", "2x12", "1x15", "twin", "deluxe", "princeton",
                                         "vibrolux", "super reverb", "ac15", "ac30", "ac 30", "ac 15", "vox", "jc120",
                                         "jc 120", "jc-120", "blues junior", "hot rod", "mark v 25" })
        if (hasWord(text, word, false))
            return true;
    return false;
}

std::string defaultStackImage(std::string_view ampKey, const std::vector<std::string>& ids, std::string_view fileName)
{
    std::string id = comboInName(fileName) ? comboFor(ampOfKind(ampKey, ids, "lcombo"), ids, fileName) : std::string();
    return id.empty() ? ampOfKind(ampKey, ids, "lstack") : id;
}

namespace {

// What a picked amp image is kept under: for the amp's models without its cab, and for those with it
std::string ampPickKey(std::string_view ampKey, bool stack) { return (stack ? "stack:" : "amp:") + std::string(ampKey); }

} // namespace

std::string pickedAmpImage(const std::map<std::string, std::string>& picks, std::string_view ampKey, const std::string& fileKey, bool stack,
                           const std::vector<std::string>& ids, std::string_view fileName)
{
    const auto has = [&ids](const std::string& id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
    const auto pick = [&](const std::string& key) {
        const auto found = picks.find(key);
        return found != picks.end() && has(found->second) ? found->second : std::string();
    };
    if (std::string id = pick(ampPickKey(ampKey, stack)); !id.empty())
        return id;
    // picked for the amp's models with (or without) their cab: the same amp, as this one shows it
    if (const std::string other = pick(ampPickKey(ampKey, !stack)); !other.empty())
    {
        const std::string number = other.substr(other.rfind('-'));
        if (std::string id = !stack ? "lhead" + number : comboInName(fileName) ? comboFor("lcombo" + number, ids, fileName) : "lstack" + number; has(id))
            return id;
    }
    return pick(fileKey);
}

bool ampImagePicked(const std::map<std::string, std::string>& picks, std::string_view ampKey, const std::string& fileKey)
{
    return picks.count(ampPickKey(ampKey, false)) + picks.count(ampPickKey(ampKey, true)) + picks.count(fileKey) != 0;
}

void pickAmpImage(std::map<std::string, std::string>& picks, std::string_view ampKey, const std::string& fileKey, bool stack, const std::string& id)
{
    picks.erase(fileKey);
    picks.erase(ampPickKey(ampKey, !stack));
    if (id.empty())
        picks.erase(ampPickKey(ampKey, stack));
    else
        picks[ampPickKey(ampKey, stack)] = id;
}

namespace {

constexpr unsigned kChannelGreen = 0x30e060, kChannelAmber = 0xff9c1c, kChannelRed = 0xff2418;

// The file's name and its folder's, in lowercase words ("KrakenRed": two)
std::vector<std::string> channelParts(std::string_view path)
{
    std::vector<std::string> parts = nameParts(path, 1, true);
    for (std::string& part : parts)
    {
        // "KrakenRed": two words
        for (size_t i = part.size(); i-- > 1;)
            if (part[i] >= 'A' && part[i] <= 'Z' && part[i - 1] >= 'a' && part[i - 1] <= 'z')
                part.insert(i, 1, ' ');
        part = lowerAscii(part);
    }
    return parts;
}

} // namespace

std::optional<unsigned> ampNamedColour(std::string_view path)
{
    // in the file's name first
    for (const std::string& part : channelParts(path))
    {
        const auto has = [&part](std::string_view word) { return hasWord(part, word); };
        if (has("green"))
            return kChannelGreen;
        if (has("red"))
            return kChannelRed;
        if (has("amber") || has("orange channel") || has("orange ch")) // "Orange" alone is a maker
            return kChannelAmber;
        if (has("blue") && !has("alnico") && !has("celestion")) // the speaker
            return 0x3a86ff;
        if (has("yellow"))
            return 0xffd21e;
        if (has("purple") || has("violet"))
            return 0x9a4dff;
        if (has("pink"))
            return 0xff5ab0;
        if (has("white"))
            return 0xf2f5ff;
    }
    return std::nullopt;
}

unsigned ampFaceColour(std::string_view pick, std::string_view path, unsigned own)
{
    if (pick == kAmpColourOwn)
        return own;
    for (const AmpColour& colour : kAmpColours)
        if (pick == colour.name)
            return colour.rgb;
    return ampNamedColour(path).value_or(own);
}

bool ampKeepsColour(std::string_view id)
{
    const std::string_view kind = imageKind(id);
    return !ampLabel(id).empty() && std::find(std::begin(kOrangeAmps), std::end(kOrangeAmps), id.substr(kind.size() + 1)) != std::end(kOrangeAmps);
}

unsigned ampChannelColour(std::string_view path)
{
    if (const std::optional<unsigned> named = ampNamedColour(path))
        return *named;
    // else what it says of the sound: a heavy amp's clean channel is a clean one
    for (const std::string& part : channelParts(path))
    {
        const auto any = [&part](std::initializer_list<std::string_view> words) {
            return std::any_of(words.begin(), words.end(), [&part](std::string_view word) { return hasWord(part, word); });
        };
        if (any({ "clean", "cln", "jazz", "glassy", "chime", "sparkle", "pristine" }))
            return kChannelGreen;
        if (any({ "lead", "high gain", "highgain", "hi gain", "higain", "hg", "heavy", "djent", "metal", "shred", "thrash",
                  "death", "doom", "sludge", "brutal", "chug", "solo", "distortion", "dist" }))
            return kChannelRed;
        if (any({ "crunch", "crnch", "rhythm", "edge", "breakup", "break up", "drive", "overdrive", "od", "dirty" }))
            return kChannelAmber;
    }
    return kChannelGreen;
}

} // namespace lunarrig
