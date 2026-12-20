/**
 * @file    triode_device_tests.cpp
 * @brief   Tests for the Nodalys Norman Koren vacuum tube triode: I-V curves, analytic Jacobian, DC bias, AC gain,
 *          transient positive-grid clipping, noise variance, and parameter validation.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "devices/vacuum_tubes/triode_device.h"
#include "mna/mna_system.h"
#include <algorithm>
#include <cmath>
#include <nodalys/nodalys.h>
#include <string_view>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr Nodalys::TriodeParameters MODEL_12AX7{
    .Mu = 104.3,
    .Exponent = 1.138,
    .Kg1 = 937.9,
    .Kp = 665.5,
    .Kvb = 9332.2,
    .GridResistance = 2000.0,
    .GridPlateCapacitance = 1.7e-12,
    .GridCathodeCapacitance = 1.6e-12,
    .PlateCathodeCapacitance = 0.46e-12,
};

constexpr Nodalys::TriodeParameters MODEL_12AU7{
    .Mu = 22.0,
    .Exponent = 1.325,
    .Kg1 = 1420.1,
    .Kp = 71.3,
    .Kvb = 939.6,
    .GridResistance = 2000.0,
    .GridPlateCapacitance = 1.5e-12,
    .GridCathodeCapacitance = 1.6e-12,
    .PlateCathodeCapacitance = 0.4e-12,
};

/**
 * @struct  TriodeNodes
 * @brief   Node indices shared by the triode bias fixture tests.
 */
struct TriodeNodes {
    static constexpr int PLATE = 1;
    static constexpr int GRID = 2;
    static constexpr int CATHODE = 3;
};

Nodalys::OperatingPointResult RunOp(const Nodalys::Circuit &circuit) {
    auto result = Nodalys::ComputeOperatingPoint(circuit);
    if (!result.has_value()) {
        FAIL("operating point failed: " << result.error());
    }
    return std::move(*result);
}

double FindCurrent(const Nodalys::OperatingPointResult &result, const std::string_view name) {
    const auto it = std::ranges::find(result.Currents, name, &Nodalys::ComponentCurrent::Name);
    REQUIRE(it != result.Currents.end());
    return it->Current;
}

const std::vector<double> &FindTrace(const Nodalys::TransientResult &result, const std::string_view name) {
    const auto it = std::ranges::find(result.Currents, name, &Nodalys::ComponentTrace::Name);
    REQUIRE(it != result.Currents.end());
    return it->Values;
}

Nodalys::Circuit BuildBiasFixture(const Nodalys::TriodeParameters &params, const double vpk, const double vgk) {
    Nodalys::CircuitBuilder builder;
    builder.AddVdc("Vp", TriodeNodes::PLATE, 0, vpk);
    builder.AddVdc("Vg", TriodeNodes::GRID, 0, vgk);
    builder.AddTriode("V1", TriodeNodes::PLATE, TriodeNodes::GRID, 0, params);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

} // namespace

TEST_CASE("Koren triode plate current matches 12AX7 and 12AU7 reference points", "[nodalys][triode]") {
    // 12AX7 at Vpk = 250 V, Vgk = -2 V conducts around 1.2 mA
    const auto op_12ax7 = RunOp(BuildBiasFixture(MODEL_12AX7, 250.0, -2.0));
    const double ip_12ax7 = FindCurrent(op_12ax7, "V1.P");
    const double ig_12ax7 = FindCurrent(op_12ax7, "V1.G");
    const double ik_12ax7 = FindCurrent(op_12ax7, "V1.K");
    CHECK_THAT(ip_12ax7, WithinAbs(1.2e-3, 0.35e-3));
    CHECK(std::abs(ig_12ax7) < 1e-8);
    CHECK_THAT(ip_12ax7 + ig_12ax7 + ik_12ax7, WithinAbs(0.0, 1e-12));

    // 12AU7 at Vpk = 250 V, Vgk = -8.5 V conducts around 10 mA
    const auto op_12au7 = RunOp(BuildBiasFixture(MODEL_12AU7, 250.0, -8.5));
    const double ip_12au7 = FindCurrent(op_12au7, "V1.P");
    CHECK(ip_12au7 > 5e-3);
    CHECK(ip_12au7 < 16e-3);

    // Negative plate voltage cuts plate current down to gmin leakage
    const auto op_reverse = RunOp(BuildBiasFixture(MODEL_12AX7, -50.0, -1.0));
    CHECK_THAT(FindCurrent(op_reverse, "V1.P"), WithinAbs(-50.0 * 1e-12, 1e-12));
}

