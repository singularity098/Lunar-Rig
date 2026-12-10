// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "FileLooks.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace xythos {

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

std::string_view cabImageSize(std::string_view id)
{
    const size_t dash = id.rfind('-');
    return dash == std::string_view::npos ? std::string_view() : id.substr(0, dash);
}

std::vector<std::string> cabImagesOfSize(const std::vector<std::string>& ids, std::string_view size)
{
    std::vector<std::string> result;
    for (const std::string& id : ids)
        if (cabImageSize(id) == size)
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
        for (const char* size : kRenderedCabSizes)
            if (name[i] == size[0] && name[i + 2] == size[2] && name[i + 3] == size[3])
                return size;
    }
    return {};
}

bool imageInLook(std::string_view id, GearLook look)
{
    const std::string_view prefix = cabImageSize(id);
    bool real = false;
    for (const std::string_view rendered : { "darksun", "head", "dscombo", "combo", "dsstack", "hstack", "dspedal",
                                             "rpedal" })
        real = real || prefix == rendered;
    for (const char* size : kRenderedCabSizes)
        real = real || prefix == std::string("r") + size;
    return real == (look == GearLook::Real);
}

namespace {

// The ids of the given prefixes, each prefix's in their numbers' order, one prefix after another
std::vector<std::string> imagesOf(const std::vector<std::string>& ids, std::initializer_list<std::string_view> prefixes)
{
    std::vector<std::string> result;
    for (const std::string_view prefix : prefixes)
    {
        std::vector<std::string> some = cabImagesOfSize(ids, prefix);
        result.insert(result.end(), some.begin(), some.end());
    }
    return result;
}

// The ids of `maker` from `ids`, in their order; none without a maker or a way to tell
std::vector<std::string> ofMaker(const std::vector<std::string>& ids, std::string_view maker, MakerOf makerOf)
{
    std::vector<std::string> result;
    if (maker.empty() || makerOf == nullptr)
        return result;
    for (const std::string& id : ids)
        if (const char* m = makerOf(id.c_str()); m != nullptr && maker == m)
            result.push_back(id);
    return result;
}

} // namespace

std::string defaultCabImage(std::string_view key, std::string_view fileName, const std::vector<std::string>& ids,
                            GearLook look, std::string_view maker, MakerOf makerOf)
{
    std::vector<std::string> inLook;
    for (const std::string& id : ids)
        if (imageInLook(id, look))
            inLook.push_back(id);
    if (inLook.empty() && look == GearLook::Real)   // none rendered: the photos
        return defaultCabImage(key, fileName, ids, GearLook::Alien, maker, makerOf);
    if (inLook.empty())
        return {};
    const std::string r = look == GearLook::Real ? "r" : "";
    if (key.empty())
    {
        const std::vector<std::string> fours = cabImagesOfSize(inLook, r + "4x12");
        return fours.empty() ? inLook.front() : fours.front();
    }
    // the maker the path names, if it has cabs (owner, 2026-12-10), of any size, though the size the name gives first
    if (std::vector<std::string> own = ofMaker(inLook, maker, makerOf); !own.empty())
        inLook = std::move(own);
    // most IRs are of a 4x12, so the rest only when the name says so (owner, 2026-10-29; was any size)
    std::vector<std::string> pool;
    if (const std::string_view size = cabSizeInName(fileName); !size.empty())
        pool = cabImagesOfSize(inLook, r + std::string(size));
    if (pool.empty())
        pool = cabImagesOfSize(inLook, r + "4x12");
    if (pool.empty())
        pool = inLook;
    Dice dice(key);
    return pool[static_cast<size_t>(dice.below(static_cast<int>(pool.size())))];
}

