// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

#include <string_view>
#include <vector>

namespace lunarrig {

// The list of block types the engine can create. The Add Block dialog, parameter names and preset loading
// all read from here. To add an effect: write its Block subclass and add its descriptor in BlockRegistry.cpp.
// Name shown in the Add Block dialog
const char* categoryName(Category category);
constexpr int kCategoryCount = static_cast<int>(Category::Wah) + 1;

class BlockRegistry {
public:
    explicit BlockRegistry(std::vector<const BlockDescriptor*> types);

    // The block types built into the plugin
    static const BlockRegistry& builtin();

    const BlockDescriptor* find(std::string_view typeId) const;
    const std::vector<const BlockDescriptor*>& types() const { return fTypes; }

private:
    std::vector<const BlockDescriptor*> fTypes;
};

// The global pedals' types (Params.hpp, GlobalPedal): the Hum Eliminator and Retune. Both are registered too (old
// chains with a Hum Eliminator block still read), but Add Block offers neither.
const BlockDescriptor& globalPedalType(int pedal);
// The pedal whose type this is, -1 if none
int globalPedalOf(const BlockDescriptor* type);

} // namespace lunarrig