TEST_CASE("TriodeDevice analytic Jacobian matches central finite differences", "[nodalys][triode]") {
    Nodalys::TriodeDevice device(0, 1, -1, MODEL_12AX7);
    constexpr double EPS = 1e-5;
    const Nodalys::TimeContext dc{};

    const std::vector<std::pair<double, double>> bias_points = {
        {250.0, -6.0}, // Deep cutoff
        {250.0, -2.0}, // Class-A active
        {150.0, -1.0}, // High-current active
        {100.0, 0.0},  // Grid knee
        {100.0, 1.5},  // Positive grid conduction
        {-20.0, -1.0}, // Reverse plate
    };

    for (const auto &[vpk, vgk] : bias_points) {
        CAPTURE(vpk, vgk);
        const std::vector<double> x = {vpk, vgk};
        Nodalys::MnaSystem sys(2, 0);
        device.Stamp(sys, x, dc);

        // Extract stamped Jacobian entries directly: dIp/dVpk = A(0,0), dIp/dVgk = A(0,1), dIg/dVgk = A(1,1)
        const double gp = sys.Entry(0, 0);
        const double gm = sys.Entry(0, 1);
        const double ggk = sys.Entry(1, 1);

        const double ip_p_hi = device.TerminalCurrent(0, {vpk + EPS, vgk});
        const double ip_p_lo = device.TerminalCurrent(0, {vpk - EPS, vgk});
        const double gp_fd = (ip_p_hi - ip_p_lo) / (2.0 * EPS);

        const double ip_g_hi = device.TerminalCurrent(0, {vpk, vgk + EPS});
        const double ip_g_lo = device.TerminalCurrent(0, {vpk, vgk - EPS});
        const double gm_fd = (ip_g_hi - ip_g_lo) / (2.0 * EPS);

        const double ig_g_hi = device.TerminalCurrent(1, {vpk, vgk + EPS});
        const double ig_g_lo = device.TerminalCurrent(1, {vpk, vgk - EPS});
        const double ggk_fd = (ig_g_hi - ig_g_lo) / (2.0 * EPS);

        CHECK_THAT(gp, WithinAbs(gp_fd, std::max(1e-9, std::abs(gp_fd) * 1e-4)));
        CHECK_THAT(gm, WithinAbs(gm_fd, std::max(1e-9, std::abs(gm_fd) * 1e-4)));
        CHECK_THAT(ggk, WithinAbs(ggk_fd, std::max(1e-9, std::abs(ggk_fd) * 1e-4)));
    }
}

