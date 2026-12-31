/**
 * @file    ota_temperature_tests.cpp
 * @brief   Tests for OTA temperature scaling of transconductance, bias pin voltage drop, knee voltage, sweep
 *          idempotence, defensive clamping, and Jacobian consistency across temperature.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "devices/audio/ota_device.h"
#include "devices/thermal.h"
#include "mna/mna_system.h"
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <nodalys/nodalys.h>
#include <numbers>
#include <string>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double NOMINAL_TEMP_C = 27.0;
constexpr double NOMINAL_TEMP_K = NOMINAL_TEMP_C + Nodalys::CELSIUS_TO_KELVIN;
constexpr double LINEARIZING_DIODE_FACTOR = 3.0;
constexpr double BIAS_CURRENT_AMPS = 100.0e-6;
constexpr double LOAD_OHMS = 10.0e3;
constexpr double SUPPLY_VOLTS = 15.0;

Nodalys::OtaParameters MakeCa3080Parameters(const bool linearizing_diodes = false) {
    return {
        .TransconductancePerAmp = 19.2,
        .BiasPinDrop = 0.65,
        .BiasPinResistance = 100.0,
        .MaxBiasCurrent = 2.0e-3,
        .InputResistance = 100.0e3,
        .OutputResistance = 50.0e6,
        .Headroom = 1.0,
        .SupplyCurrent = 0.8e-3,
        .BiasPinDropTempco = -2.0e-3,
        .LinearizingDiodes = linearizing_diodes,
    };
}

Nodalys::OtaParameters MakeLm13700Parameters(const bool linearizing_diodes = false) {
    return {
        .TransconductancePerAmp = 19.2,
        .BiasPinDrop = 1.2,
        .BiasPinResistance = 100.0,
        .MaxBiasCurrent = 2.0e-3,
        .InputResistance = 100.0e3,
        .OutputResistance = 50.0e6,
        .Headroom = 1.2,
        .SupplyCurrent = 1.3e-3,
        .BiasPinDropTempco = -4.0e-3,
        .LinearizingDiodes = linearizing_diodes,
    };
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

double CheckKclSum(const Nodalys::OperatingPointResult &op, const std::string &name) {
    return FindOpCurrent(op, name + ".INP") + FindOpCurrent(op, name + ".INN") + FindOpCurrent(op, name + ".IABC")
         + FindOpCurrent(op, name + ".VDD") + FindOpCurrent(op, name + ".VEE") + FindOpCurrent(op, name + ".OUT");
}

Nodalys::Circuit BuildFixedBiasBench(const Nodalys::OtaParameters &params, const double temp_c) {
    Nodalys::CircuitBuilder builder(6);
    builder.SetTemperature(temp_c, NOMINAL_TEMP_C);
    builder.AddVdc("Vdd", 4, 0, SUPPLY_VOLTS);
    builder.AddVdc("Vee", 5, 0, -SUPPLY_VOLTS);
    builder.AddIdc("Ibias", 0, 3, BIAS_CURRENT_AMPS);
    builder.AddVdc("Vinp", 1, 0, 0.0, 1.0, 0.0);
    builder.AddVdc("Vinn", 2, 0, 0.0);
    builder.AddResistor("Rload", 6, 0, LOAD_OHMS);
    builder.AddOta("U1", 1, 2, 3, 4, 5, 6, params);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

Nodalys::Circuit BuildResistiveBiasBench(const Nodalys::OtaParameters &params,
                                         const double v_ctrl,
                                         const double r_bias,
                                         const double temp_c) {
    Nodalys::CircuitBuilder builder(7);
    builder.SetTemperature(temp_c, NOMINAL_TEMP_C);
    builder.AddVdc("Vdd", 4, 0, 9.0);
    builder.AddVdc("Vee", 5, 0, 0.0);
    builder.AddVdc("Vctrl", 7, 0, v_ctrl);
    builder.AddResistor("Rbias", 7, 3, r_bias);
    builder.AddVdc("Vinp", 1, 0, 4.5, 1.0, 0.0);
    builder.AddVdc("Vinn", 2, 0, 4.5);
    builder.AddResistor("Rload", 6, 0, LOAD_OHMS);
    builder.AddOta("U1", 1, 2, 3, 4, 5, 6, params);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

void VerifyJacobianAtTemperature(const Nodalys::OtaParameters &params,
                                 const double temp_c,
                                 const std::vector<double> &x) {
    constexpr int NUM_NODES = 6;
    constexpr double EPS = 1.0e-6;
    Nodalys::OtaDevice ota(0, 1, 2, 3, 4, 5, params);
    ota.SetTemperature(Nodalys::MakeThermalConditions(temp_c, NOMINAL_TEMP_C));

    Nodalys::MnaSystem sys(NUM_NODES, 0);
    Nodalys::TimeContext dc_time{};
    ota.Stamp(sys, x, dc_time);

    for (int col = 0; col < NUM_NODES; ++col) {
        std::vector<double> x_plus = x;
        std::vector<double> x_minus = x;
        x_plus[static_cast<std::size_t>(col)] += EPS;
        x_minus[static_cast<std::size_t>(col)] -= EPS;

        std::vector<std::complex<double>> unit_ac(NUM_NODES, {0.0, 0.0});
        unit_ac[static_cast<std::size_t>(col)] = {1.0, 0.0};

        std::complex<double> ac_sum{0.0, 0.0};
        for (int row = 0; row < NUM_NODES; ++row) {
            const double fd = (ota.TerminalCurrent(row, x_plus) - ota.TerminalCurrent(row, x_minus)) / (2.0 * EPS);
            const double stamped = sys.Entry(row, col);
            const std::complex<double> ac_entry = ota.AcTerminalCurrent(row, x, unit_ac, 2.0 * std::numbers::pi * 1e3);
            ac_sum += ac_entry;

            const double tol = 1.0e-7 + 1.0e-5 * std::abs(fd);
            CAPTURE(temp_c, row, col, fd, stamped, ac_entry.real(), ac_entry.imag());
            CHECK_THAT(stamped, WithinAbs(fd, tol));
            CHECK_THAT(ac_entry.real(), WithinAbs(fd, tol));
            CHECK_THAT(ac_entry.imag(), WithinAbs(0.0, 1.0e-12));
        }
        CHECK_THAT(std::abs(ac_sum), WithinAbs(0.0, 1.0e-12));
    }
}

} // namespace

TEST_CASE("OTA rejects non-finite bias drop temperature coefficient", "[ota][temperature][validation]") {
    for (const double bad_tc : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
        Nodalys::OtaParameters params = MakeCa3080Parameters();
        params.BiasPinDropTempco = bad_tc;
        Nodalys::CircuitBuilder builder(6);
        builder.AddVdc("Vdd", 4, 0, SUPPLY_VOLTS);
        builder.AddVdc("Vee", 5, 0, -SUPPLY_VOLTS);
        builder.AddOta("Ubad", 1, 2, 3, 4, 5, 6, params);
        const auto circuit = builder.Build();
        REQUIRE_FALSE(circuit.has_value());
        CHECK_THAT(circuit.error(), ContainsSubstring("temperature coefficient"));
    }
}

TEST_CASE("OTA nominal temperature restores exact baseline and repeated sweeps do not double-scale",
          "[ota][temperature]") {
    const Nodalys::OtaParameters params = MakeCa3080Parameters();
    const std::vector<double> state = {0.015, 0.0, 0.72, 9.0, 0.0, 4.2};

    Nodalys::OtaDevice baseline(0, 1, 2, 3, 4, 5, params);
    Nodalys::OtaDevice swept(0, 1, 2, 3, 4, 5, params);

    swept.SetTemperature(Nodalys::MakeThermalConditions(NOMINAL_TEMP_C, NOMINAL_TEMP_C));
    for (int term = 0; term < 6; ++term) {
        CHECK(swept.TerminalCurrent(term, state) == baseline.TerminalCurrent(term, state));
    }

    swept.SetTemperature(Nodalys::MakeThermalConditions(0.0, NOMINAL_TEMP_C));
    swept.SetTemperature(Nodalys::MakeThermalConditions(85.0, NOMINAL_TEMP_C));
    const double out_at_85_first = swept.TerminalCurrent(5, state);
    swept.SetTemperature(Nodalys::MakeThermalConditions(85.0, NOMINAL_TEMP_C));
    CHECK(swept.TerminalCurrent(5, state) == out_at_85_first);

    swept.SetTemperature(Nodalys::MakeThermalConditions(NOMINAL_TEMP_C, NOMINAL_TEMP_C));
    for (int term = 0; term < 6; ++term) {
        CHECK(swept.TerminalCurrent(term, state) == baseline.TerminalCurrent(term, state));
    }
}

TEST_CASE("OTA fixed-IABC transconductance scales as T_nom / T with exact KCL", "[ota][temperature]") {
    constexpr std::array<double, 6> TEMPS_C = {-40.0, 0.0, 27.0, 50.0, 85.0, 125.0};
    const std::array<Nodalys::OtaParameters, 4> presets = {
        MakeCa3080Parameters(false),
        MakeCa3080Parameters(true),
        MakeLm13700Parameters(false),
        MakeLm13700Parameters(true),
    };

    const Nodalys::ConvergenceOptions options{.RelTol = 1.0e-7, .VoltageAbsTol = 1.0e-9};
    for (const Nodalys::OtaParameters &params : presets) {
        const double base_kgm = params.LinearizingDiodes ? params.TransconductancePerAmp / LINEARIZING_DIODE_FACTOR
                                                         : params.TransconductancePerAmp;
        for (const double temp_c : TEMPS_C) {
            const Nodalys::Circuit circuit = BuildFixedBiasBench(params, temp_c);
            const auto op = Nodalys::ComputeOperatingPoint(circuit, options);
            REQUIRE(op.has_value());
            CHECK_THAT(CheckKclSum(*op, "U1"), WithinAbs(0.0, 1.0e-12));
            CHECK_THAT(FindOpCurrent(*op, "U1.IABC"), WithinRel(BIAS_CURRENT_AMPS, 1.0e-6));

            const auto ac =
                Nodalys::ComputeACSweep(circuit,
                                        {.StartFrequency = 1000.0, .StopFrequency = 1000.0, .PointsPerDecade = 1},
                                        options);
            REQUIRE(ac.has_value());
            const double temp_k = temp_c + Nodalys::CELSIUS_TO_KELVIN;
            const double expected_gm = base_kgm * (NOMINAL_TEMP_K / temp_k) * BIAS_CURRENT_AMPS;
            const double r_eff = 1.0 / (1.0 / LOAD_OHMS + 1.0 / params.OutputResistance);
            const double expected_gain_db = 20.0 * std::log10(expected_gm * r_eff);
            CAPTURE(params.BiasPinDrop, params.LinearizingDiodes, temp_c, FindOpCurrent(*op, "U1.IABC"));
            CHECK_THAT(ac->NodeMagnitudesDecibels[6][0], WithinAbs(expected_gain_db, 1.0e-3));
        }
    }
}

TEST_CASE("OTA resistive IABC bias tracks BiasPinDropTempco while net gm still drops with temperature",
          "[ota][temperature]") {
    constexpr double V_CTRL = 9.0;
    constexpr double R_BIAS = 300.0e3;
    const Nodalys::OtaParameters ca3080 = MakeCa3080Parameters();

    const Nodalys::Circuit cold = BuildResistiveBiasBench(ca3080, V_CTRL, R_BIAS, 0.0);
    const Nodalys::Circuit hot = BuildResistiveBiasBench(ca3080, V_CTRL, R_BIAS, 50.0);
    const auto op_cold = Nodalys::ComputeOperatingPoint(cold);
    const auto op_hot = Nodalys::ComputeOperatingPoint(hot);
    REQUIRE(op_cold.has_value());
    REQUIRE(op_hot.has_value());

    const double v_iabc_cold = op_cold->NodeVoltages[3];
    const double v_iabc_hot = op_hot->NodeVoltages[3];
    const double expected_shift = ca3080.BiasPinDropTempco * 50.0;
    CHECK_THAT(v_iabc_hot - v_iabc_cold, WithinAbs(expected_shift, 0.02));
    CHECK(FindOpCurrent(*op_hot, "U1.IABC") > FindOpCurrent(*op_cold, "U1.IABC"));

    const auto ac_cold =
        Nodalys::ComputeACSweep(cold, {.StartFrequency = 1000.0, .StopFrequency = 1000.0, .PointsPerDecade = 1});
    const auto ac_hot =
        Nodalys::ComputeACSweep(hot, {.StartFrequency = 1000.0, .StopFrequency = 1000.0, .PointsPerDecade = 1});
    REQUIRE(ac_cold.has_value());
    REQUIRE(ac_hot.has_value());
    CHECK(ac_hot->NodeMagnitudesDecibels[6][0] < ac_cold->NodeMagnitudesDecibels[6][0]);
}

TEST_CASE("OTA temperature scaling clamps BiasPinDrop non-negative and matches Jacobians at extremes",
          "[ota][temperature]") {
    Nodalys::OtaParameters params = MakeCa3080Parameters();
    params.BiasPinDrop = 0.2;
    params.BiasPinDropTempco = -5.0e-3;
    const std::vector<double> state = {0.01, 0.0, 0.72, 15.0, -15.0, 2.0};

    Nodalys::OtaDevice ota(0, 1, 2, 3, 4, 5, params);
    ota.SetTemperature(Nodalys::MakeThermalConditions(200.0, NOMINAL_TEMP_C));
    const double i_pin = ota.TerminalCurrent(2, state);
    CHECK(std::isfinite(i_pin));
    CHECK(i_pin > 0.0);

    // At 200 C, BiasPinDrop would be negative without clamping and would match the 0 V drop knee.
    Nodalys::OtaParameters zero_drop = params;
    zero_drop.BiasPinDrop = 0.0;
    zero_drop.BiasPinDropTempco = 0.0;
    Nodalys::OtaDevice ref(0, 1, 2, 3, 4, 5, zero_drop);
    ref.SetTemperature(Nodalys::MakeThermalConditions(200.0, NOMINAL_TEMP_C));
    CHECK_THAT(i_pin, WithinAbs(ref.TerminalCurrent(2, state), 1.0e-12));

    VerifyJacobianAtTemperature(MakeLm13700Parameters(), 0.0, {0.02, -0.01, 1.35, 15.0, -15.0, 1.0});
    VerifyJacobianAtTemperature(MakeLm13700Parameters(), 85.0, {0.02, -0.01, 1.05, 15.0, -15.0, 1.0});
    VerifyJacobianAtTemperature(MakeCa3080Parameters(), 0.0, {0.01, 0.0, 0.78, 9.0, 0.0, 4.5});
    VerifyJacobianAtTemperature(MakeCa3080Parameters(), 85.0, {0.01, 0.0, 0.62, 9.0, 0.0, 4.5});
}