std::string defaultPedalImage(std::string_view key, const std::vector<std::string>& ids, GearLook look,
                              std::string_view maker, MakerOf makerOf)
{
    // the rendered pedals in the Real look (owner, 2026-12-09: their knobs turn), the photos in the Alien one; in their
    // numbers' order, so a new image (a higher number) only changes some files' picks, never the order
    std::vector<std::string> sorted = look == GearLook::Real ? imagesOf(ids, { "dspedal", "rpedal" })
                                                             : cabImagesOfSize(ids, "pedal");
    if (sorted.empty() && look == GearLook::Real)   // none rendered: the photos
        sorted = cabImagesOfSize(ids, "pedal");
    if (sorted.empty())
        return {};
    if (key.empty())
        return sorted.front();
    if (std::vector<std::string> own = ofMaker(sorted, maker, makerOf); !own.empty())
        sorted = std::move(own);
    Dice dice(key);
    return sorted[static_cast<size_t>(dice.below(static_cast<int>(sorted.size())))];
}

namespace {

// Picked by eye from each photo (owner, 2026-10-31: the heavy, very distorted tones get the strangest-looking heads)
struct AmpImageStyle {
    const char* id;
    unsigned style;
};
constexpr AmpImageStyle kAmpImageStyles[] = {
    // the rendered Darksun heads (tools/blender/render_amp.py, its MODELS' style_tags)
    { "darksun-1", kAmpClean | kAmpCrunch },
    { "darksun-2", kAmpClean | kAmpCrunch | kAmpJazz },
    { "darksun-3", kAmpCrunch | kAmpHighGain },
    { "darksun-4", kAmpHighGain },
    { "darksun-5", kAmpHighGain | kAmpExtreme },
    { "darksun-6", kAmpClean | kAmpCrunch | kAmpJazz },
    // the lineup's heads (tools/blender/gear_amps.py, its HEADS' style tags)
    { "head-1", kAmpCrunch | kAmpHighGain },
    { "head-2", kAmpCrunch | kAmpHighGain },
    { "head-3", kAmpHighGain | kAmpExtreme },
    { "head-4", kAmpCrunch | kAmpHighGain },
    { "head-5", kAmpCrunch | kAmpHighGain },
    { "head-6", kAmpHighGain | kAmpExtreme },
    { "head-7", kAmpHighGain | kAmpExtreme },
    { "head-8", kAmpHighGain | kAmpExtreme },
    { "head-9", kAmpHighGain | kAmpExtreme },
    { "head-10", kAmpClean | kAmpCrunch | kAmpHighGain },
    { "head-11", kAmpHighGain | kAmpExtreme },
    { "head-12", kAmpHighGain | kAmpExtreme },
    { "head-13", kAmpHighGain },
    { "head-14", kAmpHighGain | kAmpExtreme },
    { "head-15", kAmpCrunch | kAmpHighGain },
    { "head-16", kAmpHighGain | kAmpExtreme },
    { "head-17", kAmpClean | kAmpCrunch },
    { "head-18", kAmpClean | kAmpJazz | kAmpCrunch },
    { "head-19", kAmpClean | kAmpJazz },
    { "head-20", kAmpClean | kAmpCrunch },
    { "head-21", kAmpHighGain | kAmpExtreme },
    { "head-22", kAmpClean | kAmpCrunch },
    { "head-23", kAmpClean },
    // the metal heads (2026-12-10)
    { "head-24", kAmpHighGain | kAmpExtreme },
    { "head-25", kAmpHighGain | kAmpExtreme },
    { "head-26", kAmpHighGain | kAmpExtreme },
    { "head-27", kAmpHighGain | kAmpExtreme },
    { "head-28", kAmpHighGain | kAmpExtreme },
    { "head-29", kAmpHighGain | kAmpExtreme },
    { "head-30", kAmpHighGain | kAmpExtreme },
    { "head-31", kAmpHighGain | kAmpExtreme },
    { "amp-1", kAmpHighGain },
    { "amp-2", kAmpClean },
    { "amp-3", kAmpHighGain },
    { "amp-4", kAmpClean },
    { "amp-5", kAmpExtreme },
    { "amp-6", kAmpCrunch },
    { "amp-7", kAmpCrunch },
    { "amp-8", kAmpHighGain },
    { "amp-9", kAmpClean | kAmpJazz },
    { "amp-10", kAmpExtreme },
    { "amp-11", kAmpClean | kAmpJazz },
    { "amp-12", kAmpExtreme },
    { "amp-13", kAmpExtreme },
    { "amp-14", kAmpClean },
    { "amp-15", kAmpCrunch },
    { "amp-16", kAmpCrunch | kAmpExtreme },
    { "amp-17", kAmpHighGain },
    { "amp-18", kAmpExtreme },
    { "amp-19", kAmpExtreme },
    { "amp-20", kAmpCrunch },
    { "amp-21", kAmpExtreme },
    { "amp-22", kAmpClean | kAmpCrunch },
    { "amp-23", kAmpCrunch | kAmpHighGain },
    { "amp-24", kAmpHighGain },
    { "amp-25", kAmpHighGain },
    { "amp-26", kAmpCrunch },
    { "amp-27", kAmpHighGain | kAmpExtreme },
    { "amp-28", kAmpExtreme },
    { "amp-29", kAmpHighGain | kAmpExtreme },
    { "amp-30", kAmpClean | kAmpCrunch },
    { "amp-31", kAmpClean | kAmpCrunch },
    { "amp-32", kAmpCrunch | kAmpHighGain },
    { "amp-33", kAmpClean | kAmpCrunch },
    { "amp-34", kAmpClean | kAmpJazz },
    { "amp-35", kAmpHighGain },
    { "amp-36", kAmpHighGain },
    { "amp-37", kAmpClean | kAmpCrunch },
    { "amp-38", kAmpHighGain | kAmpExtreme },
    { "amp-39", kAmpHighGain },
    { "amp-40", kAmpHighGain },
    { "amp-41", kAmpClean | kAmpCrunch },
    { "amp-42", kAmpExtreme },
    { "amp-43", kAmpClean | kAmpJazz },
    { "amp-44", kAmpExtreme },
    { "amp-45", kAmpExtreme },
    { "amp-46", kAmpExtreme },
    { "amp-47", kAmpCrunch | kAmpHighGain },
    { "amp-48", kAmpHighGain },
    { "amp-49", kAmpHighGain },
    { "amp-50", kAmpClean | kAmpCrunch },
    { "amp-51", kAmpCrunch | kAmpHighGain },
    { "amp-52", kAmpClean | kAmpCrunch },
    { "amp-53", kAmpCrunch },
    { "amp-54", kAmpHighGain | kAmpExtreme },
    { "amp-55", kAmpHighGain },
    { "amp-56", kAmpExtreme },
    { "amp-57", kAmpCrunch },
    { "amp-58", kAmpHighGain | kAmpExtreme },
    { "amp-59", kAmpCrunch },
    { "amp-60", kAmpCrunch | kAmpHighGain },
    { "amp-61", kAmpClean | kAmpCrunch },
    { "amp-62", kAmpHighGain | kAmpExtreme },
    { "amp-63", kAmpClean | kAmpJazz },
    { "amp-64", kAmpHighGain },
    { "amp-65", kAmpCrunch },
    { "amp-66", kAmpClean },
    { "amp-67", kAmpExtreme },
    { "amp-68", kAmpHighGain },
    { "amp-69", kAmpCrunch },
    { "amp-70", kAmpHighGain },
    { "amp-71", kAmpCrunch | kAmpHighGain },
    { "amp-72", kAmpExtreme },
    { "amp-73", kAmpHighGain | kAmpExtreme },
    { "amp-74", kAmpHighGain | kAmpExtreme },
    { "amp-75", kAmpExtreme },
    { "amp-76", kAmpCrunch | kAmpHighGain },
    { "amp-77", kAmpClean | kAmpJazz },
    { "amp-78", kAmpHighGain | kAmpExtreme },
};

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

// A gain setting in the name: "gain 7", "gain7", "g7", "gain-10", "g 8.5"; -1 if none
double gainInName(const std::string& text)
{
    for (const std::string_view word : { std::string_view("gain"), std::string_view("g") })
    {
        for (size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1))
        {
            if (at > 0 && isAlpha(text[at - 1]))
                continue;
            size_t i = at + word.size();
            while (i < text.size() && (text[i] == ' ' || text[i] == '_' || text[i] == '-' || text[i] == '@'))
                ++i;
            if (i >= text.size() || !isDigit(text[i]))
                continue;
            double value = 0.0;
            while (i < text.size() && isDigit(text[i]))
                value = value * 10.0 + (text[i++] - '0');
            if (i + 1 < text.size() && (text[i] == '.' || text[i] == ',') && isDigit(text[i + 1]))
                value += (text[i + 1] - '0') / 10.0;
            if (value <= 10.0)
                return value;
        }
    }
    return -1.0;
}

} // namespace

