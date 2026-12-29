/**
 * @file    linear_regulator_tests.cpp
 * @brief   Tests for the smooth linear voltage regulator (78Lxx / 78xx / 79xx / LM317) Nodalys device across
 *          validation, fixed positive/negative regulation, load regulation, LM317 divider, dropout, current
 *          limiting, AC PSRR, transient ripple rejection, DC/AC KCL, and pole-zero analysis.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <nodalys/nodalys.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double PI = std::numbers::pi;

Nodalys::LinearRegulatorParameters Make7815() {
    return {
        .RegulatedVoltage = 15.0,
        .DropoutVoltage = 2.0,
        .OutputResistance = 0.03,
        .CurrentLimit = 1.5,
        .QuiescentCurrent = 5.0e-3,
        .PsrrDecibels = 60.0,
        .IsAdjustable = false,
    };
}

Nodalys::LinearRegulatorParameters Make7805() {
    return {
        .RegulatedVoltage = 5.0,
        .DropoutVoltage = 2.0,
        .OutputResistance = 0.015,
        .CurrentLimit = 1.5,
        .QuiescentCurrent = 5.0e-3,
        .PsrrDecibels = 68.0,
        .IsAdjustable = false,
    };
}

Nodalys::LinearRegulatorParameters Make7915() {
    return {
        .RegulatedVoltage = -15.0,
        .DropoutVoltage = 2.0,
        .OutputResistance = 0.03,
        .CurrentLimit = 1.5,
        .QuiescentCurrent = 3.0e-3,
        .PsrrDecibels = 60.0,
        .IsAdjustable = false,
    };
}

Nodalys::LinearRegulatorParameters MakeLm317() {
    return {
        .RegulatedVoltage = 1.25,
        .DropoutVoltage = 2.0,
        .OutputResistance = 0.02,
        .CurrentLimit = 1.5,
        .QuiescentCurrent = 50.0e-6,
        .PsrrDecibels = 65.0,
        .IsAdjustable = true,
    };
}

double FindCurrent(const Nodalys::OperatingPointResult &op, const std::string &name) {
    for (const Nodalys::ComponentCurrent &entry : op.Currents) {
        if (entry.Name == name) {
            return entry.Current;
        }
    }
    REQUIRE(false);
    return 0.0;
}

double
FindAcTrace(const std::vector<Nodalys::ComponentTrace> &traces, const std::string &name, const std::size_t index) {
    for (const Nodalys::ComponentTrace &entry : traces) {
        if (entry.Name == name) {
            return entry.Values[index];
        }
    }
    REQUIRE(false);
    return 0.0;
}

std::complex<double> FindAcCurrent(const Nodalys::AcSweepResult &ac, const std::string &name, const std::size_t index) {
    const double mag_db = FindAcTrace(ac.CurrentMagnitudesDecibels, name, index);
    const double phase_deg = FindAcTrace(ac.CurrentPhasesDegrees, name, index);
    return std::polar(std::pow(10.0, mag_db / 20.0), phase_deg * PI / 180.0);
}

Nodalys::Circuit BuildFixedRegulatorCircuit(const double vin_dc,
                                            const double load_ohms,
                                            const Nodalys::LinearRegulatorParameters &params,
                                            const double vin_ac = 0.0) {
    Nodalys::CircuitBuilder builder(2);
    builder.AddVdc("Vin", 1, 0, vin_dc, vin_ac);
    builder.AddLinearRegulator("U1", 1, 0, 2, params);
    builder.AddResistor("Rl", 2, 0, load_ohms);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

} // namespace

TEST_CASE("Linear regulator rejects invalid parameter combinations at compile time", "[linear_regulator]") {
    const auto expect_rejected = [](const Nodalys::LinearRegulatorParameters &params) {
        Nodalys::CircuitBuilder builder(2);
        builder.AddVdc("Vin", 1, 0, 20.0);
        builder.AddLinearRegulator("U1", 1, 0, 2, params);
        builder.AddResistor("Rl", 2, 0, 100.0);
        const auto circuit = builder.Build();
        CHECK_FALSE(circuit.has_value());
    };

    Nodalys::LinearRegulatorParameters bad = Make7815();
    bad.RegulatedVoltage = 0.0;
    expect_rejected(bad);

    bad = Make7815();
    bad.RegulatedVoltage = std::numeric_limits<double>::quiet_NaN();
    expect_rejected(bad);

    bad = Make7815();
    bad.DropoutVoltage = -0.1;
    expect_rejected(bad);

    bad = Make7815();
    bad.OutputResistance = 0.0;
    expect_rejected(bad);

    bad = Make7815();
    bad.CurrentLimit = -1.0;
    expect_rejected(bad);

    bad = Make7815();
    bad.QuiescentCurrent = -1e-3;
    expect_rejected(bad);

    bad = Make7815();
    bad.PsrrDecibels = -10.0;
    expect_rejected(bad);
}

TEST_CASE("Positive 7815 and 7805 regulate output voltage, load regulation, and DC KCL", "[linear_regulator]") {
    const Nodalys::LinearRegulatorParameters p7815 = Make7815();
    Nodalys::Circuit light = BuildFixedRegulatorCircuit(20.0, 1000.0, p7815);
    const auto op_light = Nodalys::ComputeOperatingPoint(light);
    REQUIRE(op_light.has_value());

    const double i_light = op_light->NodeVoltages[2] / 1000.0;
    CHECK_THAT(op_light->NodeVoltages[2], WithinAbs(15.0 + 1e-3 * 3.0 - i_light * 0.03, 1e-3));

    const double i_in = FindCurrent(*op_light, "U1.IN");
    const double i_ref = FindCurrent(*op_light, "U1.REF");
    const double i_out = FindCurrent(*op_light, "U1.OUT");
    CHECK_THAT(i_ref, WithinAbs(-p7815.QuiescentCurrent, 1e-6));
    CHECK_THAT(i_out, WithinAbs(-i_light, 1e-6));
    CHECK_THAT(i_in + i_ref + i_out, WithinAbs(0.0, 1e-12));

    // Load regulation: stepping load from ~15 mA to ~0.5 A drops output by delta_I * Rout
    Nodalys::Circuit heavy = BuildFixedRegulatorCircuit(20.0, 30.0, p7815);
    const auto op_heavy = Nodalys::ComputeOperatingPoint(heavy);
    REQUIRE(op_heavy.has_value());
    const double i_heavy = op_heavy->NodeVoltages[2] / 30.0;
    const double measured_rout = (op_light->NodeVoltages[2] - op_heavy->NodeVoltages[2]) / (i_heavy - i_light);
    CHECK_THAT(measured_rout, WithinRel(p7815.OutputResistance, 1e-3));

    Nodalys::Circuit c7805 = BuildFixedRegulatorCircuit(12.0, 50.0, Make7805());
    const auto op_7805 = Nodalys::ComputeOperatingPoint(c7805);
    REQUIRE(op_7805.has_value());
    CHECK_THAT(op_7805->NodeVoltages[2], WithinAbs(5.0, 5e-3));
}

TEST_CASE("Negative 7915 regulates negative rail with exact KCL on all three terminals", "[linear_regulator]") {
    const Nodalys::LinearRegulatorParameters p7915 = Make7915();
    Nodalys::Circuit circuit = BuildFixedRegulatorCircuit(-20.0, 100.0, p7915);
    const auto op = Nodalys::ComputeOperatingPoint(circuit);
    REQUIRE(op.has_value());

    CHECK_THAT(op->NodeVoltages[2], WithinAbs(-15.0, 1e-2));
    const double i_in = FindCurrent(*op, "U1.IN");
    const double i_ref = FindCurrent(*op, "U1.REF");
    const double i_out = FindCurrent(*op, "U1.OUT");
    // Current flows from GND load into OUT, out of IN into -20 V supply
    CHECK(i_out > 0.14);
    CHECK(i_in < -0.14);
    CHECK_THAT(i_ref, WithinAbs(p7915.QuiescentCurrent, 1e-6));
    CHECK_THAT(i_in + i_ref + i_out, WithinAbs(0.0, 1e-12));
}

TEST_CASE("LM317 resistor divider reproduces Vout = 1.25 * (1 + R2/R1) + Iadj * R2", "[linear_regulator]") {
    constexpr double R1 = 240.0;
    constexpr double R2 = 2400.0;
    const Nodalys::LinearRegulatorParameters lm317 = MakeLm317();
    const double expected_vout = lm317.RegulatedVoltage * (1.0 + R2 / R1) + lm317.QuiescentCurrent * R2;

    Nodalys::CircuitBuilder builder(3);
    builder.AddVdc("Vin", 1, 0, 20.0);
    builder.AddLinearRegulator("U1", 1, 2, 3, lm317); // IN=1, ADJ=2, OUT=3
    builder.AddResistor("R1", 3, 2, R1);
    builder.AddResistor("R2", 2, 0, R2);
    builder.AddResistor("Rl", 3, 0, 1000.0);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto op = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(op.has_value());
    // Exact divider equation includes the small PSRR line-regulation term on V(IN) - V(ADJ) and Rout drop
    const double k_psrr = std::pow(10.0, -lm317.PsrrDecibels / 20.0);
    const double v_headroom =
        (op->NodeVoltages[1] - op->NodeVoltages[2]) - (lm317.RegulatedVoltage + lm317.DropoutVoltage);
    const double v_ref_eff = lm317.RegulatedVoltage + k_psrr * v_headroom;
    const double expected_with_psrr = v_ref_eff * (1.0 + R2 / R1) + lm317.QuiescentCurrent * R2;
    CHECK_THAT(op->NodeVoltages[3], WithinAbs(expected_vout, 30e-3));
    CHECK_THAT(op->NodeVoltages[3], WithinAbs(expected_with_psrr, 5e-3));
    CHECK_THAT(op->NodeVoltages[3] - op->NodeVoltages[2], WithinAbs(lm317.RegulatedVoltage, 5e-3));
    CHECK_THAT(FindCurrent(*op, "U1.REF"), WithinAbs(-lm317.QuiescentCurrent, 1e-6));
}

TEST_CASE("Linear regulator tracks Vin - Vdo in dropout and outputs 0 V when unpowered", "[linear_regulator]") {
    const Nodalys::LinearRegulatorParameters p7815 = Make7815();

    Nodalys::Circuit dropout = BuildFixedRegulatorCircuit(12.0, 1000.0, p7815);
    const auto op_dropout = Nodalys::ComputeOperatingPoint(dropout);
    REQUIRE(op_dropout.has_value());
    CHECK_THAT(op_dropout->NodeVoltages[2], WithinAbs(10.0, 5e-3));

    Nodalys::Circuit zero = BuildFixedRegulatorCircuit(0.0, 1000.0, p7815);
    const auto op_zero = Nodalys::ComputeOperatingPoint(zero);
    REQUIRE(op_zero.has_value());
    CHECK_THAT(op_zero->NodeVoltages[2], WithinAbs(0.0, 1e-9));

    Nodalys::Circuit reverse = BuildFixedRegulatorCircuit(-5.0, 1000.0, p7815);
    const auto op_reverse = Nodalys::ComputeOperatingPoint(reverse);
    REQUIRE(op_reverse.has_value());
    CHECK_THAT(op_reverse->NodeVoltages[2], WithinAbs(0.0, 1e-9));
}

TEST_CASE("Linear regulator smoothly limits load current on heavy overload", "[linear_regulator]") {
    const Nodalys::LinearRegulatorParameters p7815 = Make7815();
    Nodalys::Circuit overload = BuildFixedRegulatorCircuit(20.0, 1.0, p7815);
    const auto op = Nodalys::ComputeOperatingPoint(overload);
    REQUIRE(op.has_value());

    const double i_load = op->NodeVoltages[2] / 1.0;
    CHECK(i_load > 1.45);
    CHECK(i_load < 1.501);
    CHECK_THAT(FindCurrent(*op, "U1.OUT"), WithinAbs(-i_load, 1e-6));
}

TEST_CASE("Linear regulator AC PSRR matches -PsrrDecibels and satisfies AC KCL", "[linear_regulator]") {
    const Nodalys::LinearRegulatorParameters p7815 = Make7815();
    Nodalys::Circuit circuit = BuildFixedRegulatorCircuit(20.0, 1000.0, p7815, 1.0);
    const Nodalys::AcSweepConfig config{.StartFrequency = 100.0, .StopFrequency = 10e3, .PointsPerDecade = 5};
    const auto ac = Nodalys::ComputeACSweep(circuit, config);
    REQUIRE(ac.has_value());
    REQUIRE(!ac->Frequencies.empty());

    const double psrr_measured_db = -ac->NodeMagnitudesDecibels[2][0];
    CHECK_THAT(psrr_measured_db, WithinAbs(p7815.PsrrDecibels, 0.2));

    const std::complex<double> i_in = FindAcCurrent(*ac, "U1.IN", 0);
    const std::complex<double> i_ref = FindAcCurrent(*ac, "U1.REF", 0);
    const std::complex<double> i_out = FindAcCurrent(*ac, "U1.OUT", 0);
    CHECK_THAT(std::abs(i_in + i_ref + i_out), WithinAbs(0.0, 1e-12));

    // Pole-zero analysis runs cleanly on the algebraic nonlinear regulator
    const Nodalys::PoleZeroConfig pz_config{.OutputNode = 2, .InputSource = "Vin"};
    const auto pz = Nodalys::ComputePoleZero(circuit, pz_config);
    CHECK(pz.has_value());
}

TEST_CASE("Linear regulator rejects 120 Hz input ripple in transient simulation", "[linear_regulator]") {
    const Nodalys::LinearRegulatorParameters p7815 = Make7815();
    const Nodalys::SineParameters ripple{
        .Amplitude = 2.0,
        .Frequency = 120.0,
        .Offset = 20.0,
    };

    Nodalys::CircuitBuilder builder(2);
    builder.AddVsine("Vin", 1, 0, ripple);
    builder.AddLinearRegulator("U1", 1, 0, 2, p7815);
    builder.AddResistor("Rl", 2, 0, 100.0);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const Nodalys::TransientConfig config{.StopTime = 20e-3, .TimeStep = 0.2e-3};
    const auto tr = Nodalys::ComputeTransient(*circuit, config);
    REQUIRE(tr.has_value());

    double v_min = std::numeric_limits<double>::infinity();
    double v_max = -std::numeric_limits<double>::infinity();
    for (const double v : tr->NodeVoltages[2]) {
        v_min = std::min(v_min, v);
        v_max = std::max(v_max, v);
    }
    const double output_pk_pk = v_max - v_min;
    // Input is 4.0 Vpk-pk; at 60 dB PSRR output ripple is ~4 mVpk-pk
    CHECK_THAT(output_pk_pk, WithinAbs(4.0 * std::pow(10.0, -p7815.PsrrDecibels / 20.0), 1e-3));
}
