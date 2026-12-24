// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include <doctest/doctest.h>

#include "ui/FileLooks.hpp"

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
    CHECK(imageKind("4x12-3") == "4x12");
    CHECK(imageKind("1x10-12") == "1x10");
    CHECK(imageKind("nothing") == "");
    const std::vector<std::string> ids { "4x12-10", "2x12-1", "4x12-2", "4x12-1" };
    CHECK(imagesOfKind(ids, "4x12") == std::vector<std::string> { "4x12-1", "4x12-2", "4x12-10" });
    CHECK(imagesOfKind(ids, "1x10").empty());

}

TEST_CASE("the rendered cabinets: every image a size, numbered 1, 2, 3...")
{
    std::vector<std::string> all = cabIds();
    size_t count = 0;
    for (const char* size : kCabSizes)
    {
        const std::vector<std::string> sized = imagesOfKind(all, std::string("l") + size);
        for (size_t i = 0; i < sized.size(); ++i)
            CHECK(sized[i] == "l" + std::string(size) + "-" + std::to_string(i + 1));
        count += sized.size();
    }
    CHECK(count == all.size());
    REQUIRE_FALSE(imagesOfKind(all, "l4x12").empty());
    // a 4x12 for most IRs, the size its name gives for the rest
    for (int i = 0; i < 500; ++i)
    {
        const std::string key = "hash " + std::to_string(i);
        CHECK(imageKind(defaultCabImage(key, "Some IR", cabIds())) == "l4x12");
        if (!imagesOfKind(all, "l8x10").empty())
            CHECK(imageKind(defaultCabImage(key, "SVT 8x10", cabIds())) == "l8x10");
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
    CHECK(defaultCabImage("", "", ids) == "l4x12-1"); // no file

    // the same file always gets the same cab
    const std::string hash = "00112233445566778899aabbccddeeff";
    CHECK(defaultCabImage(hash, "Room", ids) == defaultCabImage(hash, "Room", ids));

    // spread over every 4x12; a size in the name keeps it to that size
    const std::vector<std::string> fours = imagesOfKind(ids, "l4x12");
    REQUIRE_FALSE(fours.empty());
    std::map<std::string, int> uses;
    for (int i = 0; i < 4000; ++i)
    {
        const std::string key = "hash " + std::to_string(i);
        ++uses[defaultCabImage(key, "Some IR", ids)];
        CHECK(imageKind(defaultCabImage(key, "Some 2x10 IR", ids)) == "l2x10");
    }
    CHECK(uses.size() == fours.size());
    for (const auto& [id, n] : uses)
    {
        CHECK(imageKind(id) == "l4x12");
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

namespace {

std::vector<std::string> ampIds()
{
    std::vector<std::string> ids;
    for (const auto& entry : std::filesystem::directory_iterator(LUNAR_RIG_AMP_IMAGES))
        if (entry.path().extension() == ".webp")
            ids.push_back(entry.path().stem().string());
    return ids;
}

} // namespace

TEST_CASE("the amp images: every amp a head, a combo and a half stack, numbered alike; a few a full stack or a 2x12")
{
    const std::vector<std::string> ids = ampIds();
    const size_t amps = imagesOfKind(ids, "lhead").size();
    CHECK(amps >= 24);
    const std::vector<std::string> fulls = imagesOfKind(ids, "lfull");
    for (const std::string& full : fulls)
        CHECK(std::find(ids.begin(), ids.end(), "lhead" + full.substr(full.find('-'))) != ids.end());
    const std::vector<std::string> twins = imagesOfKind(ids, "ltwin"); // a 2x12 combo beside the 1x12 one
    for (const std::string& twin : twins)
        CHECK(std::find(ids.begin(), ids.end(), "lcombo" + twin.substr(twin.find('-'))) != ids.end());
    CHECK(ids.size() == 3 * amps + fulls.size() + twins.size()); // and nothing else
    for (const char* kind : { "lhead", "lcombo", "lstack" })
    {
        const std::vector<std::string> some = imagesOfKind(ids, kind);
        REQUIRE(some.size() == amps);
        // the numbers have gaps, where an amp is gone, but every kind has the same ones
        const std::vector<std::string> heads = imagesOfKind(ids, "lhead");
        for (size_t i = 0; i < amps; ++i)
            CHECK(some[i] == kind + heads[i].substr(heads[i].find('-')));
    }
    for (const char* gone : { "lhead-2", "lhead-5", "lhead-6", "lhead-7", "lhead-8", "lhead-10", "lhead-11", "lhead-12", "lhead-14", "lhead-26" }) // (owner, 2026-12-23)
        CHECK(std::find(ids.begin(), ids.end(), gone) == ids.end());
}

TEST_CASE("an amp image's ID: a letter for what it is and the amp's number")
{
    CHECK(ampLabel("lhead-3") == "H3");
    CHECK(ampLabel("lcombo-14") == "C14");
    CHECK(ampLabel("lstack-1") == "S1");
    CHECK(ampLabel("lfull-24") == "F24");
    CHECK(ampLabel("l4x12-3").empty());
    CHECK(ampLabel("pedal-3").empty());
    CHECK(ampLabel("").empty());
}

TEST_CASE("an amp's channels and settings are the same amp")
{
    // by the model the path names, however it's written
    for (const char* path : { "~/NAM/JCM800 Green.nam", "~/NAM/JCM800 Red Lead G9.nam", "~/NAM/Marshall jcm-800 2203.nam",
                              "~/NAM/Marshall JCM_800/Clean.nam", "~/NAM/Packs.zip!/JCM800/Crunch.nam" })
    {
        CAPTURE(std::string(path));
        CHECK(ampKeyOf(path, "hash") == "jcm800");
    }
    CHECK(ampKeyOf("~/NAM/EVH 5150 III Blue.nam", "h") == "5150iii");
    CHECK(ampKeyOf("~/NAM/5150 Lead.nam", "h") == "5150");
    CHECK(ampKeyOf("~/NAM/Vox AC30 Top Boost.nam", "h") == ampKeyOf("~/NAM/ac 30 clean.nam", "h"));
    CHECK(ampKeyOf("~/NAM/Slow Blues.nam", "h") != "slo"); // not inside a longer word
    // by the name without what says which channel it is
    CHECK(ampKeyOf("~/NAM/Kraken V4 Green.nam", "1") == ampKeyOf("~/NAM/Kraken V4 Red Channel G10.nam", "2"));
    CHECK(ampKeyOf("~/NAM/Kraken Clean.nam", "1") != ampKeyOf("~/NAM/Hydra Clean.nam", "1"));
    // by its folder when that's all the name says; the file itself when nothing does
    CHECK(ampKeyOf("~/NAM/Kraken/Clean.nam", "1") == ampKeyOf("~/NAM/Kraken/Red 2.nam", "2"));
    CHECK(ampKeyOf("~/NAM/Clean.nam", "1") == "1");
    CHECK(ampKeyOf("~/NAM/Amp 1.nam", "1") == "1");
    CHECK(ampKeyOf("", "1") == "1");
    // gain amounts and other settings, however they're written
    for (const char* name : { "Kraken", "Kraken Gain 7", "Kraken Gain 7.5", "Kraken_G10_B5_M5_T5", "Kraken g6b5m5t5", "Kraken - Low Gain", "Kraken Green II",
                              "KrakenRed", "KrakenGreen5", "Kraken 75%", "Kraken +6dB", "Kraken gain at noon DI", "Kraken Red 2x12 SM57",
                              "Kraken Combo Lead ESR 0.0034", "kraken ch3 high-gain boosted TS9" })
    {
        CAPTURE(std::string(name));
        CHECK(ampKeyOf("~/NAM/" + std::string(name) + ".nam", "h") == "kraken");
    }
    CHECK(ampKeyOf("~/NAM/PowerWolf Red.nam", "h") == ampKeyOf("~/NAM/powerwolf green.nam", "h"));
    CHECK(ampKeyOf("~/NAM/Kraken 100 Red.nam", "h") != ampKeyOf("~/NAM/Kraken 200 Red.nam", "h"));

    const std::vector<std::string> ids = ampIds();
    CHECK(defaultAmpImage(ampKeyOf("~/NAM/JCM800 Green.nam", "1"), ids) == defaultAmpImage(ampKeyOf("~/NAM/JCM800 Red.nam", "2"), ids));
}

TEST_CASE("each NAM amp gets a head, with its cab a half stack or a combo of the same amp, spread over all of them")
{
    std::vector<std::string> ids = ampIds();
    const size_t amps = imagesOfKind(ids, "lhead").size();
    CHECK(defaultAmpImage("", ids) == "lhead-1");
    CHECK(defaultStackImage("", ids) == "lstack-1");
    CHECK(defaultStackImage("", ids, "Deluxe Reverb") == "lcombo-1");
    CHECK(defaultAmpImage("x", {}).empty());
    CHECK(defaultStackImage("x", { "lhead-1" }).empty());
    CHECK(defaultStackImage("x", { "lstack-1" }, "My Combo") == "lstack-1");
    std::vector<std::string> reversed(ids.rbegin(), ids.rend());
    std::map<std::string, int> uses;
    for (int i = 0; i < 4000; ++i)
    {
        const std::string key = "amp " + std::to_string(i);
        const std::string head = defaultAmpImage(key, ids);
        const std::string number = head.substr(head.find('-'));
        CHECK(imageKind(head) == "lhead");
        CHECK(defaultStackImage(key, ids, "Lead") == "lstack" + number);
        CHECK(defaultStackImage(key, ids, "AC30 Top Boost") == (number == "-29" ? "ltwin" : "lcombo") + number);
        CHECK(defaultAmpImage(key, reversed) == head);
        ++uses[head];
    }
    CHECK(uses.size() == amps);
    for (const auto& [id, n] : uses)
        CHECK(n > 4000 / static_cast<int>(amps) / 2);
}

TEST_CASE("the built-in models show the Magnetar, a combo")
{
    const std::string path = "builtin:/Magnetar 3844 Combo Red II.nam", name = "Magnetar 3844 Combo Red II";
    CHECK(defaultStackImage(ampKeyOf(path, "h"), ampIds(), name) == "ltwin-29"); // its 2x12 (owner, 2026-12-24)
    CHECK(defaultStackImage(ampKeyOf(path, "h"), ampIds(), "Magnetar 3844 1x12") == "lcombo-29");
    CHECK(ampLabel("ltwin-29") == "T29");
}

TEST_CASE("a file that says ivory gets a white amp, and one that says orange an orange one")
{
    const std::vector<std::string> ids = ampIds();
    const auto number = [&](const char* path) {
        const std::string key = ampKeyOf(path, "h"), head = defaultAmpImage(key, ids), n = head.substr(head.find('-') + 1);
        CHECK(defaultStackImage(key, ids, "Lead") == "lstack-" + n);
        CHECK(defaultStackImage(key, ids, "Combo") == "lcombo-" + n);
        return n;
    };
    const auto white = [&](const char* path) { const std::string n = number(path); return n == "19" || n == "22" || n == "33"; };
    for (const char* path : { "~/NAM/Ivory Clean.nam", "~/NAM/IVORY_Lead_G7.nam", "~/NAM/JCM800 Ivory.nam", "~/NAM/Ivory/Red Channel.nam",
                              "~/NAM/Kraken-ivory.nam", "~/NAM/Blonde Bassman.nam" })
    {
        CAPTURE(std::string(path));
        CHECK(white(path));
    }
    CHECK(ampKeyOf("~/NAM/Ivory Clean.nam", "1") == ampKeyOf("~/NAM/Ivory Red G7.nam", "2")); // one amp's channels
    CHECK(ampKeyOf("~/NAM/Orange Clean.nam", "1") == ampKeyOf("~/NAM/Orange Dirty.nam", "2"));
    for (const char* path : { "~/NAM/Orange OR120.nam", "~/NAM/Orange Clean.nam", "~/NAM/Rockerverb 50 Dirty.nam", "~/NAM/Orange/Crunch.nam" })
    {
        CAPTURE(std::string(path));
        CHECK(number(path) == "27");
    }
    // a channel's colour, and words with these in them
    CHECK(ampKeyOf("~/NAM/Kraken Orange Channel.nam", "h") == "kraken");
    CHECK(ampKeyOf("~/NAM/Kraken White.nam", "h") == "kraken");
    CHECK(ampKeyOf("~/NAM/Oranges.nam", "h") == "oranges");
}

TEST_CASE("an amp's face lights in its own colour, in the one its file names, or in the user's pick")
{
    constexpr unsigned own = 0x123456;
    CHECK(ampFaceColour("", "~/NAM/Kraken.nam", own) == own);
    CHECK(ampFaceColour("", "~/NAM/Kraken Clean.nam", own) == own); // the sound names no colour: only the channel light tells
    CHECK(ampFaceColour("", "~/NAM/Orange OR120.nam", own) == own); // a maker
    for (const char* path : { "~/NAM/Kraken Red G7.nam", "~/NAM/Kraken Green.nam", "~/NAM/KrakenBlue.nam", "~/NAM/Kraken Red/Crunch.nam",
                              "~/NAM/Kraken Purple Channel.nam" })
    {
        CAPTURE(std::string(path));
        REQUIRE(ampNamedColour(path));
        CHECK(ampFaceColour("", path, own) == ampChannelColour(path));
        CHECK(ampFaceColour("gone since", path, own) == ampChannelColour(path));
        CHECK(ampFaceColour(kAmpColourOwn, path, own) == own);
        for (const AmpColour& colour : kAmpColours)
            CHECK(ampFaceColour(colour.name, path, own) == colour.rgb);
    }
}

TEST_CASE("the orange amps keep their own light")
{
    for (const char* id : { "lhead-27", "lcombo-27", "lstack-27", "lfull-27" })
        CHECK(ampKeepsColour(id));
    for (const char* id : { "lhead-2", "lhead-7", "lhead-29", "l4x12-27", "pedal-27", "" })
        CHECK_FALSE(ampKeepsColour(id));
}

TEST_CASE("an amp image the user picks is every channel's and setting's of that amp")
{
    const std::vector<std::string> ids = ampIds();
    std::map<std::string, std::string> picks;
    const auto shown = [&](const char* name, bool stack = false) {
        const std::string path = "~/NAM/" + std::string(name) + ".nam";
        return pickedAmpImage(picks, ampKeyOf(path, name), name, stack, ids, name);
    };
    const auto pick = [&](const char* name, const std::string& id, bool stack = false) {
        pickAmpImage(picks, ampKeyOf("~/NAM/" + std::string(name) + ".nam", name), name, stack, id);
    };
    CHECK(shown("Kraken Red G7").empty());
    pick("Kraken Red G7", "lhead-3");
    CHECK(shown("Kraken Red G7") == "lhead-3");
    CHECK(shown("Kraken Green Gain 2") == "lhead-3");
    CHECK(shown("Hydra Green Gain 2").empty());
    // with its cab, the same amp
    CHECK(shown("Kraken Green 4x12", true) == "lstack-3");
    CHECK(shown("Kraken Green Combo", true) == "lcombo-3");
    // the last pick is the amp's, whichever of its files it's made on
    pick("Kraken Green 4x12", "lcombo-9", true);
    CHECK(shown("Kraken Red 4x12", true) == "lcombo-9");
    CHECK(shown("Kraken Red G7") == "lhead-9");
    CHECK(ampImagePicked(picks, ampKeyOf("~/NAM/Kraken Red G7.nam", "x"), "x"));
    // picks from before were a file's own: they hold until the amp has one
    picks["Hydra Lead"] = "lhead-4";
    CHECK(shown("Hydra Lead") == "lhead-4");
    CHECK(shown("Hydra Clean").empty());
    pick("Hydra Clean", "lhead-1");
    CHECK(shown("Hydra Lead") == "lhead-1");
    // an image that's gone counts for nothing
    pick("Hydra Lead", "lhead-2");
    CHECK(shown("Hydra Clean") == "");
    // reset, for them all
    pick("Hydra Lead", "");
    pick("Kraken Red G7", "");
    CHECK(shown("Hydra Clean").empty());
    CHECK(shown("Kraken Green 4x12", true).empty());
    CHECK(picks.empty());
}

TEST_CASE("an amp's channel LED: the colour its file names, else by the sound")
{
    constexpr unsigned green = 0x30e060, amber = 0xff9c1c, red = 0xff2418, blue = 0x3a86ff;
    CHECK(ampChannelColour("~/NAM/5150 III Green.nam") == green);
    CHECK(ampChannelColour("~/NAM/5150_III_RED_lead.nam") == red);
    CHECK(ampChannelColour("~/NAM/5150 III blue.nam") == blue);
    CHECK(ampChannelColour("~/NAM/JVM amber crunch.nam") == amber);
    CHECK(ampChannelColour("~/NAM/JVM Clean Red.nam") == red);     // the colour before the sound
    CHECK(ampChannelColour("~/NAM/JVM Red/Crunch.nam") == red);    // the folder's colour
    CHECK(ampChannelColour("~/NAM/JVM Red/Green.nam") == green);   // the file's first
    CHECK(ampChannelColour("~/NAM/JVM Orange Channel.nam") == amber);
    CHECK(ampChannelColour("~/NAM/KrakenRed G8.nam") == red);
    CHECK(ampChannelColour("~/NAM/MyAmpHighGain.nam") == red);
    // not a channel's colour
    CHECK(ampChannelColour("~/NAM/Orange Rockerverb Lead.nam") == red); // the maker
    CHECK(ampChannelColour("~/NAM/AC30 Alnico Blue Lead.nam") == red);  // the speaker
    CHECK(ampChannelColour("~/NAM/Blues Junior Lead.nam") == red);
    CHECK(ampChannelColour("~/NAM/Greenback Crunch.nam") == amber);
    // the sound, and green for a name that says nothing
    CHECK(ampChannelColour("~/NAM/Recto Clean.nam") == green);
    CHECK(ampChannelColour("~/NAM/JCM800 Crunch.nam") == amber);
    CHECK(ampChannelColour("~/NAM/SLO Lead.nam") == red);
    CHECK(ampChannelColour("~/NAM/My Amp.nam") == green);
    CHECK(ampChannelColour("") == green);
}
