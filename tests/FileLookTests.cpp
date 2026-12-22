// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "ui/FileLooks.hpp"
#include "ui/PedalFaces.hpp"

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

using namespace lunarrig;

namespace {

// File paths like a library's, different for each n
std::string fakePath(int n) { return "/home/me/Guitar/Models/Amp " + std::to_string(n) + ".nam"; }

auto ampKey(const AmpLook& look) { return std::tuple(look.knobs, look.grille, look.badge); }
auto cabKey(const CabLook& look)
{
    return std::tuple(look.cone, look.cloth, look.badge, look.corners);
}

} // namespace

TEST_CASE("no file gets the generic look")
{
    const AmpLook amp = ampLook("");
    CHECK(amp.knobs == 6);
    CHECK(amp.grille == AmpLook::Slats);
    CHECK(amp.badge == BadgeNone);
    CHECK(amp.hue == 0.0f);
    const CabLook cab = cabLook("");
    CHECK(cab.cone == CabLook::Plain);
    CHECK(cab.badge == BadgeNone);
    CHECK(cab.hue == 0.0f);
}

TEST_CASE("a file always gets the same look")
{
    // fixed values: a change here changes how everyone's files look
    const char* path = "/home/me/Guitar/Models/Plexi.nam";
    const AmpLook amp = ampLook(path);
    CHECK(amp.knobs == 5);
    CHECK(amp.grille == AmpLook::Crosshatch);
    CHECK(amp.badge == BadgeStar);
    CHECK(amp.hue == doctest::Approx(0.99096f).epsilon(1e-4));
    const CabLook cab = cabLook(path);
    CHECK(cab.cone == CabLook::BigCap);
    CHECK(cab.cloth == CabLook::Vertical);
    CHECK(cab.badge == BadgeStar);
    CHECK_FALSE(cab.corners);
    CHECK(cab.hue == doctest::Approx(-8.5296f).epsilon(1e-4));
    CHECK(cabKey(cabLook(path)) == cabKey(cab));
}

TEST_CASE("looks stay in range and use every option")
{
    std::set<int> knobs, grilles, badges, cones, cloths, cabBadges, corners;
    int reds = 0, oranges = 0;
    for (int n = 0; n < 500; ++n)
    {
        const AmpLook amp = ampLook(fakePath(n));
        CHECK(amp.knobs >= 3);
        CHECK(amp.knobs <= 7);
        // reds and oranges, mostly red
        CHECK(amp.hue >= AmpLook::kMinHue);
        CHECK(amp.hue <= AmpLook::kMaxHue);
        reds += amp.hue < 15.0f ? 1 : 0;
        oranges += amp.hue >= 22.0f ? 1 : 0;
        for (const float turn : amp.turns)
        {
            CHECK(turn >= 0.0f);
            CHECK(turn <= 1.0f);
        }
        knobs.insert(amp.knobs);
        grilles.insert(amp.grille);
        badges.insert(amp.badge);

        const CabLook cab = cabLook(fakePath(n));
        CHECK(cab.hue >= -60.0f);
        CHECK(cab.hue <= 60.0f);
        cones.insert(cab.cone);
        cloths.insert(cab.cloth);
        cabBadges.insert(cab.badge);
        corners.insert(cab.corners);
    }
    CHECK(knobs.size() == 5);
    CHECK(grilles.size() == AmpLook::kGrilles);
    CHECK(badges.size() == kBadges);
    CHECK(reds > 300);
    CHECK(oranges > 50);
    CHECK(cones.size() == CabLook::kCones);
    CHECK(cloths.size() == CabLook::kCloths);
    CHECK(cabBadges.size() == kBadges);
    CHECK(corners.size() == 2);
}

TEST_CASE("files in a library mostly look different")
{
    // 210 amp shapes and 168 cab shapes (before colour and knob positions): among 40 files few should share one
    std::set<decltype(ampKey(AmpLook()))> amps;
    std::set<decltype(cabKey(CabLook()))> cabs;
    for (int n = 0; n < 40; ++n)
    {
        amps.insert(ampKey(ampLook(fakePath(n))));
        cabs.insert(cabKey(cabLook(fakePath(n))));
    }
    CHECK(amps.size() >= 36);
    CHECK(cabs.size() >= 32);
}

