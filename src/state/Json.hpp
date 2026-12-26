// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <nlohmann/json.hpp>

#include <string>
#include <string_view>

namespace lunarrig {

// JSON from and to outside goes through these, not json::parse() and dump().

// nlohmann::json copies, writes and compares nested values by recursion, so a few hundred KB of "[[[[..." overflow the
// stack and take the host down with them. Nothing we read nests more than a dozen levels.
constexpr int kMaxJsonDepth = 100;

inline bool jsonTooDeep(std::string_view text)
{
    int depth = 0;
    bool inString = false;
    for (size_t i = 0; i < text.size(); ++i)
    {
        const char c = text[i];
        if (inString)
        {
            if (c == '\\')
                ++i;
            else if (c == '"')
                inString = false;
        }
        else if (c == '"')
            inString = true;
        else if (c == '[' || c == '{')
        {
            if (++depth > kMaxJsonDepth)
                return true;
        }
        else if (c == ']' || c == '}')
            --depth;
    }
    return false;
}

// Throws json::exception for text that isn't JSON, or nests too deeply
inline nlohmann::json parseJson(std::string_view text)
{
    if (jsonTooDeep(text))
        throw nlohmann::json::other_error::create(501, "nested too deeply", nullptr);
    return nlohmann::json::parse(text);
}

// The same without exceptions: a discarded value then (is_discarded())
inline nlohmann::json tryParseJson(std::string_view text)
{
    if (jsonTooDeep(text))
        return nlohmann::json(nlohmann::json::value_t::discarded);
    return nlohmann::json::parse(text, nullptr, false);
}

// dump() throws at a string that isn't valid UTF-8 (a file name in an old encoding, on Linux), which nothing up the
// stack expects: here its bad bytes become U+FFFD
inline std::string dumpJson(const nlohmann::json& value, int indent = -1)
{
    return value.dump(indent, ' ', false, nlohmann::json::error_handler_t::replace);
}

} // namespace lunarrig