unsigned ampImageStyle(std::string_view id)
{
    for (const AmpImageStyle& entry : kAmpImageStyles)
        if (id == entry.id)
            return entry.style;
    return 0;
}

unsigned ampStyleInName(std::string_view name)
{
    const std::string text = lowerAscii(name);
    const auto any = [&text](std::initializer_list<std::string_view> words, bool prefix = false) {
        for (const std::string_view word : words)
            if (hasWord(text, word, prefix))
                return true;
        return false;
    };
    // what the name says about the sound wins over the amp it names: a "Clean" channel of a metal amp is clean, a
    // "Crunch" setting of a Plexi is crunch
    if (any({ "jazz", "warm", "mellow", "smooth" }))
        return kAmpJazz;
    if (any({ "clean", "cln", "glass", "glassy", "sparkle", "chime", "pristine", "acoustic" }))
        return kAmpClean;
    if (any({ "djent", "brutal", "doom", "sludge", "grind", "death", "thall", "extreme", "insane", "evil", "chug",
              "fuzz" }))
        return kAmpExtreme;
    if (any({ "heavy", "lead", "high gain", "highgain", "hi gain", "higain", "hg", "shred", "thrash", "dist",
              "distortion", "hot" })
        || any({ "metal" }, true))
        return kAmpHighGain;
    if (any({ "crunch", "crnch", "edge", "breakup", "break up", "blues", "bluesy", "drive", "overdrive", "od", "rock",
              "classic" }))
        return kAmpCrunch;
    // then the amp it names
    if (any({ "mesa", "rectifier", "recto", "5150", "6505", "uberschall", "fortin", "boogie" }))
        return kAmpExtreme;
    if (any({ "jcm", "plexi", "evh", "slo", "soldano", "friedman", "jvm" }, true))
        return kAmpHighGain;
    if (any({ "vox", "ac30", "ac15", "marshall", "dumble", "orange" }))
        return kAmpCrunch;
    if (any({ "jc", "jc120" }))
        return kAmpJazz;
    if (any({ "twin", "deluxe", "fender", "princeton", "bassman" }))
        return kAmpClean;
    // a gain number: a fuzzy guess at the rest
    if (const double gain = gainInName(text); gain >= 0.0)
        return gain < 3.0 ? kAmpClean : gain < 6.0 ? kAmpCrunch : gain < 9.0 ? kAmpHighGain : kAmpExtreme;
    return 0;
}