namespace {

// The built-in cab images' ids, as resources/cabs/ has them
std::vector<std::string> cabIds()
{
    std::vector<std::string> ids;
    for (const auto& entry : std::filesystem::directory_iterator(LUNAR_RIG_CAB_IMAGES))
        if (entry.path().extension() == ".webp")
            ids.push_back(entry.path().stem().string());
    return ids;
}

} // namespace

TEST_CASE("cab image ids: sizes, and in their numbers' order")
{
    CHECK(cabImageSize("4x12-3") == "4x12");
    CHECK(cabImageSize("1x10-12") == "1x10");
    CHECK(cabImageSize("nothing") == "");
    const std::vector<std::string> ids { "4x12-10", "2x12-1", "4x12-2", "4x12-1" };
    CHECK(cabImagesOfSize(ids, "4x12") == std::vector<std::string> { "4x12-1", "4x12-2", "4x12-10" });
    CHECK(cabImagesOfSize(ids, "1x10").empty());

}

TEST_CASE("the rendered cabinets: every image a size, numbered 1, 2, 3...")
{
    std::vector<std::string> all = cabIds();
    size_t count = 0;
    for (const char* size : kRenderedCabSizes)
    {
        const std::vector<std::string> sized = cabImagesOfSize(all, std::string("r") + size);
        for (size_t i = 0; i < sized.size(); ++i)
            CHECK(sized[i] == "r" + std::string(size) + "-" + std::to_string(i + 1));
        count += sized.size();
    }
    CHECK(count == all.size());
    REQUIRE_FALSE(cabImagesOfSize(all, "r4x12").empty());
    // a 4x12 for most IRs, the size its name gives for the rest
    for (int i = 0; i < 500; ++i)
    {
        const std::string key = "hash " + std::to_string(i);
        CHECK(cabImageSize(defaultCabImage(key, "Some IR", cabIds())) == "r4x12");
        if (!cabImagesOfSize(all, "r8x10").empty())
            CHECK(cabImageSize(defaultCabImage(key, "SVT 8x10", cabIds())) == "r8x10");
    }
}

TEST_CASE("the cab size in a file's name")
{
    CHECK(cabSizeInName("Mesa 4x12 V30 SM57") == "4x12");
    CHECK(cabSizeInName("ampeg_8X10") == "8x10"); // the rendered cabinets have it
    CHECK(cabSizeInName("Ampeg 3X10") == "");     // not a size we have images of
    CHECK(cabSizeInName("Ampeg 4X10 bass") == "4x10");
    CHECK(cabSizeInName("1x12-Blue") == "1x12");
    CHECK(cabSizeInName("V30 112") == "");
    CHECK(cabSizeInName("14x12") == "");        // part of a longer number
    CHECK(cabSizeInName("2x120") == "");
    CHECK(cabSizeInName("") == "");
}

TEST_CASE("each IR gets a 4x12 cab image from its hash, or one of the size its name gives")
{
    const std::vector<std::string> ids = cabIds();
    REQUIRE_FALSE(ids.empty());
    CHECK(defaultCabImage("", "", {}).empty());
    CHECK(defaultCabImage("", "", ids) == "r4x12-1"); // no file

    // the same file always gets the same cab
    const std::string hash = "00112233445566778899aabbccddeeff";
    CHECK(defaultCabImage(hash, "Room", ids) == defaultCabImage(hash, "Room", ids));

    // spread over every 4x12; a size in the name keeps it to that size
    const std::vector<std::string> fours = cabImagesOfSize(ids, "r4x12");
    REQUIRE_FALSE(fours.empty());
    std::map<std::string, int> uses;
    for (int i = 0; i < 4000; ++i)
    {
        const std::string key = "hash " + std::to_string(i);
        ++uses[defaultCabImage(key, "Some IR", ids)];
        CHECK(cabImageSize(defaultCabImage(key, "Some 2x10 IR", ids)) == "r2x10");
    }
    CHECK(uses.size() == fours.size());
    for (const auto& [id, n] : uses)
    {
        CHECK(cabImageSize(id) == "r4x12");
        CHECK(n > 4000 / static_cast<int>(fours.size()) / 3);
    }
}

