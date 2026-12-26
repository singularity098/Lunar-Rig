// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>

namespace lunarrig {

// Analog circuits, solved as they run: the drive pedals are their schematics (blocks/DriveCircuits.hpp), not curves
// that resemble them. A Netlist lists a stage's parts between numbered nodes; Circuit turns it into a small
// state-space model with the diodes and transistors kept apart (the "nodal DK method": Yeh, Abel and Smith 2010,
// Holters and Zoelzer 2011), and runs it a sample at a time. Capacitors and inductors use the trapezoidal rule, so
// linear parts have the bilinear transform's response, and what the diodes and transistors conduct is found by Newton's
// method each sample. Everything is double and fixed size: nothing allocates, and a stage can be designed again on the
// audio thread while a knob moves (a few microseconds), its capacitors keeping their charge.
//
// Voltages are volts. Node 0 is ground.

namespace circuit {

constexpr double kThermalVoltage = 0.02585;

// exp() for the junctions: within 2e-9 of it, and several times quicker. x is held to what a double can take. Written so
// that compilers turn a loop of it into vectors: adding 1.5 * 2^52 rounds to a whole number and leaves it in the low
// bits.
inline double fastExp(double x)
{
    constexpr double kRounder = 6755399441055744.0;
    x = (x < -200.0 ? -200.0 : x > 200.0 ? 200.0 : x) * 1.4426950408889634;
    const double shifted = x + kRounder;
    const double f = (x - (shifted - kRounder)) * 0.6931471805599453; // -0.35 .. 0.35
    const double p = 1.0
                     + f * (1.0
                            + f * (1.0 / 2.0
                                   + f * (1.0 / 6.0
                                          + f * (1.0 / 24.0
                                                 + f * (1.0 / 120.0 + f * (1.0 / 720.0 + f * (1.0 / 5040.0)))))));
    return p * std::bit_cast<double>((std::bit_cast<uint64_t>(shifted) + 1023) << 52);
}

// What an op-amp's output does at its supply: flat at the rails, the last 0.3 V before them rounded off
inline double railed(double v, double low, double high)
{
    constexpr double kKnee = 0.3;
    const double middle = 0.5 * (low + high);
    const double x = v - middle, size = std::fabs(x);
    const double start = 0.5 * (high - low) - kKnee;
    if (size <= start)
        return v;
    const double over = std::min((size - start) / (2.0 * kKnee), 1.0);
    return middle + std::copysign(start + kKnee * over * (2.0 - over), x);
}

// Two diodes (or strings of them) back to back between two nodes: `forward` conducts from the first to the second
struct Diode {
    double saturation = 2.52e-9; // A
    double emission = 1.752;     // n, times the number in series
};

struct Transistor {
    double saturation = 1e-14; // A
    double forwardGain = 350.0;
    double reverseGain = 2.0;
    bool pnp = false;
};

inline constexpr Diode kSilicon { 2.52e-9, 1.752 };      // 1N914, 1N4148
inline constexpr Diode kTwoSilicon { 2.52e-9, 3.504 };   // two in series
inline constexpr Diode kGermanium { 2.0e-6, 1.6 };       // 1N34A
inline constexpr Diode kNoDiode { 0.0, 1.0 };

} // namespace circuit

// The parts of one stage. Sizes are fixed; a stage bigger than they allow is a programming error.
class Netlist {
public:
    using Node = int;
    static constexpr Node kGround = 0;
    static constexpr int kMaxUnknowns = 30;
    static constexpr int kMaxStates = 10;
    static constexpr int kMaxPorts = 6;
    static constexpr int kMaxInputs = 4;
    static constexpr int kMaxOutputs = 3;

    enum class DeviceType { Diodes, Transistor };
    struct Device {
        DeviceType type = DeviceType::Diodes;
        int port = 0;
        circuit::Diode forward, backward;
        circuit::Transistor transistor;
    };
    struct Branch {
        Node a = 0, b = 0;
        double value = 0.0;
        bool inductor = false;
    };

