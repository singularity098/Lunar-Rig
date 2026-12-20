// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Hum Eliminator's saved hum (its config's "learnt", from a project): taken by a new block at a few sample rates,
// then audio through it. It must never crash, and the output must stay finite; what the block saves again must be
// taken again.

#include "FuzzTarget.hpp"

#include "engine/BlockRegistry.hpp"
#include "engine/blocks/HumEliminatorBlock.hpp"

#include <cmath>
#include <vector>

using namespace xythos;

XYTHOS_FUZZ_TARGET(hum_profile)
{
    const nlohmann::json learnt = nlohmann::json::parse(data, data + size, nullptr, false);
    if (learnt.is_discarded())
        return 0;
    for (const double rate : { 48000.0, 44100.0 })
    {
        std::unique_ptr<Block> block = kHumEliminatorBlockDescriptor.create();
        constexpr uint32_t kFrames = 64;
        block->prepare(rate, kFrames);
        FUZZ_CHECK(block->configure(nlohmann::json { { kLearntKey, learnt } }));
        for (int p = 0; p < kHumEliminatorBlockDescriptor.numParams; ++p)
            block->setParam(p, kHumEliminatorBlockDescriptor.params[p].def);
        block->setParam(kHumParamLearning, 1.0f);
        std::vector<float> left(kFrames), right(kFrames);
        for (int buffer = 0; buffer < 40; ++buffer)
        {
            for (uint32_t i = 0; i < kFrames; ++i)
            {
                const double t = static_cast<double>(buffer * kFrames + i) / rate;
                left[i] = static_cast<float>(1e-3 * std::sin(2.0 * M_PI * 60.0 * t) + 3e-4 * std::sin(2.0 * M_PI * 1260.0 * t));
                right[i] = left[i];
            }
            float* io[2] = { left.data(), right.data() };
            block->process(io, 2, kFrames);
            for (uint32_t i = 0; i < kFrames; ++i)
                FUZZ_CHECK(std::isfinite(left[i]) && std::isfinite(right[i]) && std::abs(left[i]) < 10.0f);
        }
        const nlohmann::json again = block->learnt();
        if (again.is_null())
            continue;
        std::unique_ptr<Block> other = kHumEliminatorBlockDescriptor.create();
        other->prepare(rate, kFrames);
        FUZZ_CHECK(other->configure(nlohmann::json { { kLearntKey, again } }));
        FUZZ_CHECK(other->learnt().is_object());
    }
    return 0;
}
