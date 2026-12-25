// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <algorithm>
#include <utility>
#include <vector>

namespace lunarrig {

// Add Block's list of a category's blocks: items in rows of one or two, in reading order, in one section or more, each of
// those starting on a row of its own under a heading, with a divider between them (the Synth page: Synthetic, Sampled;
// owner, 2026-12-25). Where everything goes, and what the arrow keys reach.
class ItemGrid {
public:
    static constexpr float kItemH = 112.0f, kGap = 8.0f, kHeadingH = 28.0f, kDividerH = 17.0f;

    struct Section {
        const char* name; // null: no heading
        int first, count;
        float y; // of its heading, from the top of the list
    };

    // `sections`: their names and how many items each has (in the order of the items); one column of rows while they fit in
    // `height`, else two
    void layOut(const std::vector<std::pair<const char*, int>>& sections, float height)
    {
        fColumns = 1;
        place(sections);
        if (fHeight > height)
        {
            fColumns = 2;
            place(sections);
        }
    }

    int columns() const { return fColumns; }
    float height() const { return fHeight; }
    const std::vector<Section>& sections() const { return fSections; }

    int column(int item) const { return (item - section(item).first) % fColumns; }
    float y(int item) const
    {
        const Section& s = section(item);
        return s.y + (s.name ? kHeadingH : 0.0f) + ((item - s.first) / fColumns) * (kItemH + kGap);
    }

    // The item an arrow key moves to from `item`: across (dx) in reading order; up or down (dy) in the same column, into the
    // next section too, on a row with nothing there to its last item. `item` itself where there's nowhere to go
    int step(int item, int dx, int dy) const
    {
        const int count = fSections.empty() ? 0 : fSections.back().first + fSections.back().count;
        if (item < 0 || item >= count)
            return item;
        if (dy == 0)
            return std::clamp(item + dx, 0, count - 1);
        size_t at = static_cast<size_t>(&section(item) - fSections.data());
        const int col = column(item);
        int row = (item - fSections[at].first) / fColumns + dy;
        while (row < 0 || row >= rows(fSections[at]))
        {
            if (row < 0 ? at == 0 : at + 1 == fSections.size())
                return item;
            if (row < 0)
                row += rows(fSections[--at]);
            else
                row -= rows(fSections[at++]);
        }
        return fSections[at].first + std::min(row * fColumns + col, fSections[at].count - 1);
    }

private:
    int rows(const Section& s) const { return (s.count + fColumns - 1) / fColumns; }

    const Section& section(int item) const
    {
        for (const Section& s : fSections)
            if (item < s.first + s.count)
                return s;
        return fSections.back();
    }

    void place(const std::vector<std::pair<const char*, int>>& sections)
    {
        fSections.clear();
        float y = 0.0f;
        int first = 0;
        for (const auto& [name, count] : sections)
        {
            if (count <= 0)
                continue;
            if (!fSections.empty())
                y += kDividerH;
            fSections.push_back({ name, first, count, y });
            y += (name ? kHeadingH : 0.0f) + rows(fSections.back()) * (kItemH + kGap);
            first += count;
        }
        fHeight = std::max(0.0f, y - kGap);
    }

    std::vector<Section> fSections;
    int fColumns = 1;
    float fHeight = 0.0f;
};

} // namespace lunarrig