    Node node() { return ++fNodes; }

    void resistor(Node a, Node b, double ohms)
    {
        const double g = 1.0 / std::max(ohms, 1e-3);
        if (fResistors < kMaxResistors)
            fResistor[fResistors++] = { a, b, g, false };
    }

    void capacitor(Node a, Node b, double farads) { reactive(a, b, farads, false); }
    void inductor(Node a, Node b, double henries) { reactive(a, b, henries, true); }

    // A resistor and a capacitor in series
    void series(Node a, Node b, double ohms, double farads)
    {
        const Node middle = node();
        resistor(a, middle, ohms);
        capacitor(middle, b, farads);
    }

    // A pot of `ohms` between a and b, its wiper `position` (0..1) of the way from b up to a
    void pot(Node a, Node wiper, Node b, double ohms, double position)
    {
        const double p = std::clamp(position, 0.001, 0.999);
        resistor(a, wiper, ohms * (1.0 - p));
        resistor(wiper, b, ohms * p);
    }

    // A node held at the stage's next input
    Node input()
    {
        const Node n = node();
        fInput[fInputs++] = n;
        return n;
    }

    // A node held at a fixed voltage
    Node supply(double volts)
    {
        const Node n = node();
        fSupply[fSupplies++] = { n, 0, volts, false };
        return n;
    }

    // An ideal op-amp: whatever its output has to be for its inputs to be equal
    void opAmp(Node plus, Node minus, Node out)
    {
        fOpAmp[fOpAmps][0] = plus;
        fOpAmp[fOpAmps][1] = minus;
        fOpAmp[fOpAmps++][2] = out;
    }

    void diodes(Node a, Node b, const circuit::Diode& forward, const circuit::Diode& backward)
    {
        Device& d = fDevice[fDevices++];
        d.type = DeviceType::Diodes;
        d.port = fPorts;
        d.forward = forward;
        d.backward = backward;
        port(a, b);
    }

    void transistor(Node collector, Node base, Node emitter, const circuit::Transistor& t)
    {
        Device& d = fDevice[fDevices++];
        d.type = DeviceType::Transistor;
        d.port = fPorts;
        d.transistor = t;
        if (t.pnp)
        {
            port(emitter, base);
            port(collector, base);
        }
        else
        {
            port(base, emitter);
            port(base, collector);
        }
    }

    // The voltage between two nodes is the stage's next output
    void output(Node a, Node b = kGround) { fOutput[fOutputs++] = { a, b, 0.0, false }; }

    int states() const { return fStates; }
    int ports() const { return fPorts; }
    int inputs() const { return fInputs; }
    int outputs() const { return fOutputs; }

private:
    template <int, int, int, int>
    friend class Circuit;

    void reactive(Node a, Node b, double value, bool inductor) { fState[fStates++] = { a, b, value, inductor }; }
    void port(Node a, Node b) { fPort[fPorts++] = { a, b, 0.0, false }; }

    static constexpr int kMaxResistors = 32;
    std::array<Branch, kMaxResistors> fResistor {};
    std::array<Branch, kMaxStates> fState {};
    std::array<Branch, kMaxPorts> fPort {};
    std::array<Branch, kMaxOutputs> fOutput {};
    std::array<Branch, 4> fSupply {};
    std::array<Node, kMaxInputs> fInput {};
    std::array<std::array<Node, 3>, 4> fOpAmp {};
    std::array<Device, kMaxPorts> fDevice {};
    int fNodes = 0, fResistors = 0, fStates = 0, fPorts = 0, fOutputs = 0, fSupplies = 0, fInputs = 0, fOpAmps = 0;
    int fDevices = 0;
};

// A stage ready to run: S capacitors and inductors, P junction ports (a pair of diodes has one, a transistor two), U
// inputs, Y outputs. The model is shared by the channels; each has a State.
template <int S, int P, int U = 1, int Y = 1>
class Circuit {
public:
    struct State {
        std::array<double, S> x {};              // what the capacitors and inductors remember
        std::array<double, (P > 0 ? P : 1)> v {}; // the junctions' voltages,
        std::array<double, (P > 0 ? P : 1)> moving {}; // and how far they moved in the last sample
    };

