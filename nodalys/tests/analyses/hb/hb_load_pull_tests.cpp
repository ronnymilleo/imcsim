/**
 * @file    hb_load_pull_tests.cpp
 * @brief   Tests of the harmonic balance load-pull against the power a Thevenin source delivers into a load, past
 *          compression and when stopped.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <nodalys/nodalys.h>

#include <cmath>
#include <complex>
#include <cstddef>
#include <numbers>
#include <utility>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double REFERENCE_OHMS = 50.0;
constexpr double FUNDAMENTAL_HERTZ = 1e6;
constexpr double SERIES_OHMS = 25.0;
constexpr double SERIES_REACTANCE_OHMS = 50.0;
/// Loads within a radius of 7 grid steps of the center, the lattice points of a circle of radius 7.
constexpr int LOADS_OF_FIFTEEN_PER_SIDE = 149;

/**
 * @brief   A series resistor and inductor between two 50 Ohm ports, so port 2 sees a Thevenin source of 75 + j50 Ohm.
 */
Nodalys::Circuit MakeSeriesImpedance() {
    Nodalys::CircuitBuilder builder;
    builder.AddResistor("RS", 1, 3, SERIES_OHMS);
    builder.AddInductor("LS", 3, 2, SERIES_REACTANCE_OHMS / (2.0 * std::numbers::pi * FUNDAMENTAL_HERTZ));
    builder.AddPort(1, 1, REFERENCE_OHMS);
    builder.AddPort(2, 2, REFERENCE_OHMS);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

/**
 * @brief   A 100 Ohm series resistor into anti-parallel diodes across port 2, which clamp its voltage near 0.7 V.
 */
Nodalys::Circuit MakeDiodeLimiter() {
    Nodalys::CircuitBuilder builder;
    builder.AddResistor("RS", 1, 2, 100.0);
    builder.AddDiode("D1", 2, 0, {});
    builder.AddDiode("D2", 0, 2, {});
    builder.AddPort(1, 1, REFERENCE_OHMS);
    builder.AddPort(2, 2, REFERENCE_OHMS);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

/**
 * @brief   The transducer gain of a Thevenin source behind the source impedance into a load, in decibels.
 * @details The source of port 1 is open-circuit \f$2 a_1 \sqrt{Z_0}\f$, so \f$P_{in} = |V|^2 / (8 Z_0)\f$ and the load
 *          takes \f$|V|^2 \operatorname{Re}(Z_L) / (2 |Z_S + Z_L|^2)\f$.
 */
double TheveninGainDecibels(const std::complex<double> source_ohms, const std::complex<double> load_ohms) {
    return 10.0 * std::log10(4.0 * REFERENCE_OHMS * load_ohms.real() / std::norm(source_ohms + load_ohms));
}

std::complex<double> ToImpedance(const std::complex<double> reflection) {
    return REFERENCE_OHMS * (1.0 + reflection) / (1.0 - reflection);
}

Nodalys::LoadPullConfig MakeConfig(const double input_dbm, const double radius, const int points_per_side) {
    return {.Balance = {.FundamentalFrequency = FUNDAMENTAL_HERTZ, .Harmonics = 3},
            .InputPowerDbm = input_dbm,
            .GridCenter = {0.0, 0.0},
            .GridRadius = radius,
            .PointsPerSide = points_per_side};
}

} // namespace

TEST_CASE("The load-pull of a Thevenin source matches the power it delivers, which peaks at the conjugate match",
          "[nodalys][hb][load_pull]") {
    const Nodalys::Circuit circuit = MakeSeriesImpedance();
    std::vector<Nodalys::LoadPullPoint> streamed;
    Nodalys::LoadPullConfig config = MakeConfig(0.0, 0.9, 15);
    config.OnPoint = [&streamed](const Nodalys::LoadPullPoint &point) { streamed.push_back(point); };
    std::vector<Nodalys::DiagnosticMessage> messages;
    const auto load_pull = Nodalys::ComputeHarmonicBalanceLoadPull(circuit, config, {}, &messages);
    REQUIRE(load_pull.has_value());
    CHECK(load_pull->IsComplete);
    CHECK(load_pull->Warnings.empty());
    CHECK(load_pull->LoadCount == LOADS_OF_FIFTEEN_PER_SIDE);
    REQUIRE(load_pull->Points.size() == static_cast<std::size_t>(LOADS_OF_FIFTEEN_PER_SIDE));
    CHECK(streamed.size() == load_pull->Points.size());
    CHECK(load_pull->OutputReferenceOhms == REFERENCE_OHMS);
    CHECK_FALSE(messages.empty());

    const std::complex<double> source_ohms(REFERENCE_OHMS + SERIES_OHMS, SERIES_REACTANCE_OHMS);
    const Nodalys::LoadPullPoint *best = &load_pull->Points.front();
    for (const Nodalys::LoadPullPoint &point : load_pull->Points) {
        INFO(point.Row << ", " << point.Column);
        const std::complex<double> load_ohms = ToImpedance(point.LoadReflection);
        CHECK_THAT(point.LoadImpedance.real(), WithinRel(load_ohms.real(), 1e-12));
        CHECK_THAT(point.LoadImpedance.imag(), WithinAbs(load_ohms.imag(), 1e-9 * std::abs(load_ohms)));
        CHECK_THAT(point.GainDecibels, WithinAbs(TheveninGainDecibels(source_ohms, load_ohms), 1e-6));
        CHECK_THAT(point.OutputPowerDbm, WithinAbs(load_pull->InputPowerDbm + point.GainDecibels, 1e-9));
        // A passive two-port has no supply, so it has no power-added efficiency
        CHECK_FALSE(point.PowerAddedEfficiencyPercent.has_value());
        if (point.OutputPowerDbm > best->OutputPowerDbm) {
            best = &point;
        }
    }

    // The most power goes into the conjugate of the source impedance, within a step of the grid, and it is close to
    // the power available, Z0 / Re(Zs) of the input power
    const std::complex<double> conjugate_match =
        (std::conj(source_ohms) - REFERENCE_OHMS) / (std::conj(source_ohms) + REFERENCE_OHMS);
    const double grid_step = 2.0 * 0.9 / 14.0;
    CHECK(std::abs(best->LoadReflection - conjugate_match) < grid_step);
    CHECK_THAT(best->GainDecibels, WithinAbs(10.0 * std::log10(REFERENCE_OHMS / source_ohms.real()), 0.1));
}

TEST_CASE("The load-pull of a diode limiter follows the linear divider at low power and compresses at high power",
          "[nodalys][hb][load_pull]") {
    const Nodalys::Circuit circuit = MakeDiodeLimiter();
    const std::complex<double> source_ohms(REFERENCE_OHMS + 100.0, 0.0);

    // At low power the diodes are off, and every load sees the 150 Ohm source
    Nodalys::LoadPullConfig config = MakeConfig(-30.0, 0.8, 9);
    config.Balance.Harmonics = 7;
    const auto small_signal = Nodalys::ComputeHarmonicBalanceLoadPull(circuit, config);
    REQUIRE(small_signal.has_value());
    CHECK(small_signal->IsComplete);
    REQUIRE(small_signal->Points.size() == static_cast<std::size_t>(small_signal->LoadCount));
    for (const Nodalys::LoadPullPoint &point : small_signal->Points) {
        CHECK_THAT(point.GainDecibels,
                   WithinAbs(TheveninGainDecibels(source_ohms, ToImpedance(point.LoadReflection)), 0.01));
    }

    // At high power the diodes clamp the output, so no load takes more than the divider would give it and a matched
    // load, whose voltage would swing well past the clamp, takes much less; each load starts from a neighbour that is
    // close, so it takes few iterations
    config.InputPowerDbm = 20.0;
    const auto large_signal = Nodalys::ComputeHarmonicBalanceLoadPull(circuit, config);
    REQUIRE(large_signal.has_value());
    CHECK(large_signal->IsComplete);
    REQUIRE(large_signal->Points.size() == small_signal->Points.size());
    CHECK(large_signal->Points.front().GainDecibels < small_signal->Points.front().GainDecibels - 3.0);
    for (std::size_t index = 0; index < large_signal->Points.size(); ++index) {
        const Nodalys::LoadPullPoint &point = large_signal->Points[index];
        CHECK(std::isfinite(point.OutputPowerDbm));
        CHECK(point.GainDecibels < small_signal->Points[index].GainDecibels + 0.01);
        if (index > 0) {
            CHECK(point.Iterations <= 30);
        }
    }
}

TEST_CASE("A load-pull stops between loads and keeps the ones it made", "[nodalys][hb][load_pull]") {
    const Nodalys::Circuit circuit = MakeSeriesImpedance();
    Nodalys::LoadPullConfig config = MakeConfig(0.0, 0.5, 7);
    int points_made = 0;
    config.OnPoint = [&points_made](const Nodalys::LoadPullPoint &) { ++points_made; };
    config.Balance.ShouldStop = [&points_made] { return points_made >= 5; };
    const auto load_pull = Nodalys::ComputeHarmonicBalanceLoadPull(circuit, config);
    REQUIRE(load_pull.has_value());
    CHECK(load_pull->Points.size() == 5);
    CHECK(load_pull->LoadCount > 5);
    CHECK_FALSE(load_pull->IsComplete);
    REQUIRE(load_pull->Warnings.size() == 1);
    CHECK(load_pull->Warnings.front().contains("stopped"));

    config.Balance.ShouldStop = [] { return true; };
    CHECK_FALSE(Nodalys::ComputeHarmonicBalanceLoadPull(circuit, config).has_value());
}

TEST_CASE("A load-pull refuses a circuit without two ports, a grid off the chart and an input power that is not finite",
          "[nodalys][hb][load_pull]") {
    Nodalys::CircuitBuilder builder;
    builder.AddResistor("R1", 1, 0, 50.0);
    builder.AddPort(1, 1, REFERENCE_OHMS);
    auto one_port = builder.Build();
    REQUIRE(one_port.has_value());
    const auto refused = Nodalys::ComputeHarmonicBalanceLoadPull(*one_port, MakeConfig(0.0, 0.5, 5));
    REQUIRE_FALSE(refused.has_value());
    CHECK(refused.error().contains("two ports"));

    const Nodalys::Circuit circuit = MakeSeriesImpedance();
    Nodalys::LoadPullConfig off_chart = MakeConfig(0.0, 0.5, 5);
    off_chart.GridCenter = {0.6, 0.0};
    CHECK_FALSE(Nodalys::ComputeHarmonicBalanceLoadPull(circuit, off_chart).has_value());
    CHECK_FALSE(Nodalys::ComputeHarmonicBalanceLoadPull(circuit, MakeConfig(0.0, 0.5, 1)).has_value());
    CHECK_FALSE(Nodalys::ComputeHarmonicBalanceLoadPull(circuit, MakeConfig(std::nan(""), 0.5, 5)).has_value());

    Nodalys::LoadPullConfig two_tone = MakeConfig(0.0, 0.5, 3);
    two_tone.Balance.SecondTone = Nodalys::HarmonicBalanceTone{.Frequency = 1.1e3};
    const auto two_tone_refused = Nodalys::ComputeHarmonicBalanceLoadPull(circuit, two_tone);
    REQUIRE_FALSE(two_tone_refused.has_value());
    CHECK(two_tone_refused.error().contains("second tone"));
}
