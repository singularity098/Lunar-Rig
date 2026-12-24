// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Hum Eliminator's saved hum (its config's "learnt", from a project): taken by a new block at a few sample rates,
// then audio through it. It must never crash, and the output must stay finite; what the block saves again must be
// taken again. The same bytes are also read as a saved profile file (state/HumProfiles.*), whose learnt part goes the
// same way, and is stacked onto itself (stackHumLearnt()).

#include "FuzzTarget.hpp"

#include "engine/BlockRegistry.hpp"
#include "engine/blocks/HumEliminatorBlock.hpp"
#include "state/HumProfiles.hpp"

#include <cmath>
#include <vector>

using namespace lunarrig;

LUNAR_RIG_FUZZ_TARGET(hum_profile)
{
    nlohmann::json learnt = nlohmann::json::parse(data, data + size, nullptr, false);
    // a profile file: its learnt part (a file that isn't one gives nothing)
    if (const std::optional<nlohmann::json> profile = decodeHumProfile(std::string(reinterpret_cast<const char*>(data), size)))
    {
        FUZZ_CHECK(profile->is_object());
        (void)humProfileMains(*profile);
        learnt = *profile;
    }
    if (learnt.is_discarded())
        return 0;
    (void)humProfileLayers(learnt);
    // stacked onto itself
    {
        const int layers = humLearntLayers(learnt);
        const HumStack stack = stackHumLearnt(learnt, learnt);
        FUZZ_CHECK((layers == 0) == (stack.error == HumStack::Error::Invalid));
        if (stack.error == HumStack::Error::None)
            FUZZ_CHECK(humLearntLayers(stack.learnt) == stack.layers && stack.layers <= kHumMaxLayers
                       && stack.joined + stack.added == layers);
    }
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
        // and as the default profile, taken when the pedal is switched on
        std::unique_ptr<Block> pedal = kHumEliminatorBlockDescriptor.create();
        pedal->prepare(rate, kFrames);
        pedal->setDefaultLearnt(learnt, 3);
        pedal->resume();
        std::fill(left.begin(), left.end(), 1e-3f);
        float* io[1] = { left.data() };
        pedal->process(io, 1, kFrames);
        FUZZ_CHECK(pedal->defaultInUse() == 3 && pedal->learnt().is_object());
    }
    return 0;
}