    // Works out the model. RT-safe. Returns false (and keeps the old model) if the netlist can't be solved.
    bool design(const Netlist& netlist, double sampleRate) { return design(netlist, 1.0 / sampleRate, false); }

    // The state the circuit rests in with no signal: its capacitors charged by the supplies, and by what the stage
    // before rests at (`input`). RT-safe (some tens of microseconds). Call after design(). Returns its first output.
    double rest(const Netlist& netlist, double sampleRate, State& state, double input = 0.0) const
    {
        // a second model with backward Euler steps so long that the capacitors keep up, the supplies turned up over
        // the first ones
        constexpr double kStep = 10.0; // s
        Circuit slow;
        State s;
        state = State {};
        std::array<double, Y> y {};
        if (!slow.design(netlist, kStep, true))
            return 0.0;
        std::array<double, U> held {};
        held[0] = input;
        const auto supplies = slow;
        for (int step = 0; step < 60; ++step)
        {
            const double level = std::min(1.0, (step + 1) / 40.0);
            for (int k = 0; k < S; ++k)
                slow.fX0[k] = supplies.fX0[k] * level;
            for (int k = 0; k < P; ++k)
                slow.fV0[k] = supplies.fV0[k] * level;
            slow.process(s, held.data(), y.data());
        }
        // backward Euler keeps (C / T) v for a capacitor and -i for an inductor
        for (int k = 0; k < S; ++k)
        {
            const Netlist::Branch& b = netlist.fState[k];
            state.x[k] = b.inductor ? s.x[k] : s.x[k] * kStep * 2.0 * sampleRate;
        }
        state.v = s.v;
        return y[0];
    }

    // One sample
    void process(State& state, const double* u, double* y) const
    {
        std::array<double, (P > 0 ? P : 1)> i {};
        if constexpr (P > 0)
        {
            std::array<double, P> p = fV0;
            for (int c = 0; c < S; ++c)
                for (int r = 0; r < P; ++r)
                    p[r] += fVx[c][r] * state.x[c];
            for (int c = 0; c < U; ++c)
                for (int r = 0; r < P; ++r)
                    p[r] += fVu[c][r] * u[c];
            // Newton starts where the junctions are heading: once is then often enough
            const std::array<double, P> before = state.v;
            step(state.v, state.moving);
            if (!solve(p, state.v, i))
            {
                // stay where the last sample was: a guess that solves nothing can be volts off, a click
                state.v = before;
                Slopes g {};
                currents(state.v, i, g);
            }
            for (int r = 0; r < P; ++r)
                state.moving[r] = state.v[r] - before[r];
        }

        for (int o = 0; o < Y; ++o)
        {
            double sum = fY0[o];
            for (int c = 0; c < S; ++c)
                sum += fYx[o][c] * state.x[c];
            for (int c = 0; c < U; ++c)
                sum += fYu[o][c] * u[c];
            for (int c = 0; c < P; ++c)
                sum -= fYi[o][c] * i[c];
            y[o] = sum;
        }

        std::array<double, S> next = fX0;
        for (int c = 0; c < S; ++c)
            for (int r = 0; r < S; ++r)
                next[r] += fXx[c][r] * state.x[c];
        for (int c = 0; c < U; ++c)
            for (int r = 0; r < S; ++r)
                next[r] += fXu[c][r] * u[c];
        for (int c = 0; c < P; ++c)
            for (int r = 0; r < S; ++r)
                next[r] -= fXi[c][r] * i[c];
        state.x = next;
    }

    double process(State& state, double u) const
        requires(U == 1 && Y == 1)
    {
        double y = 0.0;
        process(state, &u, &y);
        return y;
    }

