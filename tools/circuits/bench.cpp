// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// circuit-bench <pedal> <drive 0..1> <tone 0..1> <in.f64> <out.f64>: one of DriveCircuits.hpp's pedals alone, at 4 x
// 48 kHz, volts in and volts out. Prints the share of a CPU core it took. Built and run by compare.py.

#include "engine/blocks/DriveCircuits.hpp"
#include "engine/dsp/Oversampler.hpp"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

using namespace lunarrig;
using namespace lunarrig::drives;

namespace {

constexpr double kRate = 4 * 48000.0;

template <typename T>
void run(T& circuit, std::vector<double>& x)
{
    circuit.rest();
    Oversampler4x os;
    os.prepare();
    const auto start = std::chrono::steady_clock::now();
    for (double& v : x)
        v = os.process(static_cast<float>(v), [&](float s) { return static_cast<float>(circuit.process(0, s)); });
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("%.2f\n", 100.0 * seconds / (static_cast<double>(x.size()) / 48000.0));
}

template <typename T>
void run(double drive, double tone, std::vector<double>& x)
{
    T circuit;
    circuit.design(kRate, drive, tone);
    run(circuit, x);
}

} // namespace

int main(int argc, char** argv)
{
    if (argc != 6)
        return 1;
#if defined(__SSE__)
    _mm_setcsr(_mm_getcsr() | 0x8040); // no denormals, as in the plugin
#endif
    const std::string pedal = argv[1];
    const double drive = std::atof(argv[2]), tone = std::atof(argv[3]);
    std::ifstream in(argv[4], std::ios::binary | std::ios::ate);
    std::vector<double> x(static_cast<size_t>(in.tellg()) / sizeof(double));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(x.data()), static_cast<std::streamsize>(x.size() * sizeof(double)));

    if (pedal == "screamer")
        run<Screamer>(drive, tone, x);
    else if (pedal == "blues")
        run<Bluesbreaker>(drive, tone, x);
    else if (pedal == "klon")
        run<Klon>(drive, tone, x);
    else if (pedal == "rat")
        run<Rat>(drive, tone, x);
    else if (pedal == "ds1")
        run<Ds1>(drive, tone, x);
    else if (pedal == "muff")
        run<BigMuff>(drive, tone, x);
    else if (pedal == "face")
    {
        FuzzFace face;
        face.design(kRate, drive, 8.2e3);
        run(face, x);
    }
    else if (pedal == "bender")
    {
        ToneBender bender;
        bender.design(kRate, drive, 8.2e3);
        run(bender, x);
    }
    else if (pedal == "chainsaw") // (the tone is both colour knobs; it has no netlist)
    {
        Chainsaw saw;
        saw.design(kRate, drive, tone, tone);
        run(saw, x);
    }
    else if (pedal == "rangemaster")
    {
        Rangemaster booster;
        booster.design(kRate);
        run(booster, x);
    }
    else
        return 1;
    std::ofstream(argv[5], std::ios::binary)
        .write(reinterpret_cast<const char*>(x.data()), static_cast<std::streamsize>(x.size() * sizeof(double)));
    return 0;
}