std::string defaultAmpImage(std::string_view key, std::string_view fileName, const std::vector<std::string>& ids,
                            GearLook look, std::string_view maker, MakerOf makerOf)
{
    // the heads only (the half stacks are in the same folder), in their numbers' order, so the pick doesn't depend
    // on the order the ids come in; the rendered heads in the Real look (owner, 2026-12-08: real gear), the photos in
    // the Alien one (owner, 2026-12-09: kept as a setting)
    std::vector<std::string> sorted = look == GearLook::Real ? imagesOf(ids, { "darksun", "head" })
                                                             : cabImagesOfSize(ids, "amp");
    if (sorted.empty() && look == GearLook::Real)
        sorted = cabImagesOfSize(ids, "amp");
    if (sorted.empty())
        return {};
    if (key.empty())
        return sorted.front();
    // the maker the path names first, if it has heads (owner, 2026-12-10): a Marshall's clean channel shows a
    // Monarch, a clean-looking one if it has one
    if (std::vector<std::string> own = ofMaker(sorted, maker, makerOf); !own.empty())
        sorted = std::move(own);
    std::vector<std::string> pool;
    if (const unsigned style = ampStyleInName(fileName); style != 0)
        for (const std::string& id : sorted)
            if (ampImageStyle(id) & style)
                pool.push_back(id);
    if (pool.empty())
        pool = sorted;
    Dice dice(key);
    return pool[static_cast<size_t>(dice.below(static_cast<int>(pool.size())))];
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

std::string defaultStackImage(std::string_view key, const std::vector<std::string>& ids, std::string_view fileName,
                              GearLook look, std::string_view maker, MakerOf makerOf)
{
    // the rendered ones in the Real look (owner, 2026-12-09): a combo for a name saying it's one, else a half stack;
    // the alien half stacks and combos in the Alien one
    std::vector<std::string> sorted;
    if (look == GearLook::Real)
    {
        const std::vector<std::string> combos = imagesOf(ids, { "dscombo", "combo" });
        const std::vector<std::string> stacks = imagesOf(ids, { "dsstack", "hstack" });
        const bool combo = comboInName(fileName);
        // the maker the path names, if it has any (owner, 2026-12-10): its combo or half stack as the name says,
        // else the other (a Vox is a combo, a Fender mostly one)
        std::vector<std::string> ownCombos = ofMaker(combos, maker, makerOf);
        std::vector<std::string> ownStacks = ofMaker(stacks, maker, makerOf);
        sorted = combo ? (ownCombos.empty() ? ownStacks : ownCombos) : (ownStacks.empty() ? ownCombos : ownStacks);
        if (sorted.empty())
            sorted = combo && !combos.empty() ? combos : stacks;
    }
    if (sorted.empty())
    {
        // the alien ones (owner, 2026-12-10): a combo for a name saying it's one, if there are some
        if (comboInName(fileName))
            sorted = cabImagesOfSize(ids, "acombo");
        if (sorted.empty())
            sorted = cabImagesOfSize(ids, "stack");
    }
    if (sorted.empty())
        return {};
    if (key.empty())
        return sorted.front();
    Dice dice(key);
    return sorted[static_cast<size_t>(dice.below(static_cast<int>(sorted.size())))];
}

namespace {

// The real brands and models a NAM model's or IR's path may name, and our maker after each (tools/blender/gear_amps.py
// and gear_pedals.py, MAKERS: their comments say which real maker each is after). In order: what's tried first wins
// within one part of the path, so the models come before the makers (a "Boss HM-2" is a Hellion, the chainsaw pedal's,
// "EVH 5150 III" a Rift before "5150" makes it a Talon) and the words that mean other things too come last. A word
// with a * may go on ("jcm" in "jcm800", "mesa" in "mesaboogie"); the others are whole words, letters and digits
// alike ("rat" isn't "ratio", "b15" isn't "b150").
// Matched case-blind on the name with '_' and '.' read as spaces.
struct MakerWord {
    const char* word;
    const char* maker;
};
constexpr MakerWord kMakerWords[] = {
    // pedals named for the model
    { "hm-2", "Hellion" }, { "hm2", "Hellion" }, { "hm-2w", "Hellion" }, { "heavy metal", "Hellion" },
    { "metal zone", "Hellion" }, { "mt-2", "Hellion" }, { "mt2", "Hellion" }, { "chainsaw", "Hellion" },
    { "tube screamer", "Arata" }, { "tubescreamer", "Arata" }, { "ts9*", "Arata" }, { "ts-9*", "Arata" },
    { "ts808*", "Arata" }, { "ts-808*", "Arata" }, { "ts 808", "Arata" }, { "ts10", "Arata" }, { "ts mini", "Arata" },
    { "tsmini", "Arata" }, { "od808", "Arata" }, { "od-808", "Arata" }, { "screamer", "Arata" },
    { "ds-1", "Kaze" }, { "ds1", "Kaze" }, { "sd-1", "Kaze" }, { "sd1", "Kaze" }, { "bd-2", "Kaze" }, { "bd2", "Kaze" },
    { "blues driver", "Kaze" }, { "od-1", "Kaze" }, { "od-3", "Kaze" }, { "super overdrive", "Kaze" },
    { "big muff", "Hudson" }, { "bigmuff", "Hudson" }, { "muff", "Hudson" }, { "memory man", "Hudson" },
    { "soul food", "Hudson" }, { "east river", "Hudson" },
    { "turbo rat", "Vermin" }, { "proco", "Vermin" }, { "pro co", "Vermin" },
    { "fuzz face", "Rotunda" }, { "fuzzface", "Rotunda" }, { "dallas arbiter", "Rotunda" }, { "tone bender", "Rotunda" },
    { "tonebender", "Rotunda" },
    { "fuzz factory", "Zyvex" }, { "box of rock", "Zyvex" }, { "super hard on", "Zyvex" },
    { "crybaby", "Barrow" }, { "cry baby", "Barrow" }, { "distortion+", "Barrow" }, { "dist+", "Barrow" },
    { "carbon copy", "Barrow" }, { "phase 90", "Barrow" },
    { "whammy", "Numera" }, { "bad monkey", "Numera" },
    { "precision drive", "Obsidian" }, { "zuul", "Obsidian" },
    { "big sky", "Strata" }, { "bigsky", "Strata" }, { "timeline", "Strata" }, { "riverside", "Strata" },
    { "microtubes", "Abyssal" }, { "b7k", "Abyssal" }, { "b3k", "Abyssal" }, { "alpha omega", "Abyssal" },
    { "vintage ultra", "Abyssal" },
    { "guvnor", "Monarch" }, { "guv'nor", "Monarch" }, { "shredmaster", "Monarch" }, { "bluesbreaker", "Monarch" },
    { "grid slammer", "Ironclad" }, { "throttle box", "Ironclad" },
    // amps named for the model
    { "5150iii", "Rift" }, { "5150 iii", "Rift" }, { "5153", "Rift" }, { "stealth", "Rift" },
    { "5150*", "Talon" }, { "6505*", "Talon" }, { "6534", "Talon" }, { "invective", "Talon" }, { "jsx", "Talon" },
    { "xxx", "Talon" },
    { "rectifier", "Ironclad" }, { "recto*", "Ironclad" }, { "dual rec", "Ironclad" }, { "triple rec", "Ironclad" },
    { "mark iv", "Ironclad" }, { "mark v", "Ironclad" }, { "mark iic*", "Ironclad" }, { "mark 2c*", "Ironclad" },
    { "mark iii", "Ironclad" }, { "triple crown", "Ironclad" }, { "badlander", "Ironclad" }, { "road king", "Ironclad" },
    { "powerball", "Stahl" }, { "savage", "Stahl" }, { "invader", "Stahl" }, { "fireball", "Stahl" },
    { "vh4", "Falke" }, { "vh-4", "Falke" }, { "herbert", "Falke" }, { "hagen", "Falke" }, { "d-moll", "Falke" },
    { "slo", "Aurum" }, { "slo100", "Aurum" }, { "slo-100", "Aurum" }, { "slo 100", "Aurum" }, { "astroverb", "Aurum" },
    { "uberschall", "Wolfram" }, { "ecstasy", "Wolfram" }, { "shiva", "Wolfram" },
    { "be100", "Harlan" }, { "be-100", "Harlan" }, { "be 100", "Harlan" }, { "dirty shirley", "Harlan" },
    { "hbe", "Harlan" }, { "be-od", "Harlan" },
    { "satan", "Rampart" }, { "warhead", "Rampart" }, { "rm100", "Rampart" },
    { "dr103", "Hawkmoor" }, { "dr-103", "Hawkmoor" }, { "dr504", "Hawkmoor" }, { "dr-504", "Hawkmoor" },
    { "overdrive special", "Oberon" }, { "ods", "Oberon" }, { "ods100", "Oberon" }, { "ods-100", "Oberon" }, { "steel string singer", "Oberon" },
    { "zendrive", "Oberon" },
    { "twin reverb", "Ventura" }, { "deluxe reverb", "Ventura" }, { "super reverb", "Ventura" }, { "bassman", "Ventura" },
    { "princeton", "Ventura" }, { "vibrolux", "Ventura" }, { "blues junior", "Ventura" }, { "hot rod deville", "Ventura" },
    { "hot rod deluxe", "Ventura" }, { "champ", "Ventura" }, { "tweed", "Ventura" }, { "5e3", "Ventura" },
    { "blackface", "Ventura" }, { "silverface", "Ventura" }, { "bandmaster", "Ventura" },
    { "ironheart", "Halvern" }, { "lionheart", "Halvern" }, { "vh100", "Halvern" }, { "gh100", "Halvern" },
    { "aor", "Halvern" },
    { "svt*", "Bastion" }, { "b-15", "Bastion" }, { "b15", "Bastion" }, { "portaflex", "Bastion" }, { "v4b", "Bastion" },
    { "800rb", "Galleon" }, { "400rb", "Galleon" },
    { "ac30*", "Lyra" }, { "ac 30", "Lyra" }, { "ac-30", "Lyra" }, { "ac15*", "Lyra" }, { "ac 15", "Lyra" },
    { "ac-15", "Lyra" }, { "ac10", "Lyra" }, { "top boost", "Lyra" }, { "night train", "Lyra" },
    { "jc120", "Sora" }, { "jc-120", "Sora" }, { "jc 120", "Sora" }, { "jc40", "Sora" }, { "jazz chorus", "Sora" },
    { "jcm*", "Monarch" }, { "jvm*", "Monarch" }, { "jmp*", "Monarch" }, { "jtm*", "Monarch" }, { "plexi", "Monarch" },
    { "dsl*", "Monarch" }, { "silver jubilee", "Monarch" }, { "2555*", "Monarch" }, { "1959slp", "Monarch" }, { "1959 slp", "Monarch" }, { "1959hw", "Monarch" },
    { "1987x", "Monarch" }, { "super lead", "Monarch" }, { "superlead", "Monarch" },
    { "rockerverb", "Saffron" }, { "thunderverb", "Saffron" }, { "tiny terror", "Saffron" },
    { "dual terror", "Saffron" }, { "or50", "Saffron" }, { "or120", "Saffron" }, { "or15", "Saffron" },
    { "th30", "Saffron" }, { "ad30", "Saffron" },
    { "ht-5*", "Darksun" }, { "ht5*", "Darksun" }, { "series one", "Darksun" }, { "artisan", "Darksun" },
    // the makers
    { "marshall", "Monarch" }, { "orange", "Saffron" }, { "peavey", "Talon" }, { "evh", "Rift" },
    { "mesa*", "Ironclad" }, { "boogie", "Ironclad" }, { "engl", "Stahl" }, { "diezel", "Falke" },
    { "soldano", "Aurum" }, { "bogner", "Wolfram" }, { "friedman", "Harlan" }, { "randall", "Rampart" },
    { "hiwatt", "Hawkmoor" }, { "dumble", "Oberon" }, { "two-rock", "Granite" }, { "two rock", "Granite" },
    { "tworock", "Granite" }, { "fender", "Ventura" }, { "laney", "Halvern" }, { "ampeg", "Bastion" },
    { "gallien", "Galleon" }, { "gallien-krueger", "Galleon" }, { "vox", "Lyra" }, { "roland", "Sora" },
    { "darkglass", "Abyssal" }, { "blackstar", "Darksun" },
    { "boss", "Kaze" }, { "ibanez", "Arata" }, { "maxon", "Arata" }, { "ehx", "Hudson" },
    { "electro-harmonix", "Hudson" }, { "electro harmonix", "Hudson" }, { "electroharmonix", "Hudson" },
    { "mxr", "Barrow" }, { "dunlop", "Barrow" }, { "zvex", "Zyvex" }, { "z.vex", "Zyvex" }, { "z-vex", "Zyvex" },
    { "walrus", "Narwhal" }, { "digitech", "Numera" }, { "strymon", "Strata" }, { "earthquaker", "Tremor" },
    { "earth quaker", "Tremor" }, { "eqd", "Tremor" }, { "mooer", "Minimo" }, { "behringer", "Brandt" },
    { "tc electronic", "Terra" }, { "tcelectronic", "Terra" }, { "fortin", "Obsidian" }, { "revv", "Obsidian" },
    { "horizon devices", "Obsidian" },
    // last: short or everyday words
    { "rat", "Vermin" }, { "twin", "Ventura" }, { "deluxe", "Ventura" }, { "gk", "Galleon" },
};

bool isAlnum(char c) { return isAlpha(c) || isDigit(c); }

// Whether `word` is in `text` (lowercase) with no letter or digit right before it, nor after it unless `prefix`
bool hasTerm(const std::string& text, std::string_view word, bool prefix)
{
    for (size_t at = text.find(word); at != std::string::npos; at = text.find(word, at + 1))
    {
        const size_t end = at + word.size();
        if ((at == 0 || !isAlnum(text[at - 1])) && (prefix || end >= text.size() || !isAlnum(text[end])))
            return true;
    }
    return false;
}

// The part of a path after its last '/' or '\\' (or '!', inside a zip), and where that separator is (0 if none)
std::string_view lastPart(std::string_view path, size_t& start)
{
    size_t at = path.find_last_of("/\\!");
    start = at == std::string_view::npos ? 0 : at;
    return at == std::string_view::npos ? path : path.substr(at + 1);
}

} // namespace

std::string_view makerInPath(std::string_view path)
{
    // the file name (without its extension), then up to three folders, nearest first; not the home folder's own
    // name or above it (a user called "rat"), which the UI leaves out (shortenHomePath())
    std::string_view rest = path;
    for (int part = 0; part < 4 && !rest.empty(); ++part)
    {
        size_t start = 0;
        std::string_view name = lastPart(rest, start);
        rest = rest.substr(0, start);
        if (part == 0)
            if (const size_t dot = name.find_last_of('.'); dot != std::string_view::npos && dot > 0)
                name = name.substr(0, dot);
        if (name == "~" || name.empty())
        {
            if (name == "~")
                break;
            continue;
        }
        std::string text = lowerAscii(name);
        for (char& c : text)
            if (c == '_' || c == '.')
                c = ' ';
        for (const MakerWord& entry : kMakerWords)
        {
            std::string_view word = entry.word;
            const bool prefix = !word.empty() && word.back() == '*';
            if (prefix)
                word.remove_suffix(1);
            if (hasTerm(text, word, prefix))
                return entry.maker;
        }
    }
    return {};
}

} // namespace xythos
