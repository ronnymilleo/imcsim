/**
 * @file    comparator_tests.cpp
 * @brief   Tests for the smooth differentiable analog voltage comparator (LM311 / LM393 / TLV3501) device across
 *          validation, open-collector pull-up high/low, push-pull rails, sink current limiting, built-in hysteresis,
 *          LM311 relaxation oscillator transient oscillation, exact 5-terminal KCL, and central finite-difference
 *          DC/AC Jacobian verification.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "devices/analog/comparator_device.h"
#include "mna/mna_system.h"
#include <algorithm>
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

double FindCurrent(const Nodalys::OperatingPointResult &op, const std::string &name) {
    for (const Nodalys::ComponentCurrent &entry : op.Currents) {
        if (entry.Name == name) {
            return entry.Current;
        }
    }
    REQUIRE(false);
    return 0.0;
}

double CheckKclSum(const Nodalys::OperatingPointResult &op, const std::string &name) {
    return FindCurrent(op, name + ".INP") + FindCurrent(op, name + ".INN") + FindCurrent(op, name + ".VDD")
         + FindCurrent(op, name + ".VEE") + FindCurrent(op, name + ".OUT");
}

Nodalys::ComparatorParameters MakeLm311Parameters() {
    return {
        .OutputStage = Nodalys::ComparatorOutputStage::OPEN_COLLECTOR,
        .OpenLoopGain = 200.0e3,
        .InputResistance = 10.0e6,
        .SinkResistance = 10.0,
        .MaxSinkCurrent = 50.0e-3,
        .PullUpLeakageResistance = 100.0e6,
        .NegativeHeadroom = 0.2,
        .PositiveHeadroom = 0.2,
        .HysteresisVoltage = 0.0,
        .PropagationDelaySeconds = 165.0e-9,
        .SupplyCurrent = 5.1e-3,
    };
}

Nodalys::ComparatorParameters MakeLm393Parameters() {
    return {
        .OutputStage = Nodalys::ComparatorOutputStage::OPEN_COLLECTOR,
        .OpenLoopGain = 200.0e3,
        .InputResistance = 10.0e6,
        .SinkResistance = 15.0,
        .MaxSinkCurrent = 16.0e-3,
        .PullUpLeakageResistance = 100.0e6,
        .NegativeHeadroom = 0.25,
        .PositiveHeadroom = 0.2,
        .HysteresisVoltage = 0.0,
        .PropagationDelaySeconds = 300.0e-9,
        .SupplyCurrent = 0.4e-3,
    };
}

Nodalys::ComparatorParameters MakeTlv3501Parameters() {
    return {
        .OutputStage = Nodalys::ComparatorOutputStage::PUSH_PULL,
        .OpenLoopGain = 100.0e3,
        .InputResistance = 100.0e6,
        .SinkResistance = 15.0,
        .MaxSinkCurrent = 40.0e-3,
        .PullUpLeakageResistance = 100.0e6,
        .NegativeHeadroom = 0.05,
        .PositiveHeadroom = 0.05,
        .HysteresisVoltage = 6.0e-3,
        .PropagationDelaySeconds = 4.5e-9,
        .SupplyCurrent = 3.2e-3,
    };
}

void VerifyJacobianAtState(const Nodalys::ComparatorParameters &params,
                           const std::vector<double> &x,
                           const bool has_state_node) {
    const int num_nodes = has_state_node ? 6 : 5;
    const int state_node = has_state_node ? 5 : -1;
    constexpr double EPS = 1.0e-6;
    Nodalys::ComparatorDevice comparator(0, 1, 2, 3, 4, state_node, params);

    Nodalys::MnaSystem sys(num_nodes, 0);
    Nodalys::TimeContext dc_time{};
    comparator.Stamp(sys, x, dc_time);

    // Check DC Jacobian columns via central finite differences of TerminalCurrent
    for (int col = 0; col < num_nodes; ++col) {
        std::vector<double> x_plus = x;
        std::vector<double> x_minus = x;
        x_plus[static_cast<std::size_t>(col)] += EPS;
        x_minus[static_cast<std::size_t>(col)] -= EPS;

        std::vector<std::complex<double>> unit_ac(static_cast<std::size_t>(num_nodes), {0.0, 0.0});
        unit_ac[static_cast<std::size_t>(col)] = {1.0, 0.0};

        std::complex<double> ac_sum{0.0, 0.0};
        for (int row = 0; row < 5; ++row) {
            const double i_plus = comparator.TerminalCurrent(row, x_plus);
            const double i_minus = comparator.TerminalCurrent(row, x_minus);
            const double fd = (i_plus - i_minus) / (2.0 * EPS);
            const double stamped = sys.Entry(row, col);
            const std::complex<double> ac_entry =
                comparator.AcTerminalCurrent(row, x, unit_ac, 2.0 * std::numbers::pi * 1e3);
            ac_sum += ac_entry;

            const double tol = 1.0e-7 + 1.0e-4 * std::max(std::abs(fd), std::abs(stamped));
            INFO("col=" << col << " row=" << row << " fd=" << fd << " stamped=" << stamped);
            CHECK_THAT(stamped, WithinAbs(fd, tol));
            CHECK_THAT(ac_entry.real(), WithinAbs(stamped, 1.0e-12 + 1.0e-10 * std::abs(stamped)));
            CHECK_THAT(ac_entry.imag(), WithinAbs(0.0, 1.0e-15));
        }
        CHECK_THAT(std::abs(ac_sum), WithinAbs(0.0, 1.0e-12));
    }

    // Check internal state row derivative wrt IN+ / IN- / state via finite differences
    if (has_state_node) {
        for (const int col : {0, 1, 5}) {
            std::vector<double> x_plus = x;
            std::vector<double> x_minus = x;
            x_plus[static_cast<std::size_t>(col)] += EPS;
            x_minus[static_cast<std::size_t>(col)] -= EPS;
            Nodalys::MnaSystem sys_p(num_nodes, 0);
            Nodalys::MnaSystem sys_m(num_nodes, 0);
            comparator.Stamp(sys_p, x_plus, dc_time);
            comparator.Stamp(sys_m, x_minus, dc_time);
            auto eval_residual = [&](const Nodalys::MnaSystem &s, const std::vector<double> &vec) {
                double sum = -s.Rhs()[static_cast<std::size_t>(state_node)];
                for (int c = 0; c < num_nodes; ++c) {
                    sum += s.Entry(state_node, c) * vec[static_cast<std::size_t>(c)];
                }
                return sum;
            };
            const double fd = (eval_residual(sys_p, x_plus) - eval_residual(sys_m, x_minus)) / (2.0 * EPS);
            const double stamped = sys.Entry(state_node, col);
            const double tol = 1.0e-6 + 1.0e-4 * std::max(std::abs(fd), std::abs(stamped));
            CHECK_THAT(stamped, WithinAbs(fd, tol));
        }
    }

    // Check exact 5-terminal DC KCL
    double dc_sum = 0.0;
    for (int row = 0; row < 5; ++row) {
        dc_sum += comparator.TerminalCurrent(row, x);
    }
    CHECK_THAT(dc_sum, WithinAbs(0.0, 1.0e-12));
}

int CountRisingCrossings(const std::vector<double> &samples, const double threshold) {
    int crossings = 0;
    for (std::size_t i = 1; i < samples.size(); ++i) {
        if (samples[i - 1] < threshold && samples[i] >= threshold) {
            ++crossings;
        }
    }
    return crossings;
}

} // namespace

TEST_CASE("Comparator compiler rejects invalid parameters", "[comparator]") {
    auto expect_error = [](const Nodalys::ComparatorParameters &params, const std::string &expected) {
        Nodalys::CircuitBuilder builder(3);
        builder.AddVdc("VDD", 1, 0, 5.0)
            .AddVdc("VIN", 2, 0, 2.5)
            .AddComparator("U1", 2, 1, 1, 0, 3, params)
            .AddResistor("RP", 1, 3, 10.0e3);
        const auto compiled = builder.Build();
        REQUIRE_FALSE(compiled.has_value());
        CHECK_THAT(compiled.error(), ContainsSubstring(expected));
    };

    Nodalys::ComparatorParameters bad_gain = MakeLm311Parameters();
    bad_gain.OpenLoopGain = 0.0;
    expect_error(bad_gain, "gain");

    Nodalys::ComparatorParameters bad_rin = MakeLm311Parameters();
    bad_rin.InputResistance = -1.0;
    expect_error(bad_rin, "resistances");

    Nodalys::ComparatorParameters bad_sink = MakeLm311Parameters();
    bad_sink.MaxSinkCurrent = 0.0;
    expect_error(bad_sink, "sink current");

    Nodalys::ComparatorParameters bad_hyst = MakeLm311Parameters();
    bad_hyst.HysteresisVoltage = -1.0e-3;
    expect_error(bad_hyst, "hysteresis");

    Nodalys::ComparatorParameters bad_delay = MakeLm311Parameters();
    bad_delay.PropagationDelaySeconds = -1.0e-9;
    expect_error(bad_delay, "propagation delay");

    Nodalys::ComparatorParameters bad_iq = MakeLm311Parameters();
    bad_iq.SupplyCurrent = std::numeric_limits<double>::quiet_NaN();
    expect_error(bad_iq, "supply current");
}

TEST_CASE("LM311 and LM393 open-collector stages switch cleanly between pull-up high and saturation low",
          "[comparator]") {
    for (const auto &params : {MakeLm311Parameters(), MakeLm393Parameters()}) {
        // High state: IN+ > IN-, open collector releases OUT to pull-up rail
        {
            Nodalys::CircuitBuilder builder(4);
            builder.AddVdc("VDD", 1, 0, 5.0)
                .AddVdc("VP", 2, 0, 3.0)
                .AddVdc("VN", 3, 0, 2.0)
                .AddResistor("RP", 1, 4, 10.0e3)
                .AddComparator("U1", 2, 3, 1, 0, 4, params);
            const auto circuit = builder.Build();
            REQUIRE(circuit.has_value());
            const auto op = Nodalys::ComputeOperatingPoint(*circuit);
            REQUIRE(op.has_value());
            CHECK_THAT(op->NodeVoltages.at(4), WithinAbs(5.0, 2.0e-3));
            CHECK_THAT(FindCurrent(*op, "U1.VDD"), WithinRel(params.SupplyCurrent, 1.0e-4));
            CHECK_THAT(CheckKclSum(*op, "U1"), WithinAbs(0.0, 1.0e-12));
        }

        // Low state: IN+ < IN-, open collector sinks OUT near VEE + NegativeHeadroom
        {
            Nodalys::CircuitBuilder builder(4);
            builder.AddVdc("VDD", 1, 0, 5.0)
                .AddVdc("VP", 2, 0, 1.0)
                .AddVdc("VN", 3, 0, 2.0)
                .AddResistor("RP", 1, 4, 1.0e3)
                .AddComparator("U1", 2, 3, 1, 0, 4, params);
            const auto circuit = builder.Build();
            REQUIRE(circuit.has_value());
            const auto op = Nodalys::ComputeOperatingPoint(*circuit);
            REQUIRE(op.has_value());
            const double expected_sink_i = (5.0 - params.NegativeHeadroom) / (1.0e3 + params.SinkResistance);
            const double expected_out = params.NegativeHeadroom + expected_sink_i * params.SinkResistance;
            CHECK_THAT(op->NodeVoltages.at(4), WithinAbs(expected_out, 5.0e-3));
            CHECK_THAT(FindCurrent(*op, "U1.OUT"), WithinRel(expected_sink_i, 1.0e-2));
            CHECK_THAT(CheckKclSum(*op, "U1"), WithinAbs(0.0, 1.0e-12));
        }
    }
}

TEST_CASE("TLV3501 push-pull comparator drives actively to both rails without a pull-up", "[comparator]") {
    const Nodalys::ComparatorParameters params = MakeTlv3501Parameters();

    auto solve = [&](const double vp, const double vn, const Nodalys::NodeId load_ref) {
        Nodalys::CircuitBuilder builder(4);
        builder.AddVdc("VDD", 1, 0, 5.0)
            .AddVdc("VP", 2, 0, vp)
            .AddVdc("VN", 3, 0, vn)
            .AddResistor("RL", 4, load_ref, 10.0e3)
            .AddComparator("U1", 2, 3, 1, 0, 4, params);
        const auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        return Nodalys::ComputeOperatingPoint(*circuit);
    };

    // High state drives against a load to GND
    const auto high = solve(2.6, 2.5, 0);
    REQUIRE(high.has_value());
    const double i_high = (5.0 - params.PositiveHeadroom) / (10.0e3 + params.SinkResistance);
    CHECK_THAT(high->NodeVoltages.at(4),
               WithinAbs(5.0 - params.PositiveHeadroom - i_high * params.SinkResistance, 5e-3));
    CHECK_THAT(CheckKclSum(*high, "U1"), WithinAbs(0.0, 1.0e-12));

    // Low state sinks against a load to VDD
    const auto low = solve(2.4, 2.5, 1);
    REQUIRE(low.has_value());
    const double i_low = (5.0 - params.NegativeHeadroom) / (10.0e3 + params.SinkResistance);
    CHECK_THAT(low->NodeVoltages.at(4), WithinAbs(params.NegativeHeadroom + i_low * params.SinkResistance, 5.0e-3));
    CHECK_THAT(CheckKclSum(*low, "U1"), WithinAbs(0.0, 1.0e-12));
}

TEST_CASE("Comparator sink stage limits current smoothly to MaxSinkCurrent", "[comparator]") {
    const Nodalys::ComparatorParameters lm393 = MakeLm393Parameters();
    Nodalys::CircuitBuilder builder(4);
    builder.AddVdc("VDD", 1, 0, 12.0)
        .AddVdc("VP", 2, 0, 0.0)
        .AddVdc("VN", 3, 0, 2.0)
        .AddResistor("RP", 1, 4, 10.0)
        .AddComparator("U1", 2, 3, 1, 0, 4, lm393);
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    const auto op = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(op.has_value());
    const double i_sink = FindCurrent(*op, "U1.OUT");
    CHECK(i_sink > 0.9 * lm393.MaxSinkCurrent);
    CHECK(i_sink <= lm393.MaxSinkCurrent * 1.01);
    CHECK_THAT(CheckKclSum(*op, "U1"), WithinAbs(0.0, 1.0e-12));
}

TEST_CASE("TLV3501 built-in hysteresis shifts rising and falling thresholds around +/-3 mV", "[comparator]") {
    const Nodalys::ComparatorParameters tlv = MakeTlv3501Parameters();
    const Nodalys::PwlParameters ramp{
        .Points =
            {
                {.Time = 0.0, .Value = -0.015},
                {.Time = 500.0e-9, .Value = 0.015},
                {.Time = 1000.0e-9, .Value = -0.015},
            },
    };
    Nodalys::CircuitBuilder builder(3);
    builder.AddVdc("VDD", 1, 0, 5.0)
        .AddVpwl("VIN", 2, 0, ramp)
        .AddResistor("RL", 3, 0, 10.0e3)
        .AddComparator("U1", 2, 0, 1, 0, 3, tlv);
    const auto compiled = builder.Build();
    REQUIRE(compiled.has_value());
    const auto tran =
        Nodalys::ComputeTransient(*compiled, {.StopTime = 1000.0e-9, .TimeStep = 1.0e-9, .MaxStep = 1.0e-9});
    REQUIRE(tran.has_value());

    const auto &vin = tran->NodeVoltages.at(2);
    const auto &vout = tran->NodeVoltages.at(3);
    double v_rise = 0.0;
    double v_fall = 0.0;
    bool found_rise = false;
    bool found_fall = false;
    for (std::size_t i = 1; i < tran->Times.size(); ++i) {
        if (!found_rise && vout[i - 1] < 2.5 && vout[i] >= 2.5) {
            v_rise = 0.5 * (vin[i - 1] + vin[i]);
            found_rise = true;
        }
        if (found_rise && !found_fall && vout[i - 1] > 2.5 && vout[i] <= 2.5) {
            v_fall = 0.5 * (vin[i - 1] + vin[i]);
            found_fall = true;
        }
    }
    REQUIRE(found_rise);
    REQUIRE(found_fall);
    CHECK(v_rise > 0.002);
    CHECK(v_fall < -0.002);
    CHECK_THAT(v_rise - v_fall, WithinAbs(tlv.HysteresisVoltage, 0.002));
}

TEST_CASE("LM311 relaxation oscillator oscillates smoothly in transient without algebraic loops", "[comparator]") {
    const Nodalys::ComparatorParameters lm311 = MakeLm311Parameters();
    // Classic single-supply inverting Schmitt relaxation oscillator:
    // Divider R1/R2 sets mid-rail reference, Rf gives positive feedback onto IN+, Rt/Ct charges IN-.
    Nodalys::CircuitBuilder builder(4);
    builder.AddVdc("VDD", 1, 0, 5.0)
        .AddResistor("R1", 1, 2, 100.0e3)
        .AddResistor("R2", 2, 0, 100.0e3)
        .AddResistor("RF", 4, 2, 100.0e3)
        .AddResistor("RP", 1, 4, 2.2e3)
        .AddResistor("RT", 4, 3, 10.0e3)
        .AddCapacitor("CT", 3, 0, 1.0e-9, 0.5)
        .AddComparator("U1", 2, 3, 1, 0, 4, lm311);
    const auto compiled = builder.Build();
    REQUIRE(compiled.has_value());
    const auto tran = Nodalys::ComputeTransient(
        *compiled,
        {.StopTime = 120.0e-6, .TimeStep = 0.5e-6, .MaxStep = 0.5e-6, .UseInitialConditions = true});
    REQUIRE(tran.has_value());

    const auto &vout = tran->NodeVoltages.at(4);
    const double v_min = *std::ranges::min_element(vout);
    const double v_max = *std::ranges::max_element(vout);
    CHECK(v_min < 0.6);
    CHECK(v_max > 4.2);
    CHECK(CountRisingCrossings(vout, 2.5) >= 3);
}

TEST_CASE("Comparator Jacobian and AC currents match central finite differences and preserve KCL", "[comparator]") {
    const Nodalys::ComparatorParameters oc_alg{
        .OutputStage = Nodalys::ComparatorOutputStage::OPEN_COLLECTOR,
        .OpenLoopGain = 1000.0,
        .InputResistance = 10.0e6,
        .SinkResistance = 10.0,
        .MaxSinkCurrent = 50.0e-3,
        .PullUpLeakageResistance = 100.0e6,
        .NegativeHeadroom = 0.2,
        .PositiveHeadroom = 0.2,
        .HysteresisVoltage = 0.0,
        .PropagationDelaySeconds = 0.0,
        .SupplyCurrent = 5.1e-3,
    };
    const Nodalys::ComparatorParameters pp_hyst = MakeTlv3501Parameters();

    // Active transition, high rail, low rail, and current-limited states
    VerifyJacobianAtState(oc_alg, {2.5005, 2.5000, 5.0, 0.0, 2.5}, false);
    VerifyJacobianAtState(oc_alg, {2.4990, 2.5000, 5.0, 0.0, 1.5}, false);
    VerifyJacobianAtState(oc_alg, {2.5, 2.5, 5.0, 0.0, 4.9}, false);

    VerifyJacobianAtState(pp_hyst, {2.501, 2.500, 5.0, 0.0, 2.5, 0.02}, true);
    VerifyJacobianAtState(pp_hyst, {2.510, 2.500, 5.0, 0.0, 4.9, 0.99}, true);
    VerifyJacobianAtState(pp_hyst, {2.490, 2.500, 5.0, 0.0, 0.1, -0.99}, true);
}
