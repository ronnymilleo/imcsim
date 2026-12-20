/**
 * @file    pentode_device_tests.cpp
 * @brief   Tests for the Nodalys Norman Koren vacuum tube pentode: I-V curves, knee roll-off, analytic Jacobian, KCL,
 *          DC bias, AC gain, transient saturation, noise variance, and parameter validation.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "devices/vacuum_tubes/pentode_device.h"
#include "mna/mna_system.h"
#include <algorithm>
#include <cmath>
#include <nodalys/nodalys.h>
#include <string_view>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr Nodalys::PentodeParameters MODEL_EL34{
    .Mu = 12.09,
    .Exponent = 1.454,
    .Kg1 = 793.3,
    .Kg2 = 3522.0,
    .Kp = 46.3,
    .Kvb = 37.3,
    .GridResistance = 2000.0,
    .ControlGridPlateCapacitance = 1.1e-12,
    .ControlGridCathodeCapacitance = 15.0e-12,
    .PlateCathodeCapacitance = 8.0e-12,
    .ScreenGridCathodeCapacitance = 1.0e-12,
};

constexpr Nodalys::PentodeParameters MODEL_EL84{
    .Mu = 19.0,
    .Exponent = 1.35,
    .Kg1 = 711.0,
    .Kg2 = 4107.2,
    .Kp = 110.0,
    .Kvb = 15.0,
    .GridResistance = 2000.0,
    .ControlGridPlateCapacitance = 0.5e-12,
    .ControlGridCathodeCapacitance = 10.8e-12,
    .PlateCathodeCapacitance = 5.5e-12,
    .ScreenGridCathodeCapacitance = 1.0e-12,
};

/**
 * @struct  PentodeNodes
 * @brief   Node indices shared by the pentode bias fixture tests.
 */