TEST_CASE("each NAM pedal gets a generic pedal image from its hash, spread over all of them")
{
    std::vector<std::string> ids;
    for (const auto& entry : std::filesystem::directory_iterator(LUNAR_RIG_PEDAL_IMAGES))
        if (entry.path().extension() == ".webp" && entry.path().stem().string().starts_with("pedal-"))
            ids.push_back(entry.path().stem().string());
    REQUIRE(ids.size() >= 49);
    CHECK(defaultPedalImage("", {}).empty());
    CHECK(defaultPedalImage("", ids) == "pedal-1");

    // the same file always gets the same pedal, whatever order the ids come in
    const std::string hash = "00112233445566778899aabbccddeeff";
    std::vector<std::string> reversed(ids.rbegin(), ids.rend());
    CHECK(defaultPedalImage(hash, ids) == defaultPedalImage(hash, reversed));
    // pinned: changing the pick (or the ids' order) changes how everyone's pedals look
    CHECK(defaultPedalImage(hash, ids) == "pedal-14");

    std::map<std::string, int> uses;
    for (int i = 0; i < 10000; ++i)
        ++uses[defaultPedalImage("hash " + std::to_string(i), ids)];
    CHECK(uses.size() == ids.size());
    for (const auto& [id, n] : uses)
        CHECK(n > 10000 / static_cast<int>(ids.size()) / 3);
}

TEST_CASE("a NAM file's name says whether it's a combo")
{
    CHECK(comboInName("Fender Twin Reverb Clean"));
    CHECK(comboInName("AC30 Top Boost"));
    CHECK(comboInName("My Combo"));
    CHECK(comboInName("Blues Junior 1x12 SM57"));
    CHECK_FALSE(comboInName("JCM800 4x12"));
    CHECK_FALSE(comboInName("Plexi full rig"));
    CHECK_FALSE(comboInName("Twinkle")); // not inside a longer word
}

TEST_CASE("a NAM file's name suggests its amp style")
{
    CHECK(ampStyleInName("Fender Twin Clean") == kAmpClean);
    CHECK(ampStyleInName("JC-120 jazz warm") == kAmpJazz);
    CHECK(ampStyleInName("JCM800") == kAmpHighGain);
    CHECK(ampStyleInName("Roland JC 120") == kAmpJazz);
    CHECK(ampStyleInName("Plexi Crunch") == kAmpCrunch);
    CHECK(ampStyleInName("AC30 edge of breakup") == kAmpCrunch);
    CHECK(ampStyleInName("JCM800 Lead") == kAmpHighGain);
    CHECK(ampStyleInName("5150 Djent Chug") == kAmpExtreme);
    CHECK(ampStyleInName("Recto Modern Clean") == kAmpClean); // a heavy amp's clean channel is clean
    CHECK(ampStyleInName("Some Amp Gain 2") == kAmpClean);
    CHECK(ampStyleInName("Some Amp G10") == kAmpExtreme);
    CHECK(ampStyleInName("Some Amp gain_7") == kAmpHighGain);
    CHECK(ampStyleInName("My Amp") == 0u);
    CHECK(ampStyleInName("Pleads") == 0u); // not inside a longer word
}

TEST_CASE("each NAM amp gets a rendered Darksun head from its hash, matching the style its name suggests")
{
    std::vector<std::string> all, heads;
    for (const auto& entry : std::filesystem::directory_iterator(LUNAR_RIG_AMP_IMAGES))
        if (entry.path().extension() == ".webp")
            all.push_back(entry.path().stem().string());
    for (const std::string& id : all)
        if (id.starts_with("darksun-") || id.starts_with("head-"))
            heads.push_back(id);
    REQUIRE(heads.size() >= 6);
    CHECK(defaultAmpImage("", "x", all) == "darksun-1");
    for (const std::string& id : heads)
        CHECK(ampImageStyle(id) != 0u);
    std::map<std::string, int> uses;
    for (int i = 0; i < 2000; ++i)
    {
        const std::string key = "hash " + std::to_string(i);
        const std::string id = defaultAmpImage(key, "My Amp", all);
        CHECK((id.starts_with("darksun-") || id.starts_with("head-"))); // never an old photo or a half stack
        ++uses[id];
        CHECK((ampImageStyle(defaultAmpImage(key, "Brutal Djent", all)) & kAmpExtreme) != 0u);
        CHECK((ampImageStyle(defaultAmpImage(key, "Twin Clean", all)) & kAmpClean) != 0u);
        CHECK((ampImageStyle(defaultAmpImage(key, "Jazz", all)) & kAmpJazz) != 0u);
    }
    CHECK(uses.size() == heads.size());
}

