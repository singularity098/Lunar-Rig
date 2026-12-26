// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The Sampler's sample browser (src/state/SampleBrowser.*) on a zip or MPC expansion from anyone. The input is the
// archive's entry names, one per line; the target zips them (each holding its own name), so the fuzzer works on the
// names rather than on CRCs. Every level listed must name plain items only, each inside the archive.

#include "FuzzTarget.hpp"

#include "state/Library.hpp"
#include "state/SampleBrowser.hpp"

#include <miniz.h>

using namespace lunarrig;

namespace {

void walk(const std::string& top, const std::string& location, int depth)
{
    const std::optional<std::vector<SampleBrowserItem>> items = listSampleLocation(location);
    if (!items)
        return;
    FUZZ_CHECK(items->size() <= kMaxSampleBrowserItems);
    for (const SampleBrowserItem& item : *items)
    {
        FUZZ_CHECK(!item.name.empty() && item.name != "." && item.name != "..");
        FUZZ_CHECK(item.name.find('/') == std::string::npos && item.name.find('\\') == std::string::npos);
        FUZZ_CHECK(item.location.compare(0, top.size(), top) == 0);
        FUZZ_CHECK(item.kind != SampleBrowserItem::Kind::Archive); // archives in archives aren't opened
        if (item.kind == SampleBrowserItem::Kind::Sample)
        {
            FUZZ_CHECK(isSampleFileName(item.name));
            FUZZ_CHECK(sampleLocationOf(item.location) == normalizeSampleLocation(location));
        }
        else if (depth < 4)
        {
            FUZZ_CHECK(parentSampleLocation(item.location) == normalizeSampleLocation(location));
            walk(top, item.location, depth + 1);
        }
    }
}

} // namespace

LUNAR_RIG_FUZZ_TARGET(sample_archive)
{
    const std::string_view input(reinterpret_cast<const char*>(data), size);
    mz_zip_archive zip {};
    if (!mz_zip_writer_init_heap(&zip, 0, 0))
        return 0;
    for (size_t at = 0; at <= input.size();)
    {
        const size_t end = std::min(input.find('\n', at), input.size());
        const std::string name(input.substr(at, end - at));
        mz_zip_writer_add_mem(&zip, name.c_str(), name.data(), name.size(), 0); // miniz refuses some names: fine
        at = end + 1;
    }
    void* bytes = nullptr;
    size_t length = 0;
    if (mz_zip_writer_finalize_heap_archive(&zip, &bytes, &length))
    {
        const std::string archive =
            fuzz::writeScratchFile("fuzz.xpn", std::string_view(static_cast<const char*>(bytes), length));
        const std::string top = archive + "!/";
        walk(top, archive, 0);
    }
    mz_free(bytes); // (ours once it's finished)
    mz_zip_writer_end(&zip);
    return 0;
}