TEST_CASE("Triode common-cathode stage gives expected DC bias, AC gain, and noise", "[nodalys][triode]") {
    constexpr int BPLUS = 1;
    constexpr int PLATE = 2;
    constexpr int GRID = 3;
    constexpr int CATHODE = 4;

    Nodalys::CircuitBuilder builder;
    builder.AddVdc("B1", BPLUS, 0, 250.0);
    builder.AddResistor("Rp", BPLUS, PLATE, 100e3);
    builder.AddResistor("Rk", CATHODE, 0, 1.5e3);
    builder.AddCapacitor("Ck", CATHODE, 0, 22e-6);
    builder.AddResistor("Rg", GRID, 0, 1e6);
    builder.AddVdc("Vin", GRID, 0, 0.0, 1.0);
    builder.AddTriode("V1", PLATE, GRID, CATHODE, MODEL_12AX7);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto op = RunOp(*circuit);
    // Classic 12AX7 self-biased stage: ~0.9-1.2 mA plate current, ~1.4-1.8 V cathode, ~130-160 V plate
    CHECK(op.NodeVoltages[PLATE] > 120.0);
    CHECK(op.NodeVoltages[PLATE] < 190.0);
    CHECK(op.NodeVoltages[CATHODE] > 0.9);
    CHECK(op.NodeVoltages[CATHODE] < 2.2);

    // Midband AC gain with bypassed cathode should be strongly inverting (~55-75x)
    const Nodalys::AcSweepConfig ac_config{.StartFrequency = 1e3,
                                           .StopFrequency = 1e3,
                                           .PointsPerDecade = 1,
                                           .SweepType = Nodalys::FrequencySweepType::LINEAR};
    const auto ac = Nodalys::ComputeACSweep(*circuit, ac_config);
    REQUIRE(ac.has_value());
    const double gain_mag = std::pow(10.0, ac->NodeMagnitudesDecibels[PLATE][0] / 20.0);
    CHECK(gain_mag > 45.0);
    CHECK(gain_mag < 85.0);

    // Output noise at 1 kHz should be finite and positive, including V1 contribution
    const Nodalys::NoiseConfig noise_config{
        .OutputPositiveNode = PLATE,
        .OutputNegativeNode = 0,
        .InputSource = "Vin",
        .StartFrequency = 1e3,
        .StopFrequency = 1e3,
        .PointsPerDecade = 1,
        .SweepType = Nodalys::FrequencySweepType::LINEAR,
    };
    const auto noise = Nodalys::ComputeNoise(*circuit, noise_config);
    REQUIRE(noise.has_value());
    REQUIRE(noise->OutputDensities.size() == 1);
    CHECK(noise->OutputDensities[0] > 1e-10);
    CHECK(std::isfinite(noise->OutputDensities[0]));
}

TEST_CASE("Triode grid draws current when driven positive in a transient overdrive", "[nodalys][triode]") {
    constexpr int BPLUS = 1;
    constexpr int PLATE = 2;
    constexpr int GRID = 3;
    constexpr int SOURCE = 4;

    Nodalys::CircuitBuilder builder;
    builder.AddVdc("B1", BPLUS, 0, 250.0);
    builder.AddResistor("Rp", BPLUS, PLATE, 100e3);
    builder.AddResistor("Rg", SOURCE, GRID, 68e3);
    builder.AddVsine("Vin", SOURCE, 0, {.Amplitude = 5.0, .Frequency = 1e3, .Offset = 0.0});
    builder.AddTriode("V1", PLATE, GRID, 0, MODEL_12AX7);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const Nodalys::TransientConfig config{.StopTime = 1e-3, .TimeStep = 10e-6, .MaxStep = 10e-6};
    const auto tran = Nodalys::ComputeTransient(*circuit, config);
    REQUIRE(tran.has_value());
    const std::vector<double> &grid_current = FindTrace(*tran, "V1.G");
    const double max_grid_current = *std::ranges::max_element(grid_current);
    const double min_grid_current = *std::ranges::min_element(grid_current);
    // 5 V sine through 68 kOhm stopper + 2 kOhm Rgi peaks near 71 uA
    CHECK(max_grid_current > 50e-6);
    CHECK(max_grid_current < 90e-6);
    CHECK(std::abs(min_grid_current) < 1e-5);
}

TEST_CASE("Triode compilation rejects invalid Koren parameters", "[nodalys][triode]") {
    Nodalys::TriodeParameters bad = MODEL_12AX7;
    bad.Mu = 0.0;
    {
        Nodalys::CircuitBuilder builder;
        builder.AddTriode("V1", 1, 2, 0, bad);
        CHECK_FALSE(builder.Build().has_value());
    }
    bad = MODEL_12AX7;
    bad.Exponent = 1.0;
    {
        Nodalys::CircuitBuilder builder;
        builder.AddTriode("V1", 1, 2, 0, bad);
        CHECK_FALSE(builder.Build().has_value());
    }
    bad = MODEL_12AX7;
    bad.GridResistance = 0.0;
    {
        Nodalys::CircuitBuilder builder;
        builder.AddTriode("V1", 1, 2, 0, bad);
        CHECK_FALSE(builder.Build().has_value());
    }
    bad = MODEL_12AX7;
    bad.GridPlateCapacitance = -1e-12;
    {
        Nodalys::CircuitBuilder builder;
        builder.AddTriode("V1", 1, 2, 0, bad);
        CHECK_FALSE(builder.Build().has_value());
    }
}
