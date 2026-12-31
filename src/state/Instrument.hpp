// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace lunarrig {

// What the user plays (Settings > Instrument): the strings and tuning the fretboard is drawn with

using OpenStrings = std::vector<int>; // the open strings' MIDI notes, lowest string first

struct Tuning {
    const char* name;
    OpenStrings strings;
};

struct Instrument {
    const char* id;    // in settings.json
    const char* name;
    std::vector<Tuning> tunings; // the first one is its standard tuning

    const OpenStrings& standard() const { return tunings.front().strings; }
};

// How far a string can be tuned (MIDI)
inline constexpr int kOpenStringMin = 12, kOpenStringMax = 84;

inline const std::array<Instrument, 4>& instruments()
{
    static const std::array<Instrument, 4> all { {
        { "guitar6", "6-string guitar",
          {
              { "Standard", { 40, 45, 50, 55, 59, 64 } },
              { "Half step down", { 39, 44, 49, 54, 58, 63 } },
              { "Whole step down", { 38, 43, 48, 53, 57, 62 } },
              { "Drop D", { 38, 45, 50, 55, 59, 64 } },
              { "Drop C#", { 37, 44, 49, 54, 58, 63 } },
              { "Drop C", { 36, 43, 48, 53, 57, 62 } },
              { "Drop B", { 35, 42, 47, 52, 56, 61 } },
              { "DADGAD", { 38, 45, 50, 55, 57, 62 } },
              { "Open D", { 38, 45, 50, 54, 57, 62 } },
              { "Open E", { 40, 47, 52, 56, 59, 64 } },
              { "Open G", { 38, 43, 50, 55, 59, 62 } },
          } },
        { "guitar7", "7-string guitar",
          {
              { "Standard", { 35, 40, 45, 50, 55, 59, 64 } },
              { "Half step down", { 34, 39, 44, 49, 54, 58, 63 } },
              { "Whole step down", { 33, 38, 43, 48, 53, 57, 62 } },
              { "Drop A", { 33, 40, 45, 50, 55, 59, 64 } },
              { "Drop G#", { 32, 39, 44, 49, 54, 58, 63 } },
              { "Drop G", { 31, 38, 43, 48, 53, 57, 62 } },
          } },
        { "bass4", "4-string bass",
          {
              { "Standard", { 28, 33, 38, 43 } },
              { "Half step down", { 27, 32, 37, 42 } },
              { "Whole step down", { 26, 31, 36, 41 } },
              { "Drop D", { 26, 33, 38, 43 } },
              { "Drop C", { 24, 31, 36, 41 } },
              { "BEAD", { 23, 28, 33, 38 } },
          } },
        { "bass5", "5-string bass",
          {
              { "Standard", { 23, 28, 33, 38, 43 } },
              { "Half step down", { 22, 27, 32, 37, 42 } },
              { "Whole step down", { 21, 26, 31, 36, 41 } },
              { "Drop A", { 21, 28, 33, 38, 43 } },
              { "High C", { 28, 33, 38, 43, 48 } },
          } },
    } };
    return all;
}

// The instrument with this id; the 6-string for one that isn't known
inline const Instrument& instrumentNamed(std::string_view id)
{
    for (const Instrument& instrument : instruments())
        if (id == instrument.id)
            return instrument;
    return instruments().front();
}

// Whether these can be the open strings of the instrument
inline bool validStrings(const Instrument& instrument, const OpenStrings& strings)
{
    return strings.size() == instrument.standard().size()
           && std::all_of(strings.begin(), strings.end(),
                          [](int note) { return note >= kOpenStringMin && note <= kOpenStringMax; });
}

// The tuning's name on the instrument, "Custom" when it's none of its list
inline std::string tuningName(const Instrument& instrument, const OpenStrings& strings)
{
    for (const Tuning& tuning : instrument.tunings)
        if (tuning.strings == strings)
            return tuning.name;
    return "Custom";
}

} // namespace lunarrig