    // For a stage that solves for one of its inputs (OpAmpStage): what output o is with that input at 0, and how much
    // it moves per volt of input c
    double outputWithout(const State& state, const double* u, int o, int without) const
    {
        double sum = fY0[o];
        for (int c = 0; c < S; ++c)
            sum += fYx[o][c] * state.x[c];
        for (int c = 0; c < U; ++c)
            sum += c == without ? 0.0 : fYu[o][c] * u[c];
        return sum;
    }
    double outputPerInput(int o, int c) const { return fYu[o][c]; }

private:
    using Column = std::array<double, Netlist::kMaxUnknowns>;

    bool design(const Netlist& n, double period, bool backwardEuler)
    {
        const int size = n.fNodes + n.fInputs + n.fSupplies + n.fOpAmps;
        if (n.fStates != S || n.fPorts != P || n.fInputs != U || n.fOutputs != Y || size > Netlist::kMaxUnknowns)
            return false;

        // nodal equations: the currents into every node, then the voltage sources' and op-amps' own
        std::array<Column, Netlist::kMaxUnknowns> a {};
        auto conductance = [&](int p, int q, double g) {
            if (p)
                a[p - 1][p - 1] += g;
            if (q)
                a[q - 1][q - 1] += g;
            if (p && q)
            {
                a[p - 1][q - 1] -= g;
                a[q - 1][p - 1] -= g;
            }
        };
        for (int k = 0; k < n.fResistors; ++k)
            conductance(n.fResistor[k].a, n.fResistor[k].b, n.fResistor[k].value);
        // a trickle to ground, so a node only junctions join (a transistor's collector, cut off) is still somewhere
        for (int k = 0; k < n.fNodes; ++k)
            a[k][k] += 1e-12;
        std::array<double, S> g {};
        const double rule = backwardEuler ? 1.0 : 2.0;
        for (int k = 0; k < S; ++k)
        {
            const Netlist::Branch& b = n.fState[k];
            g[k] = b.inductor ? period / (rule * b.value) : rule * b.value / period;
            conductance(b.a, b.b, g[k]);
        }
        int row = n.fNodes;
        auto source = [&](int node) {
            a[node - 1][row] += 1.0;
            a[row][node - 1] += 1.0;
            return row++;
        };
        std::array<int, Netlist::kMaxInputs> inputRow {};
        std::array<int, 4> supplyRow {};
        for (int k = 0; k < n.fInputs; ++k)
            inputRow[k] = source(n.fInput[k]);
        for (int k = 0; k < n.fSupplies; ++k)
            supplyRow[k] = source(n.fSupply[k].a);
        for (int k = 0; k < n.fOpAmps; ++k)
        {
            const auto& [plus, minus, out] = n.fOpAmp[k];
            a[out - 1][row] += 1.0;
            if (plus)
                a[row][plus - 1] += 1.0;
            if (minus)
                a[row][minus - 1] -= 1.0;
            ++row;
        }

        // what each state, input, junction current and the supplies do to every unknown
        constexpr int kColumns = S + U + P + 1;
        std::array<std::array<double, kColumns>, Netlist::kMaxUnknowns> b {};
        auto inject = [&](const Netlist::Branch& branch, int column) {
            if (branch.a)
                b[branch.a - 1][column] += 1.0;
            if (branch.b)
                b[branch.b - 1][column] -= 1.0;
        };
        for (int k = 0; k < S; ++k)
            inject(n.fState[k], k);
        for (int k = 0; k < U; ++k)
            b[inputRow[k]][S + k] = 1.0;
        for (int k = 0; k < P; ++k)
            inject(n.fPort[k], S + U + k);
        for (int k = 0; k < n.fSupplies; ++k)
            b[supplyRow[k]][S + U + P] = n.fSupply[k].value;

        // Gaussian elimination with partial pivoting
        for (int c = 0; c < size; ++c)
        {
            int pivot = c;
            for (int r = c + 1; r < size; ++r)
                if (std::fabs(a[r][c]) > std::fabs(a[pivot][c]))
                    pivot = r;
            if (!(std::fabs(a[pivot][c]) > 1e-18))
                return false;
            std::swap(a[c], a[pivot]);
            std::swap(b[c], b[pivot]);
            const double inverse = 1.0 / a[c][c];
            for (int r = c + 1; r < size; ++r)
            {
                const double f = a[r][c] * inverse;
                if (f == 0.0)
                    continue;
                for (int k = c; k < size; ++k)
                    a[r][k] -= f * a[c][k];
                for (int k = 0; k < kColumns; ++k)
                    b[r][k] -= f * b[c][k];
            }
        }
        for (int c = size - 1; c >= 0; --c)
        {
            const double inverse = 1.0 / a[c][c];
            for (int k = 0; k < kColumns; ++k)
            {
                double sum = b[c][k];
                for (int r = c + 1; r < size; ++r)
                    sum -= a[c][r] * b[r][k];
                b[c][k] = sum * inverse;
            }
        }

        auto across = [&](const Netlist::Branch& branch, int column) {
            return (branch.a ? b[branch.a - 1][column] : 0.0) - (branch.b ? b[branch.b - 1][column] : 0.0);
        };
        // a branch's next memory: 2 G v - x for a capacitor (backward Euler: G v), the negative for an inductor
        for (int r = 0; r < S; ++r)
        {
            const Netlist::Branch& s = n.fState[r];
            const double sign = s.inductor ? -1.0 : 1.0;
            const double gain = sign * rule * g[r];
            const double keep = backwardEuler ? (s.inductor ? 1.0 : 0.0) : -sign;
            for (int c = 0; c < S; ++c)
                fXx[c][r] = gain * across(s, c) + (r == c ? keep : 0.0);
            for (int c = 0; c < U; ++c)
                fXu[c][r] = gain * across(s, S + c);
            for (int c = 0; c < P; ++c)
                fXi[c][r] = gain * across(s, S + U + c);
            fX0[r] = gain * across(s, S + U + P);
        }
        for (int r = 0; r < P; ++r)
        {
            for (int c = 0; c < S; ++c)
                fVx[c][r] = across(n.fPort[r], c);
            for (int c = 0; c < U; ++c)
                fVu[c][r] = across(n.fPort[r], S + c);
            for (int c = 0; c < P; ++c)
                fVi[r][c] = across(n.fPort[r], S + U + c);
            fV0[r] = across(n.fPort[r], S + U + P);
        }
        for (int r = 0; r < Y; ++r)
        {
            for (int c = 0; c < S; ++c)
                fYx[r][c] = across(n.fOutput[r], c);
            for (int c = 0; c < U; ++c)
                fYu[r][c] = across(n.fOutput[r], S + c);
            for (int c = 0; c < P; ++c)
                fYi[r][c] = across(n.fOutput[r], S + U + c);
            fY0[r] = across(n.fOutput[r], S + U + P);
        }

        fJunctions = 0;
        for (int k = 0; k < n.fDevices; ++k)
        {
            const Netlist::Device& d = n.fDevice[k];
            Junction& j = fJunction[fJunctions++];
            j.port = d.port;
            j.transistor = d.type == Netlist::DeviceType::Transistor;
            if (j.transistor)
            {
                j.is1 = d.transistor.saturation;
                j.is2 = d.transistor.saturation;
                j.volts1 = j.volts2 = circuit::kThermalVoltage;
                j.forward = 1.0 + 1.0 / d.transistor.forwardGain;
                j.reverse = 1.0 + 1.0 / d.transistor.reverseGain;
            }
            else
            {
                j.is1 = d.forward.saturation;
                j.is2 = d.backward.saturation;
                j.volts1 = d.forward.emission * circuit::kThermalVoltage;
                j.volts2 = d.backward.emission * circuit::kThermalVoltage;
            }
            j.perVolt1 = 1.0 / j.volts1;
            j.perVolt2 = 1.0 / j.volts2;
            j.critical1 = critical(j.is1, j.volts1);
            j.critical2 = critical(j.is2, j.volts2);
        }
        return true;
    }

