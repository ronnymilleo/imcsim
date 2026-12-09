/**
 * @file    z_domain_device_tests.cpp
 * @brief   Tests for Z-domain H(z) discrete transfer-function sources across DC, AC (including Nyquist), Harmonic
 *          Balance, Transient (Direct Form II Transposed + ZOH + step rejection rollback), and Pole-Zero refusal.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <nodalys/nodalys.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <numbers>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double TWO_PI = 2.0 * std::numbers::pi;

double SampleAt(const Nodalys::TransientResult &result, const int node, const double target_time) {
    const auto &times = result.Times;
    const auto &values = result.NodeVoltages[static_cast<std::size_t>(node)];
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (std::fabs(times[i] - target_time) <= 1e-10) {
            return values[i];
        }
    }
    const auto upper = std::lower_bound(times.begin(), times.end(), target_time);
    if (upper == times.begin()) {
        return values.front();
    }
    if (upper == times.end()) {
        return values.back();
    }
    const auto idx = static_cast<std::size_t>(upper - times.begin());
    const double t0 = times[idx - 1];
    const double t1 = times[idx];
    const double alpha = (t1 > t0) ? (target_time - t0) / (t1 - t0) : 0.0;
    return values[idx - 1] + alpha * (values[idx] - values[idx - 1]);
}

double FindOpCurrent(const Nodalys::OperatingPointResult &op, const std::string &name) {
    for (const Nodalys::ComponentCurrent &entry : op.Currents) {
        if (entry.Name == name) {
            return entry.Current;
        }
    }
    REQUIRE(false);
    return 0.0;
}

std::complex<double> AcNodePhasor(const Nodalys::AcSweepResult &ac, const int node, const std::size_t freq_idx) {
    const auto n = static_cast<std::size_t>(node);
    const double mag = std::pow(10.0, ac.NodeMagnitudesDecibels[n][freq_idx] / 20.0);
    const double phase_rad = ac.NodePhasesDegrees[n][freq_idx] * std::numbers::pi / 180.0;
    return std::polar(mag, phase_rad);
}

} // namespace

TEST_CASE("CircuitBuilder validates Z-domain parameters at Build time", "[nodalys][z_domain][validation]") {
    SECTION("Non-positive or non-finite sample rate is rejected") {
        Nodalys::CircuitBuilder builder(3);
        builder.AddVdc("V1", 1, 0, 1.0)
            .AddZDomainVoltage("E1", 2, 0, 1, 0, {.Numerator = {1.0}, .Denominator = {1.0}, .SampleRateHz = 0.0})
            .AddResistor("R1", 2, 0, 1e3);
        const auto built = builder.Build();
        REQUIRE_FALSE(built.has_value());
        CHECK_THAT(built.error(), ContainsSubstring("sample rate"));
    }

    SECTION("Zero leading denominator coefficient a0 is rejected") {
        Nodalys::CircuitBuilder builder(3);
        builder.AddVdc("V1", 1, 0, 1.0)
            .AddZDomainVoltage("E1", 2, 0, 1, 0, {.Numerator = {1.0}, .Denominator = {0.0, 1.0}, .SampleRateHz = 1e3})
            .AddResistor("R1", 2, 0, 1e3);
        const auto built = builder.Build();
        REQUIRE_FALSE(built.has_value());
        CHECK_THAT(built.error(), ContainsSubstring("a0"));
    }

    SECTION("Non-finite coefficients are rejected") {
        Nodalys::CircuitBuilder builder(3);
        builder.AddVdc("V1", 1, 0, 1.0)
            .AddZDomainCurrent(
                "G1",
                2,
                0,
                1,
                0,
                {.Numerator = {std::numeric_limits<double>::quiet_NaN()}, .Denominator = {1.0}, .SampleRateHz = 1e3})
            .AddResistor("R1", 2, 0, 1e3);
        const auto built = builder.Build();
        REQUIRE_FALSE(built.has_value());
        CHECK_THAT(built.error(), ContainsSubstring("finite"));
    }
}

TEST_CASE("FIR moving-average Z-domain filter matches DC, AC up to Nyquist, and Pole-Zero refusal",
          "[nodalys][z_domain]") {
    // H(z) = 0.5 + 0.5 z^-1 at fs = 10 kHz: DC = 1, f = 2.5 kHz => |H| = 1/sqrt(2), Nyquist (5 kHz) => |H| = 0
    const Nodalys::ZDomainSourceParameters fir{.Numerator = {0.5, 0.5}, .Denominator = {1.0}, .SampleRateHz = 10e3};

    Nodalys::CircuitBuilder builder(3);
    builder.AddVdc("V1", 1, 0, 4.0, 1.0).AddZDomainVoltage("E1", 2, 0, 1, 0, fir).AddResistor("R1", 2, 0, 1e3);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto op = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(op.has_value());
    CHECK_THAT(op->NodeVoltages[2], WithinAbs(4.0, 1e-9));

    const auto ac = Nodalys::ComputeACSweep(*circuit,
                                            {.StartFrequency = 2.5e3,
                                             .StopFrequency = 5.0e3,
                                             .PointsPerDecade = 2,
                                             .SweepType = Nodalys::FrequencySweepType::LINEAR});
    REQUIRE(ac.has_value());
    // 2.5 kHz (pi/2 rad/sample): 0.5 + 0.5*(-j) = 0.5 - 0.5j
    const std::complex<double> v2_quarter = AcNodePhasor(*ac, 2, 0);
    CHECK_THAT(v2_quarter.real(), WithinAbs(0.5, 1e-9));
    CHECK_THAT(v2_quarter.imag(), WithinAbs(-0.5, 1e-9));
    // 5.0 kHz (Nyquist, pi rad/sample): 0.5 + 0.5*(-1) = 0
    CHECK_THAT(std::abs(AcNodePhasor(*ac, 2, 1)), WithinAbs(0.0, 1e-9));

    const auto pz = Nodalys::ComputePoleZero(*circuit, {.OutputNode = 2, .InputSource = "V1"});
    REQUIRE_FALSE(pz.has_value());
    CHECK_THAT(pz.error(), ContainsSubstring("Z-domain"));
}

TEST_CASE("IIR Z-domain biquad matches exact AC, Harmonic Balance, and Transient difference equation",
          "[nodalys][z_domain][transient][hb]") {
    // H(z) = (0.2 + 0.2 z^-1) / (1 - 0.8 z^-1 + 0.2 z^-2) at FS = 1 kHz (TS = 1 ms), DC gain = 0.4 / 0.4 = 1.0
    constexpr double FS = 1e3;
    constexpr double TS = 1.0 / FS;
    const Nodalys::ZDomainSourceParameters iir{.Numerator = {0.2, 0.2},
                                               .Denominator = {1.0, -0.8, 0.2},
                                               .SampleRateHz = FS};

    SECTION("Voltage source AC, Harmonic Balance, and Transient step response") {
        Nodalys::CircuitBuilder builder(3);
        builder.AddVsine("V1", 1, 0, {.Amplitude = 1.0, .Frequency = 100.0, .Offset = 0.0}, 1.0)
            .AddZDomainVoltage("E1", 2, 0, 1, 0, iir)
            .AddResistor("R1", 2, 0, 1e3);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const auto ac = Nodalys::ComputeACSweep(*circuit,
                                                {.StartFrequency = 100.0,
                                                 .StopFrequency = 400.0,
                                                 .PointsPerDecade = 4,
                                                 .SweepType = Nodalys::FrequencySweepType::LINEAR});
        REQUIRE(ac.has_value());
        for (std::size_t i = 0; i < ac->Frequencies.size(); ++i) {
            const std::complex<double> z_inv = std::polar(1.0, -TWO_PI * ac->Frequencies[i] * TS);
            const std::complex<double> expected = (0.2 + 0.2 * z_inv) / (1.0 - 0.8 * z_inv + 0.2 * z_inv * z_inv);
            const std::complex<double> v2 = AcNodePhasor(*ac, 2, i);
            CHECK_THAT(v2.real(), WithinAbs(expected.real(), 1e-9));
            CHECK_THAT(v2.imag(), WithinAbs(expected.imag(), 1e-9));
        }

        const auto hb = Nodalys::ComputeHarmonicBalance(*circuit, {.FundamentalFrequency = 100.0, .Harmonics = 3});
        REQUIRE(hb.has_value());
        const std::complex<double> z1 = std::polar(1.0, -TWO_PI * 100.0 * TS);
        const std::complex<double> h1 = (0.2 + 0.2 * z1) / (1.0 - 0.8 * z1 + 0.2 * z1 * z1);
        CHECK_THAT(std::abs(hb->NodePhasors[2][1]), WithinRel(std::abs(h1), 1e-6));

        // Transient: step input via PWL from 0 at t=0 to 1 at t=0.5 ms (so u[0]=0, u[k]=1 for k>=1)
        Nodalys::CircuitBuilder step_builder(3);
        step_builder.AddVpwl("V1", 1, 0, {.Points = {{0.0, 0.0}, {0.4e-3, 0.0}, {0.5e-3, 1.0}, {10e-3, 1.0}}})
            .AddZDomainVoltage("E1", 2, 0, 1, 0, iir)
            .AddResistor("R1", 2, 0, 1e3);
        auto step_circuit = step_builder.Build();
        REQUIRE(step_circuit.has_value());

        const auto tran = Nodalys::ComputeTransient(*step_circuit, {.StopTime = 6e-3, .TimeStep = 0.25e-3});
        REQUIRE(tran.has_value());

        // Exact reference difference equation: y[k] = 0.2*u[k] + 0.2*u[k-1] + 0.8*y[k-1] - 0.2*y[k-2]
        std::vector<double> u(7, 1.0);
        u[0] = 0.0;
        std::vector<double> y(7, 0.0);
        for (std::size_t k = 1; k <= 6; ++k) {
            y[k] = 0.2 * u[k] + 0.2 * u[k - 1] + 0.8 * y[k - 1] - (k >= 2 ? 0.2 * y[k - 2] : 0.0);
            CHECK_THAT(SampleAt(*tran, 2, static_cast<double>(k) * TS), WithinAbs(y[k], 1e-6));
            // Zero-order hold between samples (e.g. halfway through [k*TS, (k+1)*TS])
            if (k < 6) {
                CHECK_THAT(SampleAt(*tran, 2, (static_cast<double>(k) + 0.5) * TS), WithinAbs(y[k], 1e-6));
            }
        }
    }

    SECTION("Current source G realization driving 500 Ohm load") {
        Nodalys::CircuitBuilder builder(3);
        builder.AddVdc("V1", 1, 0, 2.0, 1.0).AddZDomainCurrent("G1", 2, 0, 1, 0, iir).AddResistor("RL", 2, 0, 500.0);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const auto op = Nodalys::ComputeOperatingPoint(*circuit);
        REQUIRE(op.has_value());
        CHECK_THAT(op->NodeVoltages[2], WithinRel(-1000.0, 1e-6));
        CHECK_THAT(FindOpCurrent(*op, "G1"), WithinAbs(2.0, 1e-9));
    }
}

TEST_CASE("Z-domain transient step rejection rollback preserves exact difference-equation state",
          "[nodalys][z_domain][transient]") {
    // 1st-order IIR: H(z) = 0.5 / (1 - 0.5 z^-1) at fs = 1 kHz.
    // Coupled to a diode + capacitor load that forces adaptive LTE / Newton step retries.
    Nodalys::CircuitBuilder builder(4);
    builder
        .AddVpulse("V1",
                   1,
                   0,
                   {.Low = 0.0, .High = 2.0, .Delay = 0.5e-3, .RiseTime = 1e-6, .FallTime = 1e-6, .Width = 10e-3})
        .AddZDomainVoltage("E1", 2, 0, 1, 0, {.Numerator = {0.5}, .Denominator = {1.0, -0.5}, .SampleRateHz = 1e3})
        .AddDiode("D1", 2, 3, {})
        .AddResistor("RL", 3, 0, 1e3)
        .AddCapacitor("CL", 3, 0, 100e-9);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 5e-3, .TimeStep = 0.25e-3});
    REQUIRE(tran.has_value());

    // Sample instants k = 0..5 ms: u[0] = 0, u[1..5] = 2.0
    // Exact y[k] = 0.5 * u[k] + 0.5 * y[k-1]: y[0]=0, y[1]=1.0, y[2]=1.5, y[3]=1.75, y[4]=1.875, y[5]=1.9375
    const std::vector<double> expected = {0.0, 1.0, 1.5, 1.75, 1.875, 1.9375};
    for (std::size_t k = 0; k < expected.size(); ++k) {
        CHECK_THAT(SampleAt(*tran, 2, static_cast<double>(k) * 1e-3), WithinAbs(expected[k], 1e-6));
    }
}

TEST_CASE("Discrete accumulator (sum(a_k) == 0) is refused in open-loop DC and solves in closed-loop DC",
          "[nodalys][z_domain]") {
    const Nodalys::ZDomainSourceParameters accum{.Numerator = {0.5}, .Denominator = {1.0, -1.0}, .SampleRateHz = 1e3};

    // Open-loop DC operating point fails cleanly
    {
        Nodalys::CircuitBuilder open_loop(3);
        open_loop.AddVdc("V1", 1, 0, 1.0).AddZDomainVoltage("E1", 2, 0, 1, 0, accum).AddResistor("R1", 2, 0, 1e3);
        auto circuit = open_loop.Build();
        REQUIRE(circuit.has_value());
        const auto op = Nodalys::ComputeOperatingPoint(*circuit);
        REQUIRE_FALSE(op.has_value());
    }

    // Closed-loop unity negative feedback solves DC cleanly (V(2) = V(1)) and AC cleanly
    {
        Nodalys::CircuitBuilder closed_loop(3);
        closed_loop.AddVdc("V1", 1, 0, 2.0, 1.0)
            .AddZDomainVoltage("E1", 2, 0, 1, 2, accum)
            .AddResistor("R1", 2, 0, 1e3);
        auto circuit = closed_loop.Build();
        REQUIRE(circuit.has_value());
        const auto op = Nodalys::ComputeOperatingPoint(*circuit);
        REQUIRE(op.has_value());
        CHECK_THAT(op->NodeVoltages[2], WithinAbs(2.0, 1e-9));

        const auto ac = Nodalys::ComputeACSweep(*circuit,
                                                {.StartFrequency = 250.0,
                                                 .StopFrequency = 250.0,
                                                 .PointsPerDecade = 1,
                                                 .SweepType = Nodalys::FrequencySweepType::LINEAR});
        REQUIRE(ac.has_value());
        const std::complex<double> z_inv(0.0, -1.0); // exp(-j * pi/2)
        const std::complex<double> open = 0.5 / (1.0 - z_inv);
        const std::complex<double> closed = open / (1.0 + open);
        const std::complex<double> v2 = AcNodePhasor(*ac, 2, 0);
        CHECK_THAT(v2.real(), WithinAbs(closed.real(), 1e-9));
        CHECK_THAT(v2.imag(), WithinAbs(closed.imag(), 1e-9));
    }
}
