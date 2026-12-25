// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// features IN.f32 OUT.feat ...: 48 kHz mono floats in, NoteFeatures' values out (16-bit floats, kCount a hop), for
// training the note network (dataset.py builds this)

#include "engine/dsp/NoteFeatures.hpp"

#include <immintrin.h>

#include <cstdio>
#include <memory>
#include <vector>

int main(int argc, char** argv)
{
    using lunarrig::NoteFeatures;
    for (int a = 1; a + 1 < argc; a += 2)
    {
        std::FILE* in = std::fopen(argv[a], "rb");
        std::FILE* out = std::fopen(argv[a + 1], "wb");
        if (in == nullptr || out == nullptr)
            return 1;
        const auto features = std::make_unique<NoteFeatures>();
        features->prepare(48000.0);
        std::vector<uint16_t> halves(NoteFeatures::kCount);
        std::vector<float> block(4096);
        size_t n = 0;
        while ((n = std::fread(block.data(), 4, block.size(), in)) > 0)
            for (size_t i = 0; i < n; ++i)
                if (features->process(block[i]) && features->whole())
                {
                    const auto& values = features->compute();
                    for (size_t k = 0; k < halves.size(); ++k)
                        halves[k] = _cvtss_sh(values[k], 0);
                    std::fwrite(halves.data(), 2, halves.size(), out);
                }
        std::fclose(in);
        std::fclose(out);
    }
}