    struct Junction {
        int port = 0;
        bool transistor = false;
        double is1 = 0.0, is2 = 0.0;       // saturation currents
        double volts1 = 1.0, volts2 = 1.0; // n kT/q
        double perVolt1 = 1.0, perVolt2 = 1.0;
        double forward = 1.0, reverse = 1.0;
        double critical1 = 0.0, critical2 = 0.0; // where the exponential takes off
    };

    static double critical(double saturation, double volts)
    {
        return saturation > 0.0 ? volts * std::log(volts / (M_SQRT2 * saturation)) : 1e9;
    }

    // Keeps Newton from leaping up an exponential (SPICE's junction limiting)
    static double limited(double to, double from, double volts, double critical)
    {
        if (to <= critical || std::fabs(to - from) <= 2.0 * volts)
            return to;
        if (from <= 0.0)
            return critical;
        const double ratio = 1.0 + (to - from) / volts;
        return ratio > 0.0 ? from + volts * std::log(ratio) : critical;
    }

    // Moves the junctions' voltages, but not far up an exponential
    void step(std::array<double, P>& v, const std::array<double, P>& move) const
    {
        for (int k = 0; k < fJunctions; ++k)
        {
            const Junction& j = fJunction[k];
            const int q = j.port;
            if constexpr (P >= 2)
                if (j.transistor)
                {
                    v[q] = limited(v[q] + move[q], v[q], j.volts1, j.critical1);
                    v[q + 1] = limited(v[q + 1] + move[q + 1], v[q + 1], j.volts1, j.critical1);
                    continue;
                }
            const double to = v[q] + move[q];
            v[q] = to >= 0.0 ? limited(to, v[q], j.volts1, j.critical1)
                             : -limited(-to, -v[q], j.volts2, j.critical2);
        }
    }

