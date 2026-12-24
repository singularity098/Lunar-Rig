// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunarrig {

// Each NAM model and cab IR gets a look of its own in the placeholder art, picked from its file's path, so two amps
// or two cabs side by side tell apart at a glance and a file looks the same wherever it appears (chain, library,
// presets). Plain data, no DPF, so the tests can check it.
//
// An empty key gives the generic look (the Add Block list, which has no file).

// The logos, shared by amps and cabs
enum Badge { BadgeNone, BadgeCircle, BadgeDiamond, BadgeBolt, BadgeStar, BadgePlate, BadgeTriangle, kBadges };

// Amps are always a wide head (owner, 2026-10-25; combos were dropped), in reds and oranges
struct AmpLook {
    enum Grille { Slats, Bars, Crosshatch, Perforated, Waves, Zigzag, kGrilles };

    static constexpr float kMinHue = -6.0f; // a crimson red
    static constexpr float kMaxHue = 32.0f; // an orange

    int knobs = 6;           // along the top panel, 3..7
    Grille grille = Slats;   // the pattern of the grille
    Badge badge = BadgeNone; // the logo on the grille
    float hue = 0.0f;        // the amp's colour, in degrees on the colour wheel (0 red, 30 orange); mostly red
    std::array<float, 7> turns { 0.55f, 0.4f, 0.65f, 0.5f, 0.35f, 0.6f, 0.45f }; // knob positions, 0..1
};

struct CabLook {
    enum Cone { Plain, Rim, Spokes, BigCap, kCones };
    enum Cloth { Bare, Diagonal, Vertical, kCloths };

    Cone cone = Plain;       // how each speaker is drawn
    Cloth cloth = Bare;      // lines of grille cloth behind the speakers
    Badge badge = BadgeNone; // the logo above the speakers
    bool corners = false;    // metal corner protectors
    float hue = 0.0f;        // shift of the cab colour, in degrees
};

AmpLook ampLook(std::string_view key);
CabLook cabLook(std::string_view key);

// The built-in images (BlockImages.hpp): the pedals rendered by tools/blender/decal_pedals.py ("apedal-<n>", each block
// type's; "pedal-<n>", the generic ones), and the amps and cabinets by gear_space.py (owner, 2026-12-23): amps, each
// as a head ("lhead-<n>"), a combo ("lcombo-<n>") and on a cabinet ("lstack-<n>"), a few on two ("lfull-<n>") or as a 2x12 combo too ("ltwin-<n>"), the same amp under
// the same number,
// and cabinets ("l<size>-<n>").

// The cabinets' sizes, in the picker's order: bass cabs, then guitar cabs
constexpr std::array<const char*, 9> kCabSizes { "1x10", "2x10", "4x10", "8x10", "1x15", "2x15", "1x12", "2x12", "4x12" };
constexpr int kBassCabSizes = 6;

// The part of an image id before its number ("l4x12-3" -> "l4x12"); "" if it has none
std::string_view imageKind(std::string_view id);

// The ids of one kind from `ids`, in their numbers' order ("l4x12-2" before "l4x12-10")
std::vector<std::string> imagesOfKind(const std::vector<std::string>& ids, std::string_view kind);

// The cab size a file's name gives, if it's one of kCabSizes ("Mesa 4X12 V30" -> "4x12"); else ""
std::string_view cabSizeInName(std::string_view name);

// The cab image an IR shows until the user picks another: picked from `ids` by `key` (the IR's content hash), so
// the same file always gets the same cab; among the cabs of the size its file name gives, if it gives one and there
// are some, else among the 4x12s. An empty key (no file) gets the first 4x12. "" if `ids` is empty.
std::string defaultCabImage(std::string_view key, std::string_view fileName, const std::vector<std::string>& ids);

// The built-in generic pedal images (resources/pedals/, BlockImages.hpp), "pedal-<n>": NAM pedal captures show one
// until the user picks another, and so do pedals without a photo of their own yet (owner, 2026-10-30). Picked from
// `ids` by `key` (a NAM file's content hash, or the block's typeId), so the same file or pedal always gets the same
// one; an empty key gets the first. "" if `ids` is empty.
std::string defaultPedalImage(std::string_view key, const std::vector<std::string>& ids);

