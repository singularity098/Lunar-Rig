// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The chain's file route between UI and DSP (state/ChainExchange.hpp)

#include <doctest/doctest.h>

#include "state/ChainExchange.hpp"

using namespace lunarrig;

TEST_CASE("chain exchange: an edit made while the DSP builds the one before isn't lost")
{
    constexpr uint32_t kId = 16000001;
    removeChainExchange(kId);
    bool busy = true;
    CHECK_FALSE(takeChainEdit(kId, busy));
    CHECK_FALSE(busy);
    CHECK_FALSE(readLatestChain(kId));

    REQUIRE(writeChainEdit(kId, "first"));
    CHECK(readLatestChain(kId) == "first");
    CHECK(takeChainEdit(kId, busy) == "first");
    CHECK(readLatestChain(kId) == "first"); // being built: still the newest there is
    REQUIRE(writeChainEdit(kId, "second"));
    CHECK(readLatestChain(kId) == "second");

    // the DSP's done with the first: what it runs goes in its own file, and doesn't hide the second
    REQUIRE(writeChainExchange(kId, "first"));
    finishChainEdit(kId);
    CHECK(readChainExchange(kId) == "first");
    CHECK(readLatestChain(kId) == "second");
    CHECK(takeChainEdit(kId, busy) == "second");
    REQUIRE(writeChainExchange(kId, "second"));
    finishChainEdit(kId);
    CHECK_FALSE(takeChainEdit(kId, busy)); // once only
    CHECK_FALSE(busy);
    CHECK(readLatestChain(kId) == "second");

    // edits not taken yet: only the last counts
    REQUIRE(writeChainEdit(kId, "third"));
    REQUIRE(writeChainEdit(kId, "fourth"));
    CHECK(takeChainEdit(kId, busy) == "fourth");

    // another chain takes over (a footswitch's preset): the edit of the one before doesn't come after it
    REQUIRE(writeChainEdit(kId, "fifth"));
    REQUIRE(writeChainExchange(kId, "preset"));
    discardChainEdit(kId);
    finishChainEdit(kId);
    CHECK_FALSE(takeChainEdit(kId, busy));
    CHECK(readLatestChain(kId) == "preset");

    removeChainExchange(kId);
    CHECK_FALSE(readLatestChain(kId));
}