    using Slopes = std::array<std::array<double, 2>, P>; // the junctions', a transistor's as a 2 x 2 block

    // The currents i the junctions take at voltages v, and their slopes g
    void currents(const std::array<double, P>& v, std::array<double, P>& i, Slopes& g) const
    {
        // each device has two exponentials: a transistor's junctions, or the diodes each way
        std::array<double, 2 * P> e;
        for (int k = 0; k < fJunctions; ++k)
        {
            const Junction& j = fJunction[k];
            e[2 * k] = v[j.port] * j.perVolt1;
            e[2 * k + 1] = j.transistor ? v[j.port + (P > 1)] * j.perVolt1 : -v[j.port] * j.perVolt2;
        }
        for (int k = 0; k < 2 * fJunctions; ++k)
            e[k] = circuit::fastExp(e[k]);

        for (int k = 0; k < fJunctions; ++k)
        {
            const Junction& j = fJunction[k];
            const int q = j.port;
            const double a = j.is1 * e[2 * k], b = j.is2 * e[2 * k + 1];
            if constexpr (P >= 2)
                if (j.transistor)
                {
                    i[q] = j.forward * (a - j.is1) - (b - j.is1);
                    i[q + 1] = j.reverse * (b - j.is1) - (a - j.is1);
                    g[q] = { j.forward * a * j.perVolt1, -b * j.perVolt1 };
                    g[q + 1] = { -a * j.perVolt1, j.reverse * b * j.perVolt1 };
                    continue;
                }
            i[q] = (a - j.is1) - (b - j.is2);
            g[q] = { a * j.perVolt1 + b * j.perVolt2, 0.0 };
        }
    }

