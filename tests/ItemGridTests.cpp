// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "engine/BlockRegistry.hpp"
#include "ui/ItemGrid.hpp"

#include <doctest/doctest.h>

#include <set>
#include <string>

using namespace lunarrig;

TEST_CASE("item grid: one column while they fit, sections on rows of their own")
{
    ItemGrid grid;
    grid.layOut({ { nullptr, 3 } }, 500.0f);
    CHECK(grid.columns() == 1);
    CHECK(grid.height() == doctest::Approx(3 * 112.0f + 2 * 8.0f));
    CHECK(grid.y(2) == doctest::Approx(240.0f)); // no heading, no room for one

    // seven and four, two columns: 0 1 / 2 3 / 4 5 / 6 | 7 8 / 9 10
    grid.layOut({ { "Synthetic", 7 }, { "Sampled", 4 } }, 500.0f);
    CHECK(grid.columns() == 2);
    REQUIRE(grid.sections().size() == 2);
    CHECK(grid.y(0) == doctest::Approx(ItemGrid::kHeadingH));
    CHECK(grid.column(6) == 0);
    CHECK(grid.column(7) == 0); // a new row, though the one before had room
    CHECK(grid.column(8) == 1);
    CHECK(grid.y(7) == doctest::Approx(grid.sections()[1].y + ItemGrid::kHeadingH));
    CHECK(grid.sections()[1].y > grid.y(6) + ItemGrid::kItemH);
    CHECK(grid.height() == doctest::Approx(grid.y(10) + ItemGrid::kItemH));

    // an empty section isn't there
    grid.layOut({ { "Synthetic", 0 }, { "Sampled", 2 } }, 500.0f);
    CHECK(grid.sections().size() == 1);
}

TEST_CASE("item grid: the arrow keys go through every section")
{
    ItemGrid grid;
    grid.layOut({ { "Synthetic", 7 }, { "Sampled", 4 } }, 500.0f);
    CHECK(grid.step(0, 0, 1) == 2);
    CHECK(grid.step(5, 0, 1) == 6);  // nothing under it: the row's last
    CHECK(grid.step(6, 0, 1) == 7);  // into the next section
    CHECK(grid.step(8, 0, -1) == 6); // and back
    CHECK(grid.step(7, 0, -1) == 6);
    CHECK(grid.step(6, 1, 0) == 7);  // across goes in reading order
    CHECK(grid.step(0, 0, -1) == 0);
    CHECK(grid.step(0, -1, 0) == 0);
    CHECK(grid.step(10, 0, 1) == 10);
    CHECK(grid.step(10, 1, 0) == 10);
}

TEST_CASE("the synth page's sampled instruments are those made from recordings")
{
    std::set<std::string> sampled;
    for (const BlockDescriptor* type : BlockRegistry::builtin().types())
        if (type->sampled)
        {
            CHECK(type->category == Category::Synth);
            sampled.insert(type->typeId);
        }
    CHECK(sampled
          == std::set<std::string> { "trumpet", "saxophone", "violin", "piano", "harmonica", "xylophone", "banjo", "bass", "fart", "sampler" });
}