TEST_CASE("with rendered ones, an amp with its cab gets a rendered half stack, or a combo when its name says so")
{
    std::vector<std::string> all;
    for (const auto& entry : std::filesystem::directory_iterator(LUNAR_RIG_AMP_IMAGES))
        if (entry.path().extension() == ".webp")
            all.push_back(entry.path().stem().string());
    REQUIRE(std::count_if(all.begin(), all.end(), [](const std::string& id) { return id.starts_with("dsstack-"); })
            >= 6);
    REQUIRE(std::count_if(all.begin(), all.end(), [](const std::string& id) { return id.starts_with("dscombo-"); })
            >= 6);
    CHECK(defaultStackImage("", all) == "dsstack-1");
    CHECK(defaultStackImage("", all, "Deluxe Reverb") == "dscombo-1");
    std::map<std::string, int> stacks, combos;
    for (int i = 0; i < 2000; ++i)
    {
        ++stacks[defaultStackImage("hash " + std::to_string(i), all, "JCM800 Lead")];
        ++combos[defaultStackImage("hash " + std::to_string(i), all, "AC30 Top Boost")];
    }
    for (const auto& [id, n] : stacks)
        CHECK((id.starts_with("dsstack-") || id.starts_with("hstack-")));
    for (const auto& [id, n] : combos)
        CHECK((id.starts_with("dscombo-") || id.starts_with("combo-")));
    CHECK(defaultStackImage("", { "head-1", "darksun-2" }).empty());
    CHECK(stacks.size() >= 6);
    CHECK(combos.size() >= 6);
}

namespace {

std::vector<std::string> imageIdsIn(const char* dir)
{
    std::vector<std::string> ids;
    for (const auto& entry : std::filesystem::directory_iterator(dir))
        if (entry.path().extension() == ".webp")
            ids.push_back(entry.path().stem().string());
    return ids;
}

} // namespace

TEST_CASE("the maker a NAM model's or IR's path names, by a real brand or model")
{
    CHECK(makerInPath("/x/Marshall JCM800 Lead.nam") == "Monarch");
    CHECK(makerInPath("~/NAM/Amps/JCM800_2203_Crunch.nam") == "Monarch");
    CHECK(makerInPath("~/NAM/Mesa Boogie/Lead Channel.nam") == "Ironclad");   // a folder
    CHECK(makerInPath("~/NAM/Mesa Boogie/Marshall JVM OD1.nam") == "Monarch");   // the file name before its folders
    CHECK(makerInPath("~/NAM/Recto Modern G7.nam") == "Ironclad");
    CHECK(makerInPath("~/NAM/EVH 5150 III Red.nam") == "Rift");                 // the model before "5150"
    CHECK(makerInPath("~/NAM/5150 Lead.nam") == "Talon");
    CHECK(makerInPath("~/NAM/6505+ Rhythm.nam") == "Talon");
    CHECK(makerInPath("~/NAM/Marshall Guv'nor.nam") == "Monarch");              // a pedal by a maker with amps
    // pedal makers have no gear of ours (owner, 2026-12-10: alien pedals only), so they name none, and don't hide
    // an amp named after them
    CHECK(makerInPath("~/NAM/Boss HM-2 Full.nam").empty());
    CHECK(makerInPath("~/NAM/Pedals/TS9 Tight.nam").empty());
    CHECK(makerInPath("~/NAM/TS9 into 5150.nam") == "Talon");
    CHECK(makerInPath("~/IRs/Ampeg SVT 8x10 SM57.wav") == "Bastion");
    CHECK(makerInPath("~/IRs/Vox AC30 2x12.wav") == "Lyra");
    CHECK(makerInPath("~/IRs/Fender Twin Reverb.wav") == "Ventura");
    CHECK(makerInPath("~/NAM/Blackstar HT-5.nam") == "Darksun");
    CHECK(makerInPath("~/NAM/Darkglass B7K.nam") == "Abyssal");
    CHECK(makerInPath("~/NAM/Engl Powerball.nam") == "Stahl");
    CHECK(makerInPath("~/NAM/Diezel VH4 Ch3.nam") == "Falke");
    CHECK(makerInPath("~/NAM/Soldano SLO-100.nam") == "Aurum");
    CHECK(makerInPath("~/NAM/Packs.zip!/Orange Rockerverb/Dirty.nam") == "Saffron");   // inside a zip
    // nothing a maker's: words inside others, the home folder, numbers that go on
    CHECK(makerInPath("~/NAM/My Amp Clean.nam").empty());
    CHECK(makerInPath("~/NAM/Ratio Test.nam").empty());
    CHECK(makerInPath("~/NAM/Slow Blues.nam").empty());
    CHECK(makerInPath("~/NAM/B150 Heavy.nam").empty());
    CHECK(makerInPath("~/rat/a/b/c/Lead.nam").empty());              // the file and three folders only
    CHECK(makerInPath("").empty());
}