    // Finds the junctions' voltages v and currents i with v = p - fVi i, i = i(v). False if it couldn't
    bool solve(const std::array<double, P>& p, std::array<double, P>& v, std::array<double, P>& i) const
    {
        // mostly one or two, a dozen on the edges of a hard fuzz. Now and then (one edge in thousands) Newton goes round
        // in circles there; shorter steps then get it out
        constexpr int kMaxIterations = 80, kCircling = 20;
        // V. The step after one this small would change the pedals' output 110 dB or more down
        constexpr double kTolerance = 1e-3;
        Slopes g {};
        for (int iteration = 0; iteration < kMaxIterations; ++iteration)
        {
            currents(v, i, g);

            // how far that is from p - K i, and by its slope, I + K G, how far to move
            std::array<double, P> move;
            for (int r = 0; r < P; ++r)
            {
                double sum = p[r] - v[r];
                for (int c = 0; c < P; ++c)
                    sum -= fVi[r][c] * i[c];
                move[r] = sum;
            }
            if constexpr (P == 1)
            {
                move[0] /= 1.0 + fVi[0][0] * g[0][0];
            }
            else
            {
                std::array<std::array<double, P>, P> m;
                for (int k = 0; k < fJunctions; ++k)
                {
                    const int q = fJunction[k].port;
                    if (fJunction[k].transistor)
                        for (int r = 0; r < P; ++r)
                        {
                            m[r][q] = fVi[r][q] * g[q][0] + fVi[r][q + 1] * g[q + 1][0];
                            m[r][q + 1] = fVi[r][q] * g[q][1] + fVi[r][q + 1] * g[q + 1][1];
                        }
                    else
                        for (int r = 0; r < P; ++r)
                            m[r][q] = fVi[r][q] * g[q][0];
                }
                for (int r = 0; r < P; ++r)
                    m[r][r] += 1.0;
                eliminate(m, move);
            }

            double largest = 0.0;
            for (int r = 0; r < P; ++r)
                largest = std::max(largest, std::fabs(move[r]));
            if (largest < kTolerance)
            {
                // the currents a last small step away, without working out the exponentials again
                for (int k = 0; k < fJunctions; ++k)
                {
                    const int q = fJunction[k].port;
                    if constexpr (P >= 2)
                        if (fJunction[k].transistor)
                        {
                            i[q] += g[q][0] * move[q] + g[q][1] * move[q + 1];
                            i[q + 1] += g[q + 1][0] * move[q] + g[q + 1][1] * move[q + 1];
                            continue;
                        }
                    i[q] += g[q][0] * move[q];
                }
                for (int r = 0; r < P; ++r)
                    v[r] += move[r];
                return true;
            }

            if (iteration >= kCircling)
                for (double& m : move)
                    m *= iteration < 2 * kCircling ? 0.5 : 0.2;
            step(v, move);
        }
        return false;
    }

    // Solves m x = b, x in b, by Gaussian elimination with partial pivoting
    static void eliminate(std::array<std::array<double, P>, P>& m, std::array<double, P>& b)
    {
        for (int c = 0; c < P; ++c)
        {
            int pivot = c;
            for (int r = c + 1; r < P; ++r)
                if (std::fabs(m[r][c]) > std::fabs(m[pivot][c]))
                    pivot = r;
            if (pivot != c)
            {
                std::swap(m[c], m[pivot]);
                std::swap(b[c], b[pivot]);
            }
            const double inverse = 1.0 / m[c][c];
            for (int k = c + 1; k < P; ++k)
                m[c][k] *= inverse;
            b[c] *= inverse;
            for (int r = c + 1; r < P; ++r)
            {
                const double f = m[r][c];
                for (int k = c + 1; k < P; ++k)
                    m[r][k] -= f * m[c][k];
                b[r] -= f * b[c];
            }
        }
        for (int c = P - 2; c >= 0; --c)
            for (int k = c + 1; k < P; ++k)
                b[c] -= m[c][k] * b[k];
    }

