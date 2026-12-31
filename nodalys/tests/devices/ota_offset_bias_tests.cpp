/**
 * @file    ota_offset_bias_tests.cpp
 * @brief   Tests for OTA differential input offset voltage and input bias/offset currents across sign conventions,
 *          matched/unbalanced source resistances, independent input currents, supply gating, KCL, finite-difference
 *          Jacobians, AC phasors, and compiler validation.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "devices/audio/ota_device.h"
#include "mna/mna_system.h"
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <nodalys/nodalys.h>
#include <string>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double SUPPLY_VOLTS = 15.0;
constexpr double LOAD_OHMS = 1.0e3;
constexpr double INPUT_RESISTANCE_OHMS = 100.0e3;
constexpr double GM_PER_AMP = 19.2;

/**
 * @struct  BiasSplitCase
 * @brief   Expected per-pin input currents for one `(IB, IOS)` combination.
 */
struct BiasSplitCase {
    double Ib = 0.0;
    double Ios = 0.0;
    double ExpectedPos = 0.0;
    double ExpectedNeg = 0.0;
};

Nodalys::OtaParameters MakeCa3080(const double v_os = 0.0, const double i_b = 0.0, const double i_os = 0.0) {
    return {
        .TransconductancePerAmp = GM_PER_AMP,
        .BiasPinDrop = 0.65,
        .BiasPinResistance = 100.0,
        .MaxBiasCurrent = 2.0e-3,
        .InputResistance = INPUT_RESISTANCE_OHMS,
        .OutputResistance = 50.0e6,
        .Headroom = 1.0,
        .SupplyCurrent = 0.8e-3,
        .BiasPinDropTempco = -2.0e-3,
        .InputCapacitance = 0.0,
        .OutputCapacitance = 0.0,
        .DiodeBiasCurrent = 0.0,
        .InputOffsetVoltage = v_os,
        .InputBiasCurrent = i_b,
        .InputOffsetCurrent = i_os,
        .LinearizingDiodes = false,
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

double OpKclSum(const Nodalys::OperatingPointResult &op, const std::string &name) {
    return FindOpCurrent(op, name + ".INP") + FindOpCurrent(op, name + ".INN") + FindOpCurrent(op, name + ".IABC")
         + FindOpCurrent(op, name + ".VDD") + FindOpCurrent(op, name + ".VEE") + FindOpCurrent(op, name + ".OUT");
}

Nodalys::Circuit BuildBench(const Nodalys::OtaParameters &params,
                            const double i_abc,
                            const double v_in_pos,
                            const double v_in_neg,
                            const double r_src_pos = 0.0,
                            const double r_src_neg = 0.0) {
    // Nodes: 1=INP_SRC, 2=INN_SRC, 3=IABC, 4=VDD, 5=VEE, 6=OUT, 7=INP, 8=INN.
    const int node_count = (r_src_pos > 0.0 || r_src_neg > 0.0) ? 8 : 6;
    Nodalys::CircuitBuilder builder(node_count);
    builder.AddVdc("Vdd", 4, 0, SUPPLY_VOLTS * 0.5);
    builder.AddVdc("Vee", 5, 0, -SUPPLY_VOLTS * 0.5);
    builder.AddIdc("Iabc", 4, 3, i_abc);
    builder.AddResistor("Rload", 6, 0, LOAD_OHMS);

    int in_pos_node = 1;
    int in_neg_node = 2;
    builder.AddVdc("Vinp", 1, 0, v_in_pos);
    builder.AddVdc("Vinn", 2, 0, v_in_neg);
    if (r_src_pos > 0.0) {
        builder.AddResistor("RsPos", 1, 7, r_src_pos);
        in_pos_node = 7;
    }
    if (r_src_neg > 0.0) {
        builder.AddResistor("RsNeg", 2, 8, r_src_neg);
        in_neg_node = 8;
    }
    builder.AddOta("U1", in_pos_node, in_neg_node, 3, 4, 5, 6, params);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    return std::move(*circuit);
}

} // namespace

TEST_CASE("OTA zero offset and zero bias currents reproduce legacy reference exactly", "[ota][offset][bias]") {
    const Nodalys::ConvergenceOptions options{.RelTol = 1.0e-8, .VoltageAbsTol = 1.0e-11};
    const Nodalys::OtaParameters params = MakeCa3080(0.0, 0.0, 0.0);
    const Nodalys::Circuit circuit = BuildBench(params, 200.0e-6, 0.01, 0.0);
    const auto op = Nodalys::ComputeOperatingPoint(circuit, options);
    REQUIRE(op.has_value());
    CHECK_THAT(FindOpCurrent(*op, "U1.INP"), WithinAbs(0.01 / INPUT_RESISTANCE_OHMS, 1.0e-12));
    CHECK_THAT(FindOpCurrent(*op, "U1.INN"), WithinAbs(-0.01 / INPUT_RESISTANCE_OHMS, 1.0e-12));
    CHECK_THAT(FindOpCurrent(*op, "U1.OUT"), WithinRel(-200.0e-6 * std::tanh(GM_PER_AMP * 0.01), 1.0e-4));
    CHECK_THAT(OpKclSum(*op, "U1"), WithinAbs(0.0, 1.0e-12));
}

TEST_CASE("OTA signed input offset voltage shifts transconductance without injecting input current",
          "[ota][offset][bias]") {
    const Nodalys::ConvergenceOptions options{.RelTol = 1.0e-8, .VoltageAbsTol = 1.0e-11};
    constexpr double I_ABC = 200.0e-6;
    constexpr double V_OS = 5.0e-3;
    const double expected_i_out = I_ABC * std::tanh(GM_PER_AMP * V_OS);

    const auto op_pos = Nodalys::ComputeOperatingPoint(BuildBench(MakeCa3080(+V_OS), I_ABC, 0.0, 0.0), options);
    const auto op_neg = Nodalys::ComputeOperatingPoint(BuildBench(MakeCa3080(-V_OS), I_ABC, 0.0, 0.0), options);
    const auto op_null = Nodalys::ComputeOperatingPoint(BuildBench(MakeCa3080(+V_OS), I_ABC, -V_OS, 0.0), options);
    REQUIRE(op_pos.has_value());
    REQUIRE(op_neg.has_value());
    REQUIRE(op_null.has_value());

    // Unloaded IN+ = IN- keeps zero pin current while shifting output with matching polarity.
    CHECK_THAT(FindOpCurrent(*op_pos, "U1.INP"), WithinAbs(0.0, 1.0e-12));
    CHECK_THAT(FindOpCurrent(*op_pos, "U1.INN"), WithinAbs(0.0, 1.0e-12));
    CHECK_THAT(op_pos->NodeVoltages[6], WithinRel(expected_i_out * LOAD_OHMS, 1.0e-4));
    CHECK_THAT(op_neg->NodeVoltages[6], WithinRel(-expected_i_out * LOAD_OHMS, 1.0e-4));
    CHECK_THAT(op_null->NodeVoltages[6], WithinAbs(0.0, 1.0e-9));
    CHECK_THAT(OpKclSum(*op_pos, "U1"), WithinAbs(0.0, 1.0e-12));
}

TEST_CASE("OTA input bias currents produce common-mode drop when matched and differential error when unbalanced",
          "[ota][offset][bias]") {
    const Nodalys::ConvergenceOptions options{.RelTol = 1.0e-8, .VoltageAbsTol = 1.0e-11};
    constexpr double I_ABC = 200.0e-6;
    constexpr double I_B = 2.0e-6;
    constexpr double RS_MATCH = 10.0e3;

    // Matched source resistances keep v_d = 0 and drop both inputs by I_B * R_s.
    const auto op_matched =
        Nodalys::ComputeOperatingPoint(BuildBench(MakeCa3080(0.0, I_B, 0.0), I_ABC, 0.0, 0.0, RS_MATCH, RS_MATCH),
                                       options);
    REQUIRE(op_matched.has_value());
    CHECK_THAT(op_matched->NodeVoltages[7], WithinAbs(-I_B * RS_MATCH, 1.0e-8));
    CHECK_THAT(op_matched->NodeVoltages[8], WithinAbs(-I_B * RS_MATCH, 1.0e-8));
    CHECK_THAT(op_matched->NodeVoltages[6], WithinAbs(0.0, 1.0e-8));
    CHECK_THAT(FindOpCurrent(*op_matched, "U1.INP"), WithinAbs(I_B, 1.0e-11));
    CHECK_THAT(FindOpCurrent(*op_matched, "U1.INN"), WithinAbs(I_B, 1.0e-11));
    CHECK_THAT(OpKclSum(*op_matched, "U1"), WithinAbs(0.0, 1.0e-12));

    // Unbalanced source resistances convert common-mode I_B into an exact differential voltage shift.
    constexpr double RS_POS = 10.0e3;
    constexpr double RS_NEG = 1.0e3;
    const double expected_vd =
        -I_B * (RS_POS - RS_NEG) * INPUT_RESISTANCE_OHMS / (INPUT_RESISTANCE_OHMS + RS_POS + RS_NEG);
    const auto op_unbal =
        Nodalys::ComputeOperatingPoint(BuildBench(MakeCa3080(0.0, I_B, 0.0), I_ABC, 0.0, 0.0, RS_POS, RS_NEG), options);
    REQUIRE(op_unbal.has_value());
    CHECK_THAT(op_unbal->NodeVoltages[7] - op_unbal->NodeVoltages[8], WithinRel(expected_vd, 1.0e-5));
    CHECK_THAT(op_unbal->NodeVoltages[6], WithinRel(I_ABC * std::tanh(GM_PER_AMP * expected_vd) * LOAD_OHMS, 1.0e-4));
    CHECK_THAT(OpKclSum(*op_unbal, "U1"), WithinAbs(0.0, 1.0e-12));
}

TEST_CASE("OTA input offset current splits per-pin bias currents across positive and negative values",
          "[ota][offset][bias]") {
    const Nodalys::ConvergenceOptions options{.RelTol = 1.0e-8, .VoltageAbsTol = 1.0e-11};
    const std::array<BiasSplitCase, 3> cases = {{
        {2.0e-6, 0.6e-6, 2.3e-6, 1.7e-6},
        {1.0e-6, 2.0e-6, 2.0e-6, 0.0},
        {-1.5e-6, -1.0e-6, -2.0e-6, -1.0e-6},
    }};

    for (const BiasSplitCase &c : cases) {
        const auto op =
            Nodalys::ComputeOperatingPoint(BuildBench(MakeCa3080(0.0, c.Ib, c.Ios), 200.0e-6, 0.0, 0.0), options);
        REQUIRE(op.has_value());
        CHECK_THAT(FindOpCurrent(*op, "U1.INP"), WithinAbs(c.ExpectedPos, 1.0e-11));
        CHECK_THAT(FindOpCurrent(*op, "U1.INN"), WithinAbs(c.ExpectedNeg, 1.0e-11));
        CHECK_THAT(OpKclSum(*op, "U1"), WithinAbs(0.0, 1.0e-12));
    }
}

TEST_CASE("OTA input offset and bias currents match finite-difference Jacobian and AC phasors at supply knee",
          "[ota][offset][bias]") {
    constexpr int NUM_NODES = 6;
    constexpr double EPS = 1.0e-6;
    // Evaluate inside the supply turn-on knee (v_sup = 0.6 V) so supply-gated bias derivatives are nonzero.
    const Nodalys::OtaParameters params = MakeCa3080(3.0e-3, 4.0e-6, 1.0e-6);
    Nodalys::OtaDevice ota(0, 1, 2, 3, 4, 5, params);
    const std::vector<double> x = {0.012, 0.008, 0.72, 0.60, 0.0, 0.30};

    double dc_sum = 0.0;
    for (int t = 0; t < NUM_NODES; ++t) {
        dc_sum += ota.TerminalCurrent(t, x);
    }
    CHECK_THAT(dc_sum, WithinAbs(0.0, 1.0e-12));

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
            const std::complex<double> ac_entry = ota.AcTerminalCurrent(row, x, unit_ac, 6283.185307);
            ac_sum += ac_entry;

            const double tol = 1.0e-7 + 1.0e-5 * std::abs(fd);
            CAPTURE(row, col, fd, stamped, ac_entry.real(), ac_entry.imag());
            CHECK_THAT(stamped, WithinAbs(fd, tol));
            CHECK_THAT(ac_entry.real(), WithinAbs(fd, tol));
            CHECK_THAT(ac_entry.imag(), WithinAbs(0.0, 1.0e-12));
        }
        CHECK_THAT(std::abs(ac_sum), WithinAbs(0.0, 1.0e-12));
    }
}

TEST_CASE("OTA compiler rejects non-finite input offset voltage and bias currents", "[ota][offset][bias]") {
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    const std::array<Nodalys::OtaParameters, 3> bad_cases = {{
        MakeCa3080(nan, 0.0, 0.0),
        MakeCa3080(0.0, inf, 0.0),
        MakeCa3080(0.0, 0.0, -inf),
    }};
    for (const Nodalys::OtaParameters &bad : bad_cases) {
        Nodalys::CircuitBuilder builder(6);
        builder.AddVdc("Vdd", 4, 0, SUPPLY_VOLTS * 0.5);
        builder.AddVdc("Vee", 5, 0, -SUPPLY_VOLTS * 0.5);
        builder.AddIdc("Iabc", 4, 3, 200.0e-6);
        builder.AddVdc("Vinp", 1, 0, 0.0);
        builder.AddVdc("Vinn", 2, 0, 0.0);
        builder.AddResistor("Rload", 6, 0, LOAD_OHMS);
        builder.AddOta("U1", 1, 2, 3, 4, 5, 6, bad);
        const auto circuit = builder.Build();
        REQUIRE_FALSE(circuit.has_value());
        CHECK_THAT(circuit.error(), ContainsSubstring("finite"));
    }
}