// What says which amp a NAM model is of, so that every channel and setting of one amp shows the same amp (owner,
// 2026-12-23): the model its path names ("JCM800 Red.nam" and "jcm-800/Clean.nam": "jcm800"), in the file name or the
// nearest folders; else the file's name without what only says which channel or setting it is ("My Amp Green Crunch G7":
// "my amp"), else its folder's the same way; else `hash`. With "ivory " or "orange " before it when the path says so: those
// get a white and an orange amp (owner, 2026-12-24).
std::string ampKeyOf(std::string_view path, std::string_view hash);

// The amp a NAM amp model shows until the user picks another, by its ampKeyOf(): a head, or for a model of an amp with
// its cab a half stack, or a combo when `fileName` says it's one (comboInName(); its 2x12, "ltwin-<n>", if it has two): always the same amp (number) for the
// same key. An empty key gets the first. "" if `ids` has none.
// An amp image's ID as the UI shows it, so amps can be told apart in words (owner, 2026-12-23): "H3" for "lhead-3", a head,
// "C3" its combo, "S3" its half stack, "F3" its full stack, "T3" its 2x12 combo beside a 1x12 one; empty for anything else. A number is never used for another amp
std::string ampLabel(std::string_view id);
std::string defaultAmpImage(std::string_view ampKey, const std::vector<std::string>& ids);
std::string defaultStackImage(std::string_view ampKey, const std::vector<std::string>& ids, std::string_view fileName = {});

// The user's amp image picks (Settings::ampImages) are for the amp, not the file, so every channel and setting of it follows
// (owner, 2026-12-23): under "amp:" and "stack:" with its ampKeyOf(), for its models without and with their cab (`stack`).
// Picks from before that are under the file's own key (`fileKey`, its content hash) and hold until the amp gets one.
//
// The image picked for a model; one picked for the amp's other kind gives the same amp (number) as this one's. "" if none
std::string pickedAmpImage(const std::map<std::string, std::string>& picks, std::string_view ampKey, const std::string& fileKey, bool stack,
                           const std::vector<std::string>& ids, std::string_view fileName = {});
bool ampImagePicked(const std::map<std::string, std::string>& picks, std::string_view ampKey, const std::string& fileKey);
// Picks `id` for the amp, in place of what was picked before for any of its models with or without a cab; "" for none
void pickAmpImage(std::map<std::string, std::string>& picks, std::string_view ampKey, const std::string& fileKey, bool stack, const std::string& id);

// Whether a NAM file's name says it's a combo amp ("combo", "1x12", "2x12", "Twin", "Deluxe", "AC30"...)
bool comboInName(std::string_view name);

// The colour (0xRRGGBB) an amp's channel LED lights in (owner, 2026-12-23), from its file's path: the one its file name or
// folder names ("green", "red", "amber", "blue"...); else by what the name says of the sound: green for a clean one,
// amber for crunch, red for a lead; else green.
unsigned ampChannelColour(std::string_view path);
// Only the colour it names, if it names one
std::optional<unsigned> ampNamedColour(std::string_view path);

// The colours the user can light an amp's face in (owner, 2026-12-24), beside its own; Settings::ampColours keeps their names
struct AmpColour {
    const char* name;
    unsigned rgb;
};
constexpr std::array<AmpColour, 11> kAmpColours { {
    { "red", 0xff2a1e }, { "orange", 0xff6a22 }, { "amber", 0xffa028 }, { "yellow", 0xffdc3c }, { "green", 0x30e060 }, { "teal", 0x2fe0b4 },
    { "cyan", 0x35c8ff }, { "blue", 0x3f6cff }, { "purple", 0x9a4dff }, { "pink", 0xff5ab0 }, { "white", 0xf2f5ff },
} };
constexpr const char* kAmpColourOwn = "original"; // always the amp's own

// The colour an amp's face lights in: the user's `pick` (one of the above; "" or an unknown name: automatic), else the colour
// its file's path names (a "Red" one's face is red; owner, 2026-12-24), else its `own`
unsigned ampFaceColour(std::string_view pick, std::string_view path, unsigned own);
// Whether an amp image (its id) always lights in its own colour: the orange amps, with which others clash (owner, 2026-12-24:
// "they look hideous that way")
bool ampKeepsColour(std::string_view id);

} // namespace lunarrig