    // the state's next value, the ports' voltages and the outputs, from the state, the inputs, the ports' currents and
    // the supplies. By columns, but the outputs.
    std::array<std::array<double, S>, S> fXx {};
    std::array<std::array<double, S>, U> fXu {};
    std::array<std::array<double, S>, (P > 0 ? P : 1)> fXi {};
    std::array<double, S> fX0 {};
    std::array<std::array<double, P>, S> fVx {};
    std::array<std::array<double, P>, U> fVu {};
    std::array<std::array<double, P>, P> fVi {};
    std::array<double, P> fV0 {};
    std::array<std::array<double, S>, Y> fYx {};
    std::array<std::array<double, U>, Y> fYu {};
    std::array<std::array<double, (P > 0 ? P : 1)>, Y> fYi {};
    std::array<double, Y> fY0 {};
    std::array<Junction, (P > 0 ? P : 1)> fJunction {};
    int fJunctions = 0;
};

// An op-amp that isn't ideal, with the parts round it (S of them capacitors): its output stops at the supply's rails,
// and a slow one (the RAT's LM308) also has its gain-bandwidth and slew rate. The netlist gives the op-amp's output as
// its last input and the difference between its inputs as its last output; the rest are the stage's own.
template <int S, int U = 1, int Y = 1>
class OpAmpStage {
public:
    using Linear = Circuit<S, 0, U + 1, Y + 1>;

    struct State {
        typename Linear::State parts;
        double out = 0.0;   // the output, V
        double slope = 0.0; // how fast it was moving, V/s (slow op-amps only)
    };

    // `low` and `high`: how far the output swings, V. gainBandwidth in Hz (0: ideal), slewRate in V/s
    void setOpAmp(double low, double high, double gainBandwidth = 0.0, double slewRate = 0.0)
    {
        fLow = low;
        fHigh = high;
        fOmega = 2.0 * M_PI * gainBandwidth;
        fSlew = slewRate;
    }

    bool design(const Netlist& netlist, double sampleRate)
    {
        fHalfStep = 0.5 / sampleRate;
        return fLinear.design(netlist, sampleRate);
    }

    void process(State& state, const double* u, double* y) const
    {
        std::array<double, U + 1> in {};
        for (int c = 0; c < U; ++c)
            in[c] = u[c];
        // the inputs' difference is d = without + perVolt * out
        const double without = fLinear.outputWithout(state.parts, in.data(), Y, U);
        const double perVolt = fLinear.outputPerInput(Y, U);
        if (fOmega <= 0.0)
        {
            state.out = perVolt < -1e-9 ? circuit::railed(-without / perVolt, fLow, fHigh)
                                          : circuit::railed(without * 1e6, fLow, fHigh);
        }
        else
        {
            // out moves at slew * tanh(omega d / slew), by the trapezoidal rule; with s that slope over the slew rate,
            // d + a tanh(b d) = p. Newton climbs to d from below without overshooting, as tanh is concave there.
            const double base = state.out + fHalfStep * state.slope;
            const double p = without + perVolt * base;
            const double a = -perVolt * fHalfStep * fSlew;
            const double b = fOmega / fSlew;
            const double size = std::fabs(p);
            double d = std::max(size / (1.0 + a * b), size - a);
            double t = 0.0;
            for (int k = 0; k < 12; ++k)
            {
                t = std::tanh(b * d);
                const double step = (size - d - a * t) / (1.0 + a * b * (1.0 - t * t));
                d += step;
                if (step < 1e-9 + 1e-7 * size)
                    break;
            }
            t = std::copysign(std::tanh(b * d), p);
            const double free = base + fHalfStep * fSlew * t;
            const double out = std::clamp(free, fLow, fHigh);
            // at a rail it has stopped
            state.slope = out == free ? fSlew * t : 0.0;
            state.out = out;
        }
        in[U] = state.out;
        std::array<double, Y + 1> out {};
        fLinear.process(state.parts, in.data(), out.data());
        for (int o = 0; o < Y; ++o)
            y[o] = out[o];
    }

    double process(State& state, double u) const
        requires(U == 1 && Y == 1)
    {
        double y = 0.0;
        process(state, &u, &y);
        return y;
    }

private:
    Linear fLinear;
    double fLow = -3.6, fHigh = 3.7;
    double fOmega = 0.0, fSlew = 0.0;
    double fHalfStep = 0.0;
};

} // namespace lunarrig