struct PentodeNodes {
    static constexpr int PLATE = 1;
    static constexpr int CONTROL_GRID = 2;
    static constexpr int SCREEN_GRID = 3;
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

Nodalys::Circuit
BuildBiasFixture(const Nodalys::PentodeParameters &params, const double vpk, const double vg1k, const double vg2k) {
    Nodalys::CircuitBuilder builder;
    builder.AddVdc("Vp", PentodeNodes::PLATE, 0, vpk);
    builder.AddVdc("Vg1", PentodeNodes::CONTROL_GRID, 0, vg1k);
    builder.AddVdc("Vg2", PentodeNodes::SCREEN_GRID, 0, vg2k);
    builder.AddPentode("V1", PentodeNodes::PLATE, PentodeNodes::CONTROL_GRID, PentodeNodes::SCREEN_GRID, 0, params);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

double SumTerminals(const Nodalys::PentodeDevice &device, const std::vector<double> &x) {
    return device.TerminalCurrent(0, x) + device.TerminalCurrent(1, x) + device.TerminalCurrent(2, x)
         + device.TerminalCurrent(3, x);
}

} // namespace

TEST_CASE("Koren pentode plate and screen currents match EL34 and EL84 datasheet points", "[nodalys][pentode]") {
    // EL34 at Mullard Class-A point Va = 250 V, Vg2 = 250 V, Vg1 = -12.2 V -> Ip ~ 95-100 mA, Ig2 ~ 15 mA
    const auto op_el34 = RunOp(BuildBiasFixture(MODEL_EL34, 250.0, -12.2, 250.0));
    const double ip_el34 = FindCurrent(op_el34, "V1.P");
    const double ig1_el34 = FindCurrent(op_el34, "V1.G1");
    const double ig2_el34 = FindCurrent(op_el34, "V1.G2");
    const double ik_el34 = FindCurrent(op_el34, "V1.K");
    CHECK_THAT(ip_el34, WithinRel(0.095, 0.08));
    CHECK_THAT(ig2_el34, WithinRel(0.015, 0.02));
    CHECK(std::abs(ig1_el34) < 1e-8);
    CHECK_THAT(ip_el34 + ig1_el34 + ig2_el34 + ik_el34, WithinAbs(0.0, 1e-12));

    // EL84 at Va = 250 V, Vg2 = 250 V, Vg1 = -7.3 V -> Ip ~ 48 mA, Ig2 ~ 5.5 mA
    const auto op_el84 = RunOp(BuildBiasFixture(MODEL_EL84, 250.0, -7.3, 250.0));
    const double ip_el84 = FindCurrent(op_el84, "V1.P");
    const double ig1_el84 = FindCurrent(op_el84, "V1.G1");
    const double ig2_el84 = FindCurrent(op_el84, "V1.G2");
    const double ik_el84 = FindCurrent(op_el84, "V1.K");
    CHECK_THAT(ip_el84, WithinRel(0.048, 0.01));
    CHECK_THAT(ig2_el84, WithinRel(0.0055, 0.01));
    CHECK(std::abs(ig1_el84) < 1e-8);
    CHECK_THAT(ip_el84 + ig1_el84 + ig2_el84 + ik_el84, WithinAbs(0.0, 1e-12));
}

TEST_CASE("Pentode plate knee rolls off smoothly via atan(Vpk/Kvb) and cuts off for Vg2k <= 0", "[nodalys][pentode]") {
    const double ip_high = FindCurrent(RunOp(BuildBiasFixture(MODEL_EL34, 400.0, -13.5, 250.0)), "V1.P");
    const double ip_mid = FindCurrent(RunOp(BuildBiasFixture(MODEL_EL34, 250.0, -13.5, 250.0)), "V1.P");
    const double ip_knee = FindCurrent(RunOp(BuildBiasFixture(MODEL_EL34, MODEL_EL34.Kvb, -13.5, 250.0)), "V1.P");
    const double ip_low = FindCurrent(RunOp(BuildBiasFixture(MODEL_EL34, 5.0, -13.5, 250.0)), "V1.P");
    const double ip_neg_plate = FindCurrent(RunOp(BuildBiasFixture(MODEL_EL34, -10.0, -13.5, 250.0)), "V1.P");

    // At Vpk = Kvb, atan(1) = pi/4, so plate current is half of its asymptotic saturation value
    CHECK(ip_high > ip_mid);
    CHECK_THAT(ip_mid / ip_high,
               WithinRel(std::atan(250.0 / MODEL_EL34.Kvb) / std::atan(400.0 / MODEL_EL34.Kvb), 1e-6));
    CHECK_THAT(ip_knee / ip_high, WithinRel(std::atan(1.0) / std::atan(400.0 / MODEL_EL34.Kvb), 1e-6));
    CHECK(ip_low < ip_knee);
    CHECK_THAT(ip_neg_plate, WithinAbs(-10.0 * 1e-12, 1e-15));

    // When screen-cathode voltage is zero or negative, plate and screen collapse to leakage
    const auto op_no_screen = RunOp(BuildBiasFixture(MODEL_EL34, 250.0, -5.0, 0.0));
    CHECK_THAT(FindCurrent(op_no_screen, "V1.P"), WithinAbs(250.0 * 1e-12, 1e-15));
    CHECK_THAT(FindCurrent(op_no_screen, "V1.G2"), WithinAbs(0.0, 1e-15));

    const auto op_neg_screen = RunOp(BuildBiasFixture(MODEL_EL34, 250.0, -5.0, -20.0));
    CHECK_THAT(FindCurrent(op_neg_screen, "V1.P"), WithinAbs(250.0 * 1e-12, 1e-15));
    CHECK_THAT(FindCurrent(op_neg_screen, "V1.G2"), WithinAbs(-20.0 * 1e-12, 1e-15));
}

TEST_CASE("Pentode analytic Jacobian matches central finite differences and preserves KCL", "[nodalys][pentode]") {
    Nodalys::PentodeDevice device(0, 1, 2, 3, MODEL_EL34);
    const std::vector<std::vector<double>> points = {
        {250.0, -13.5, 250.0, 0.0},
        {30.0, -5.0, 220.0, 2.0},
        {300.0, 2.5, 250.0, 1.0}, // Positive control grid conduction
        {250.0, -35.0, 250.0, 0.0},
        {250.0, -5.0, -5.0, 0.0},
        {-20.0, -5.0, 250.0, 0.0},
    };
    const double h = 1e-6;
    const Nodalys::TimeContext dc_time{};

    for (const std::vector<double> &x : points) {
        CHECK_THAT(SumTerminals(device, x), WithinAbs(0.0, 1e-12));

        Nodalys::MnaSystem sys(4, 0);
        device.Stamp(sys, x, dc_time);

        for (int col = 0; col < 4; ++col) {
            std::vector<double> x_plus = x;
            std::vector<double> x_minus = x;
            x_plus[static_cast<std::size_t>(col)] += h;
            x_minus[static_cast<std::size_t>(col)] -= h;
            for (int row = 0; row < 4; ++row) {
                const double fd =
                    (device.TerminalCurrent(row, x_plus) - device.TerminalCurrent(row, x_minus)) / (2.0 * h);
                const double analytic = sys.Entry(row, col);
                CHECK_THAT(analytic, WithinAbs(fd, 1e-6 + 1e-5 * std::abs(fd)));
            }
        }
    }
}

TEST_CASE("Pentode single-ended stage runs OP, AC gain, transient clipping, and noise analysis", "[nodalys][pentode]") {
    constexpr int BPLUS = 1;
    constexpr int PLATE = 2;
    constexpr int IN = 3;
    constexpr int GRID1 = 4;
    constexpr int SCREEN = 5;
    constexpr int CATHODE = 6;

    Nodalys::CircuitBuilder builder;
    builder.AddVdc("Vcc", BPLUS, 0, 250.0);
    builder.AddResistor("Rp", BPLUS, PLATE, 5000.0);
    builder.AddResistor("Rg2", BPLUS, SCREEN, 1000.0);
    builder.AddResistor("Rk", CATHODE, 0, 150.0);
    builder.AddCapacitor("Ck", CATHODE, 0, 47e-6);
    builder.AddResistor("Rg1", GRID1, 0, 470e3);
    builder.AddCapacitor("Cin", IN, GRID1, 47e-9);
    builder.AddVsine("Vin", IN, 0, {.Amplitude = 10.0, .Frequency = 1000.0, .Offset = 0.0}, 1.0, 0.0);
    builder.AddPentode("V1", PLATE, GRID1, SCREEN, CATHODE, MODEL_EL84);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto op = RunOp(*circuit);
    const double vp = op.NodeVoltages[PLATE];
    const double vk = op.NodeVoltages[CATHODE];
    const double vg2 = op.NodeVoltages[SCREEN];
    // Self-biased EL84 rests near 25..40 mA with cathode around 4..6 V and screen near 240..248 V
    CHECK(vk > 3.0);
    CHECK(vk < 9.0);
    CHECK(vp > 40.0);
    CHECK(vp < 200.0);
    CHECK(vg2 > 220.0);
    CHECK(vg2 < 250.0);

    const Nodalys::AcSweepConfig ac_config{.StartFrequency = 1e3,
                                           .StopFrequency = 1e3,
                                           .PointsPerDecade = 1,
                                           .SweepType = Nodalys::FrequencySweepType::LINEAR};
    const auto ac = Nodalys::ComputeACSweep(*circuit, ac_config);
    REQUIRE(ac.has_value());
    const double gain = std::pow(10.0, ac->NodeMagnitudesDecibels[PLATE][0] / 20.0);
    // With gm ~ 9 mA/V and Rp = 5k, midband inverting gain is roughly 25..55x
    CHECK(gain > 15.0);
    CHECK(gain < 80.0);

    const auto tran = Nodalys::ComputeTransient(*circuit, {.StopTime = 4e-3, .TimeStep = 20e-6});
    REQUIRE(tran.has_value());
    double min_vp = vp;
    double max_vp = vp;
    for (const double v : tran->NodeVoltages[PLATE]) {
        min_vp = std::min(min_vp, v);
        max_vp = std::max(max_vp, v);
    }
    CHECK(max_vp - min_vp > 100.0);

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

TEST_CASE("Pentode compiler rejects invalid parameters", "[nodalys][pentode]") {
    Nodalys::PentodeParameters bad_kg2 = MODEL_EL34;
    bad_kg2.Kg2 = 0.0;
    Nodalys::PentodeParameters bad_cg2k = MODEL_EL34;
    bad_cg2k.ScreenGridCathodeCapacitance = -1e-12;
    Nodalys::PentodeParameters bad_ex = MODEL_EL34;
    bad_ex.Exponent = 1.0;

    for (const Nodalys::PentodeParameters &candidate : {bad_kg2, bad_cg2k, bad_ex}) {
        Nodalys::CircuitBuilder builder;
        builder.AddVdc("Vp", 1, 0, 250.0);
        builder.AddPentode("V1", 1, 0, 1, 0, candidate);
        CHECK_FALSE(builder.Build().has_value());
    }
}
