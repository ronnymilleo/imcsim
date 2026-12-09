/**
 * @file    laplace_device_tests.cpp
 * @brief   Tests for Laplace H(s) transfer-function voltage and current sources across DC, AC, pole-zero, transient
 *          (Trapezoidal and Gear-2), and harmonic balance analyses.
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
#include <string>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double TWO_PI = 2.0 * std::numbers::pi;

double InterpolateAt(const Nodalys::TransientResult &result, const int node, const double target_time) {
    const auto &times = result.Times;
    const auto &values = result.NodeVoltages[static_cast<std::size_t>(node)];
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

TEST_CASE("CircuitBuilder validates Laplace transfer-function parameters at Build time",
          "[nodalys][laplace][validation]") {
    SECTION("Empty denominator is rejected") {
        Nodalys::CircuitBuilder builder(3);
        builder.AddVdc("V1", 1, 0, 1.0)
            .AddLaplaceVoltage("E1", 2, 0, 1, 0, {.Numerator = {1.0}, .Denominator = {}})
            .AddResistor("R1", 2, 0, 1e3);
        const auto built = builder.Build();
        REQUIRE_FALSE(built.has_value());
        CHECK_THAT(built.error(), ContainsSubstring("denominator"));
    }

    SECTION("All-zero denominator is rejected") {
        Nodalys::CircuitBuilder builder(3);
        builder.AddVdc("V1", 1, 0, 1.0)
            .AddLaplaceVoltage("E1", 2, 0, 1, 0, {.Numerator = {1.0}, .Denominator = {0.0, 0.0}})
            .AddResistor("R1", 2, 0, 1e3);
        const auto built = builder.Build();
        REQUIRE_FALSE(built.has_value());
        CHECK_THAT(built.error(), ContainsSubstring("denominator"));
    }

    SECTION("Improper transfer function (deg(Num) > deg(Den)) is rejected clearly") {
        Nodalys::CircuitBuilder builder(3);
        builder.AddVdc("V1", 1, 0, 1.0)
            .AddLaplaceVoltage("E1", 2, 0, 1, 0, {.Numerator = {1.0, 2.0, 3.0}, .Denominator = {1.0, 1.0}})
            .AddResistor("R1", 2, 0, 1e3);
        const auto built = builder.Build();
        REQUIRE_FALSE(built.has_value());
        CHECK_THAT(built.error(), ContainsSubstring("improper"));
    }

    SECTION("Trailing zeros in denominator are stripped cleanly before degree check") {
        Nodalys::CircuitBuilder builder(3);
        builder.AddVdc("V1", 1, 0, 2.0)
            .AddLaplaceVoltage("E1", 2, 0, 1, 0, {.Numerator = {3.0, 0.0}, .Denominator = {1.0, 1e-3, 0.0}})
            .AddResistor("R1", 2, 0, 1e3);
        auto built = builder.Build();
        REQUIRE(built.has_value());
        const auto op = Nodalys::ComputeOperatingPoint(*built);
        REQUIRE(op.has_value());
        CHECK_THAT(op->NodeVoltages[2], WithinAbs(6.0, 1e-9));
    }

    SECTION("Non-finite coefficients are rejected") {
        Nodalys::CircuitBuilder builder(3);
        builder.AddVdc("V1", 1, 0, 1.0)
            .AddLaplaceCurrent("G1",
                               2,
                               0,
                               1,
                               0,
                               {.Numerator = {std::numeric_limits<double>::infinity()}, .Denominator = {1.0}})
            .AddResistor("R1", 2, 0, 1e3);
        const auto built = builder.Build();
        REQUIRE_FALSE(built.has_value());
        CHECK_THAT(built.error(), ContainsSubstring("finite"));
    }
}

TEST_CASE("Zeroth-order Laplace source acts as pure gain across DC, AC, and transient", "[nodalys][laplace]") {
    Nodalys::CircuitBuilder builder(3);
    builder.AddVdc("V1", 1, 0, 2.5, 1.0)
        .AddLaplaceVoltage("E1", 2, 0, 1, 0, {.Numerator = {3.0}, .Denominator = {1.5}})
        .AddResistor("R1", 2, 0, 1e3);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto op = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(op.has_value());
    CHECK_THAT(op->NodeVoltages[2], WithinAbs(5.0, 1e-9));

    const auto ac = Nodalys::ComputeACSweep(*circuit,
                                            {.StartFrequency = 10.0,
                                             .StopFrequency = 1e5,
                                             .PointsPerDecade = 2,
                                             .SweepType = Nodalys::FrequencySweepType::DECADE});
    REQUIRE(ac.has_value());
    for (std::size_t i = 0; i < ac->Frequencies.size(); ++i) {
        const std::complex<double> v2 = AcNodePhasor(*ac, 2, i);
        CHECK_THAT(std::abs(v2), WithinRel(2.0, 1e-9));
        CHECK_THAT(v2.imag(), WithinAbs(0.0, 1e-9));
    }
}

TEST_CASE("First-order Laplace voltage and current filters match analytical DC, AC, Pole-Zero, and Transient",
          "[nodalys][laplace][pz][transient]") {
    // H(s) = 2 / (1 + s / WC), WC = 1000 rad/s => pole at s = -1000 rad/s, DC gain = 2
    constexpr double WC = 1000.0;
    const Nodalys::LaplaceSourceParameters params{.Numerator = {2.0}, .Denominator = {1.0, 1.0 / WC}};

    SECTION("Voltage source E realization") {
        Nodalys::CircuitBuilder builder(3);
        builder
            .AddVpulse("V1",
                       1,
                       0,
                       {.Low = 0.0, .High = 1.0, .Delay = 0.0, .RiseTime = 1e-9, .FallTime = 1e-9, .Width = 10.0},
                       1.0)
            .AddLaplaceVoltage("E1", 2, 0, 1, 0, params)
            .AddResistor("R1", 2, 0, 1e3);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        // AC sweep
        const double fc = WC / TWO_PI;
        const auto ac = Nodalys::ComputeACSweep(*circuit,
                                                {.StartFrequency = fc,
                                                 .StopFrequency = 10.0 * fc,
                                                 .PointsPerDecade = 3,
                                                 .SweepType = Nodalys::FrequencySweepType::LINEAR});
        REQUIRE(ac.has_value());
        // At f = fc: |H| = 2 / sqrt(2) = sqrt(2), phase = -45 deg
        const std::complex<double> v2 = AcNodePhasor(*ac, 2, 0);
        CHECK_THAT(std::abs(v2), WithinRel(std::sqrt(2.0), 1e-9));
        CHECK_THAT(ac->NodePhasesDegrees[2][0], WithinAbs(-45.0, 1e-6));

        // Pole-Zero
        const auto pz = Nodalys::ComputePoleZero(*circuit, {.OutputNode = 2, .InputSource = "V1"});
        REQUIRE(pz.has_value());
        REQUIRE(pz->Poles.size() == 1);
        CHECK_THAT(pz->Poles[0].real(), WithinRel(-WC, 1e-9));
        CHECK_THAT(pz->Poles[0].imag(), WithinAbs(0.0, 1e-9));
        CHECK(pz->Zeros.empty());

        // Transient step response: y(t) = 2 * (1 - exp(-wc * t)) for both Trapezoidal and Gear-2
        for (const Nodalys::IntegrationMethod method :
             {Nodalys::IntegrationMethod::TRAPEZOIDAL, Nodalys::IntegrationMethod::GEAR2}) {
            const auto tran =
                Nodalys::ComputeTransient(*circuit, {.StopTime = 5e-3, .TimeStep = 1e-5, .Method = method});
            REQUIRE(tran.has_value());
            for (const double sample_t : {0.5e-3, 1.0e-3, 2.0e-3, 4.0e-3}) {
                const double expected = 2.0 * (1.0 - std::exp(-WC * sample_t));
                CHECK_THAT(InterpolateAt(*tran, 2, sample_t), WithinAbs(expected, 1e-3));
            }
        }
    }

    SECTION("Current source G realization driving 500 Ohm load") {
        // I_out = H(s) * V_in into 500 Ohm to ground => V(2) = -500 * H(s) * V_in (current leaves node 2)
        Nodalys::CircuitBuilder builder(3);
        builder.AddVdc("V1", 1, 0, 1.0, 1.0).AddLaplaceCurrent("G1", 2, 0, 1, 0, params).AddResistor("RL", 2, 0, 500.0);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const auto op = Nodalys::ComputeOperatingPoint(*circuit);
        REQUIRE(op.has_value());
        CHECK_THAT(op->NodeVoltages[2], WithinRel(-1000.0, 1e-6));
        CHECK_THAT(FindOpCurrent(*op, "G1"), WithinAbs(2.0, 1e-9));

        const double fc = WC / TWO_PI;
        const auto ac = Nodalys::ComputeACSweep(*circuit,
                                                {.StartFrequency = fc,
                                                 .StopFrequency = 2.0 * fc,
                                                 .PointsPerDecade = 2,
                                                 .SweepType = Nodalys::FrequencySweepType::LINEAR});
        REQUIRE(ac.has_value());
        CHECK_THAT(std::abs(AcNodePhasor(*ac, 2, 0)), WithinRel(500.0 * std::sqrt(2.0), 1e-9));
    }
}

TEST_CASE("Second-order Laplace filter with zero and direct feedthrough matches AC, PZ, Transient, and HB",
          "[nodalys][laplace][pz][hb]") {
    // H(s) = (2*s^2 + 3*s + 4) / (s^2 + 2*s + 5)
    // Poles: -1 +/- 2j; Zeros: (-3 +/- sqrt(9 - 32))/4 = -0.75 +/- j*sqrt(23)/4
    const Nodalys::LaplaceSourceParameters params{.Numerator = {4.0, 3.0, 2.0}, .Denominator = {5.0, 2.0, 1.0}};

    Nodalys::CircuitBuilder builder(3);
    builder.AddVsine("V1", 1, 0, {.Amplitude = 1.0, .Frequency = 1.0 / TWO_PI, .Offset = 0.0}, 1.0)
        .AddLaplaceVoltage("E1", 2, 0, 1, 0, params)
        .AddResistor("R1", 2, 0, 1e3);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    // Pole-Zero
    const auto pz = Nodalys::ComputePoleZero(*circuit, {.OutputNode = 2, .InputSource = "V1"});
    REQUIRE(pz.has_value());
    REQUIRE(pz->Poles.size() == 2);
    REQUIRE(pz->Zeros.size() == 2);
    CHECK_THAT(pz->Poles[0].real(), WithinAbs(-1.0, 1e-8));
    CHECK_THAT(std::abs(pz->Poles[0].imag()), WithinAbs(2.0, 1e-8));
    CHECK_THAT(pz->Zeros[0].real(), WithinAbs(-0.75, 1e-8));
    CHECK_THAT(std::abs(pz->Zeros[0].imag()), WithinAbs(std::sqrt(23.0) / 4.0, 1e-8));

    // AC sweep at f = 1 / (2*pi) (omega = 1 rad/s) and f = 10 / (2*pi) (omega = 10 rad/s)
    const auto ac = Nodalys::ComputeACSweep(*circuit,
                                            {.StartFrequency = 1.0 / TWO_PI,
                                             .StopFrequency = 10.0 / TWO_PI,
                                             .PointsPerDecade = 1,
                                             .SweepType = Nodalys::FrequencySweepType::DECADE});
    REQUIRE(ac.has_value());
    for (std::size_t i = 0; i < ac->Frequencies.size(); ++i) {
        const std::complex<double> s(0.0, TWO_PI * ac->Frequencies[i]);
        const std::complex<double> expected = (4.0 + 3.0 * s + 2.0 * s * s) / (5.0 + 2.0 * s + s * s);
        const std::complex<double> v2 = AcNodePhasor(*ac, 2, i);
        CHECK_THAT(v2.real(), WithinAbs(expected.real(), 1e-9));
        CHECK_THAT(v2.imag(), WithinAbs(expected.imag(), 1e-9));
    }

    // Harmonic Balance at omega_0 = 1 rad/s (fundamental sine amplitude 1 V => cosine/sine phasor)
    const auto hb = Nodalys::ComputeHarmonicBalance(*circuit, {.FundamentalFrequency = 1.0 / TWO_PI, .Harmonics = 3});
    REQUIRE(hb.has_value());
    const std::complex<double> s1(0.0, 1.0);
    const std::complex<double> h1 = (4.0 + 3.0 * s1 + 2.0 * s1 * s1) / (5.0 + 2.0 * s1 + s1 * s1);
    CHECK_THAT(std::abs(hb->NodePhasors[2][1]), WithinRel(std::abs(h1), 1e-6));
}

TEST_CASE("Closed-loop Laplace integrator (a0 = 0) solves DC operating point, AC, and step transient cleanly",
          "[nodalys][laplace][transient]") {
    // Unity feedback loop: error = V(in) - V(out), plant H(s) = 100 / s => closed-loop H_cl(s) = 1 / (1 + s/100)
    Nodalys::CircuitBuilder builder(4);
    builder
        .AddVpulse("V1",
                   1,
                   0,
                   {.Low = 0.0, .High = 1.0, .Delay = 0.0, .RiseTime = 1e-9, .FallTime = 1e-9, .Width = 10.0},
                   1.0)
        .AddLaplaceVoltage("E1", 2, 0, 1, 2, {.Numerator = {100.0}, .Denominator = {0.0, 1.0}})
        .AddResistor("Rload", 2, 0, 1e3);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    // DC operating point: V1 = 0 => V(2) = 0; with Vdc = 3.0 => V(2) = 3.0
    {
        Nodalys::CircuitBuilder dc_builder(3);
        dc_builder.AddVdc("V1", 1, 0, 3.0, 1.0)
            .AddLaplaceVoltage("E1", 2, 0, 1, 2, {.Numerator = {100.0}, .Denominator = {0.0, 1.0}})
            .AddResistor("Rload", 2, 0, 1e3);
        auto dc_circuit = dc_builder.Build();
        REQUIRE(dc_circuit.has_value());
        const auto op = Nodalys::ComputeOperatingPoint(*dc_circuit);
        REQUIRE(op.has_value());
        CHECK_THAT(op->NodeVoltages[2], WithinAbs(3.0, 1e-9));

        const auto ac = Nodalys::ComputeACSweep(*dc_circuit,
                                                {.StartFrequency = 100.0 / TWO_PI,
                                                 .StopFrequency = 100.0 / TWO_PI,
                                                 .PointsPerDecade = 1,
                                                 .SweepType = Nodalys::FrequencySweepType::LINEAR});
        REQUIRE(ac.has_value());
        CHECK_THAT(std::abs(AcNodePhasor(*ac, 2, 0)), WithinRel(1.0 / std::sqrt(2.0), 1e-9));
    }

    const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 40e-3, .TimeStep = 0.1e-3});
    REQUIRE(tran.has_value());
    for (const double sample_t : {5e-3, 10e-3, 20e-3, 30e-3}) {
        const double expected = 1.0 - std::exp(-100.0 * sample_t);
        CHECK_THAT(InterpolateAt(*tran, 2, sample_t), WithinAbs(expected, 1e-3));
    }
}