TEST_CASE("a NAM model or IR naming a real maker gets one of ours after it, the same one each time")
{
    const std::vector<std::string> amps = imageIdsIn(LUNAR_RIG_AMP_IMAGES);
    const std::vector<std::string> cabs = imageIdsIn(LUNAR_RIG_CAB_IMAGES);
    const std::vector<std::string> pedals = imageIdsIn(LUNAR_RIG_PEDAL_IMAGES);
    const auto makerOf = [](const std::string& id) {
        const char* maker = gearMaker(id.c_str());
        return std::string(maker != nullptr ? maker : "");
    };
    for (int i = 0; i < 200; ++i)
    {
        const std::string key = "hash " + std::to_string(i);
        // heads: the maker before the style
        CHECK(makerOf(defaultAmpImage(key, "JCM800 Clean", amps, "Monarch", gearMaker)) == "Monarch");
        CHECK(makerOf(defaultAmpImage(key, "Lead", amps, "Darksun", gearMaker)) == "Darksun");
        // half stacks, and combos for a combo; a maker without combos gives its half stack
        CHECK(makerOf(defaultStackImage(key, amps, "Lead", "Ironclad", gearMaker)) == "Ironclad");
        const std::string vox = defaultStackImage(key, amps, "AC30 Top Boost", "Lyra", gearMaker);
        CHECK(makerOf(vox) == "Lyra");
        CHECK(cabImageSize(vox) == "combo");
        CHECK(makerOf(defaultStackImage(key, amps, "Combo", "Aurum", gearMaker)) == "Aurum");
        // cabinets of that maker, of the size the name gives if it has one
        const std::string svt = defaultCabImage(key, "SVT 8x10", cabs, "Bastion", gearMaker);
        CHECK(makerOf(svt) == "Bastion");
        // the same file, the same image
        CHECK(defaultAmpImage(key, "Lead", amps, "Monarch", gearMaker)
              == defaultAmpImage(key, "Lead", amps, "Monarch", gearMaker));
        // a maker with none of that kind changes nothing
        CHECK(defaultAmpImage(key, "Lead", amps, "Sora", gearMaker)
              == defaultAmpImage(key, "Lead", amps));
        CHECK(defaultCabImage(key, "Cab", cabs, "Nobody", gearMaker) == defaultCabImage(key, "Cab", cabs));
    }
    // every maker the names give is one of ours that has gear (heads, combos, cabinets or half stacks)
    std::set<std::string> ours;
    for (const auto* ids : { &amps, &cabs, &pedals })
        for (const std::string& id : *ids)
            if (const char* maker = gearMaker(id.c_str()))
                ours.insert(maker);
    for (const char* name : { "Marshall", "Orange", "Peavey", "EVH", "Mesa", "Engl", "Diezel", "Soldano", "Bogner",
                              "Friedman", "Randall", "Hiwatt", "Dumble", "Two-Rock", "Fender", "Laney", "Ampeg",
                              "Gallien", "Vox", "Roland", "Darkglass", "Blackstar", "Guv'nor", "B7K" })
    {
        CAPTURE(name);
        const std::string maker(makerInPath(name));
        CHECK(ours.count(maker) == 1);
    }
}
