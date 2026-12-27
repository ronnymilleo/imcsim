/**
 * @file    bbd_clock_driver_tests.cpp
 * @brief   Tests for two-phase BBD clock driver (MN3101 / MN3102) devices across validation, VGG bias, FAST_CV
 *          mapping and BBD chaining, TWO_PHASE_CLOCK RC oscillation (including SW_Lag parallel capacitor doubling),
 *          MOD frequency modulation, LTE rollback safety, and PZ/HB refusals.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <nodalys/nodalys.h>

#include "devices/bbd/bbd_clock_driver_device.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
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

std::vector<double> FindRisingEdgeTimes(const Nodalys::TransientResult &result,
                                        const int node,
                                        const double threshold,
                                        const double t_min = 0.0) {
    std::vector<double> edges;
    const auto &times = result.Times;
    const auto &values = result.NodeVoltages[static_cast<std::size_t>(node)];
    for (std::size_t i = 1; i < times.size(); ++i) {
        if (times[i] < t_min) {
            continue;
        }
        if (values[i - 1] < threshold && values[i] >= threshold) {
            const double alpha = (threshold - values[i - 1]) / (values[i] - values[i - 1]);
            edges.push_back(times[i - 1] + alpha * (times[i] - times[i - 1]));
        }
    }
    return edges;
}

double MeasureFrequencyHz(const std::vector<double> &edges) {
    REQUIRE(edges.size() >= 3);
    // Skip first partial cycle so initial DC discharge condition does not skew the steady period
    const double total_time = edges.back() - edges[1];
    const auto cycles = static_cast<double>(edges.size() - 2);
    return cycles / total_time;
}

double FindCrossingTime(const Nodalys::TransientResult &result,
                        const int node,
                        const double threshold,
                        const double t_min,
                        const double t_max) {
    const auto &times = result.Times;
    const auto &values = result.NodeVoltages[static_cast<std::size_t>(node)];
    for (std::size_t i = 1; i < times.size(); ++i) {
        if (times[i] < t_min || times[i - 1] > t_max) {
            continue;
        }
        if (values[i - 1] < threshold && values[i] >= threshold) {
            const double alpha = (threshold - values[i - 1]) / (values[i] - values[i - 1]);
            return times[i - 1] + alpha * (times[i] - times[i - 1]);
        }
    }
    return std::numeric_limits<double>::quiet_NaN();
}

Nodalys::TransientResult RunOscillatorTest(const double capacitance_f,
                                           const double mod_volts,
                                           const double stop_time,
                                           const double time_step,
                                           const int cp1_node = 3,
                                           const int cp2_node = 4) {
    Nodalys::BbdClockDriverParameters params;
    params.OutputMode = Nodalys::BbdClockOutputMode::TWO_PHASE_CLOCK;
    params.OscDriveResistance = 200e3;
    params.OscLowThresholdRatio = 0.30;
    params.OscHighThresholdRatio = 0.70;
    params.OutputResistance = 200.0;

    constexpr int OSC = 1;
    constexpr int MOD = 2;
    constexpr int VDD = 5;
    constexpr int VGG = 6;

    Nodalys::CircuitBuilder builder(6);
    builder.AddVdc("Vdd", VDD, 0, 15.0);
    builder.AddVdc("Vmod", MOD, 0, mod_volts);
    builder.AddCapacitor("C22", OSC, 0, capacitance_f);
    builder.AddBbdClockDriver("Uclk", OSC, MOD, VDD, 0, cp1_node, cp2_node, VGG, params);
    builder.AddResistor("Rcp1", cp1_node, 0, 100e3);
    builder.AddResistor("Rcp2", cp2_node, 0, 100e3);
    builder.AddResistor("Rvgg", VGG, 0, 100e3);

    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    auto tr = Nodalys::ComputeTransient(*circuit, {.StopTime = stop_time, .TimeStep = time_step, .MaxStep = time_step});
    REQUIRE(tr.has_value());
    return *tr;
}

} // namespace

TEST_CASE("CircuitBuilder validates BBD clock driver parameters at Build time", "[nodalys][bbd_clock][validation]") {
    auto build_with = [](const Nodalys::BbdClockDriverParameters &params) {
        Nodalys::CircuitBuilder builder(6);
        builder.AddVdc("Vdd", 3, 0, 15.0);
        builder.AddVdc("Vmod", 2, 0, 2.5);
        builder.AddBbdClockDriver("Uclk", 1, 2, 3, 0, 4, 5, 6, params);
        return builder.Build();
    };

    SECTION("accepts default parameters") {
        CHECK(build_with({}).has_value());
    }
    SECTION("rejects invalid clock range") {
        Nodalys::BbdClockDriverParameters p;
        p.MinClockHz = 50e3;
        p.MaxClockHz = 10e3;
        CHECK(!build_with(p).has_value());
    }
    SECTION("rejects invalid mod voltage span") {
        Nodalys::BbdClockDriverParameters p;
        p.ModMinVoltage = 5.0;
        p.ModMaxVoltage = 5.0;
        CHECK(!build_with(p).has_value());
    }
    SECTION("rejects invalid CV output range") {
        Nodalys::BbdClockDriverParameters p;
        p.CvOutMinVoltage = 6.0;
        p.CvOutMaxVoltage = 2.0;
        CHECK(!build_with(p).has_value());
    }
    SECTION("rejects out-of-range VGG ratio") {
        Nodalys::BbdClockDriverParameters p;
        p.VggRatio = 0.0;
        CHECK(!build_with(p).has_value());
        p.VggRatio = 1.2;
        CHECK(!build_with(p).has_value());
    }
    SECTION("rejects invalid Schmitt thresholds") {
        Nodalys::BbdClockDriverParameters p;
        p.OscLowThresholdRatio = 0.7;
        p.OscHighThresholdRatio = 0.3;
        CHECK(!build_with(p).has_value());
    }
    SECTION("rejects non-positive resistances and negative supply current") {
        Nodalys::BbdClockDriverParameters p;
        p.OscDriveResistance = 0.0;
        CHECK(!build_with(p).has_value());
        p = {};
        p.OutputResistance = -10.0;
        CHECK(!build_with(p).has_value());
        p = {};
        p.SupplyCurrent = -1e-3;
        CHECK(!build_with(p).has_value());
    }
}

TEST_CASE("BBD clock driver biases VGG to 14/15 VDD and draws quiescent supply current", "[nodalys][bbd_clock]") {
    Nodalys::BbdClockDriverParameters params;
    params.OutputResistance = 200.0;
    params.SupplyCurrent = 2.0e-3;
    params.VggRatio = 14.0 / 15.0;

    Nodalys::CircuitBuilder builder(6);
    builder.AddVdc("Vdd", 3, 0, 15.0);
    builder.AddVdc("Vmod", 2, 0, 2.5);
    builder.AddResistor("Rosc", 1, 0, 100e3);
    builder.AddBbdClockDriver("Uclk", 1, 2, 3, 0, 4, 5, 6, params);

    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    auto op = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(op.has_value());

    CHECK_THAT(op->NodeVoltages[6], WithinAbs(14.0, 1e-6));
    CHECK_THAT(op->NodeVoltages[1], WithinAbs(0.0, 1e-9));
    CHECK_THAT(FindCurrent(*op, "Uclk.VDD"), WithinRel(2.0e-3, 1e-4));
    CHECK_THAT(FindCurrent(*op, "Uclk.OSC"), WithinAbs(0.0, 1e-9));
    CHECK_THAT(FindCurrent(*op, "Uclk.MOD"), WithinAbs(0.0, 1e-9));

    SECTION("guards VGG and outputs to zero when VDD <= 0") {
        Nodalys::CircuitBuilder off_builder(6);
        off_builder.AddVdc("Vdd", 3, 0, -2.0);
        off_builder.AddVdc("Vmod", 2, 0, 2.5);
        off_builder.AddResistor("Rosc", 1, 0, 100e3);
        off_builder.AddBbdClockDriver("Uclk", 1, 2, 3, 0, 4, 5, 6, params);
        auto off_circuit = off_builder.Build();
        REQUIRE(off_circuit.has_value());
        auto off_op = Nodalys::ComputeOperatingPoint(*off_circuit);
        REQUIRE(off_op.has_value());
        CHECK_THAT(off_op->NodeVoltages[6], WithinAbs(0.0, 1e-9));
        CHECK_THAT(off_op->NodeVoltages[4], WithinAbs(0.0, 1e-9));
        CHECK_THAT(off_op->NodeVoltages[5], WithinAbs(0.0, 1e-9));
        CHECK_THAT(FindCurrent(*off_op, "Uclk.VDD"), WithinAbs(0.0, 1e-9));
    }
}

TEST_CASE("BBD clock driver FAST_CV maps MOD to complementary CP1/CP2 and drives BBD INTERNAL_VCO",
          "[nodalys][bbd_clock][bbd]") {
    Nodalys::BbdClockDriverParameters clk_params;
    clk_params.OutputMode = Nodalys::BbdClockOutputMode::FAST_CV;

    auto eval_op = [&](const double mod_v) {
        Nodalys::CircuitBuilder builder(6);
        builder.AddVdc("Vdd", 3, 0, 15.0);
        builder.AddVdc("Vmod", 2, 0, mod_v);
        builder.AddResistor("Rosc", 1, 0, 100e3);
        builder.AddBbdClockDriver("Uclk", 1, 2, 3, 0, 4, 5, 6, clk_params);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());
        auto op = Nodalys::ComputeOperatingPoint(*circuit);
        REQUIRE(op.has_value());
        return *op;
    };

    const auto op_low = eval_op(-1.0);
    CHECK_THAT(op_low.NodeVoltages[4], WithinAbs(0.0, 1e-6));
    CHECK_THAT(op_low.NodeVoltages[5], WithinAbs(5.0, 1e-6));

    const auto op_mid = eval_op(2.5);
    CHECK_THAT(op_mid.NodeVoltages[4], WithinAbs(2.5, 1e-6));
    CHECK_THAT(op_mid.NodeVoltages[5], WithinAbs(2.5, 1e-6));

    const auto op_high = eval_op(8.0);
    CHECK_THAT(op_high.NodeVoltages[4], WithinAbs(5.0, 1e-6));
    CHECK_THAT(op_high.NodeVoltages[5], WithinAbs(0.0, 1e-6));

    // Chain directly into a 16-stage BBD in INTERNAL_VCO mode at mid MOD (f_clk = 55 kHz, Td = 16/(2*55k) = 145.5 us)
    Nodalys::BbdParameters bbd_params;
    bbd_params.StageCount = 16;
    bbd_params.ClockMode = Nodalys::BbdClockMode::INTERNAL_VCO;
    bbd_params.MinClockHz = 10e3;
    bbd_params.MaxClockHz = 100e3;
    bbd_params.ControlMinVoltage = 0.0;
    bbd_params.ControlMaxVoltage = 5.0;
    bbd_params.ClockFeedthroughVolts = 0.0;
    bbd_params.NoiseDensityVPerSqrtHz = 0.0;

    constexpr int OSC = 1;
    constexpr int MOD = 2;
    constexpr int VDD = 3;
    constexpr int CP1 = 4;
    constexpr int CP2 = 5;
    constexpr int VGG = 6;
    constexpr int IN = 7;
    constexpr int OUT1 = 8;
    constexpr int OUT2 = 9;

    Nodalys::CircuitBuilder builder(9);
    builder.AddVdc("Vdd", VDD, 0, 10.0);
    builder.AddVdc("Vmod", MOD, 0, 2.5);
    builder.AddResistor("Rosc", OSC, 0, 100e3);
    builder.AddBbdClockDriver("Uclk", OSC, MOD, VDD, 0, CP1, CP2, VGG, clk_params);
    builder.AddVpulse("Vin", IN, 0, {4.5, 5.5, 10e-6, 1e-6, 1e-6, 500e-6, 1e-3});
    builder.AddBbd("Ubbd", IN, CP1, VDD, 0, OUT1, OUT2, bbd_params);

    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    auto tr = Nodalys::ComputeTransient(*circuit, {.StopTime = 400e-6, .TimeStep = 2e-6, .MaxStep = 2e-6});
    REQUIRE(tr.has_value());

    const double t_in = FindCrossingTime(*tr, IN, 5.0, 0.0, 50e-6);
    const double t_out1 = FindCrossingTime(*tr, OUT1, 4.95, 50e-6, 350e-6);
    REQUIRE(std::isfinite(t_in));
    REQUIRE(std::isfinite(t_out1));
    const double expected_delay = 16.0 / (2.0 * 55e3);
    CHECK_THAT(t_out1 - t_in, WithinAbs(expected_delay, 25e-6));
}

TEST_CASE("BBD clock driver TWO_PHASE_CLOCK oscillates with RC network and halves frequency when C22 doubles",
          "[nodalys][bbd_clock]") {
    constexpr double C22_BASE = 47e-12;
    constexpr double C22_LAG = 94e-12;
    // Theoretical frequency with R = 200k, C = 47pF, thresholds 0.30/0.70: 1 / (2*R*C*ln(0.7/0.3)) = 62.78 kHz
    const double expected_base_hz = 1.0 / (2.0 * 200e3 * C22_BASE * std::log(0.70 / 0.30));

    const Nodalys::TransientResult tr_base = RunOscillatorTest(C22_BASE, 0.0, 160e-6, 0.4e-6);
    const Nodalys::TransientResult tr_lag = RunOscillatorTest(C22_LAG, 0.0, 320e-6, 0.8e-6);
    const Nodalys::TransientResult tr_mod = RunOscillatorTest(C22_BASE, 5.0, 100e-6, 0.25e-6);

    const std::vector<double> edges_base = FindRisingEdgeTimes(tr_base, 3, 7.5);
    const std::vector<double> edges_lag = FindRisingEdgeTimes(tr_lag, 3, 7.5);
    const std::vector<double> edges_mod = FindRisingEdgeTimes(tr_mod, 3, 7.5);

    const double freq_base = MeasureFrequencyHz(edges_base);
    const double freq_lag = MeasureFrequencyHz(edges_lag);
    const double freq_mod = MeasureFrequencyHz(edges_mod);

    CHECK_THAT(freq_base, WithinRel(expected_base_hz, 0.08));
    CHECK_THAT(freq_lag / freq_base, WithinRel(0.5, 0.08));
    CHECK(freq_mod > freq_base * 1.5);

    // Check complementary 0 to VDD swing on CP1 (node 3) and CP2 (node 4)
    double min_cp1 = 1e9;
    double max_cp1 = -1e9;
    double max_sum_err = 0.0;
    std::size_t worst_idx = 0;
    for (std::size_t i = 0; i < tr_base.Times.size(); ++i) {
        const double v1 = tr_base.NodeVoltages[3][i];
        const double v2 = tr_base.NodeVoltages[4][i];
        min_cp1 = std::min(min_cp1, v1);
        max_cp1 = std::max(max_cp1, v1);
        const double err = std::fabs((v1 + v2) - 15.0 * (100e3 / 100.2e3));
        if (err > max_sum_err) {
            max_sum_err = err;
            worst_idx = i;
        }
    }
    INFO("worst t=" << tr_base.Times[worst_idx] << " cp1=" << tr_base.NodeVoltages[3][worst_idx]
                    << " cp2=" << tr_base.NodeVoltages[4][worst_idx]);
    CHECK(min_cp1 < 0.2);
    CHECK(max_cp1 > 14.7);
    CHECK(max_sum_err < 0.25);
}

TEST_CASE("BBD clock driver TWO_PHASE_CLOCK chains into BbdDevice EXTERNAL_CLOCK", "[nodalys][bbd_clock][bbd]") {
    Nodalys::BbdClockDriverParameters clk_params;
    clk_params.OutputMode = Nodalys::BbdClockOutputMode::TWO_PHASE_CLOCK;
    clk_params.OscDriveResistance = 200e3;

    Nodalys::BbdParameters bbd_params;
    bbd_params.StageCount = 8;
    bbd_params.ClockMode = Nodalys::BbdClockMode::EXTERNAL_CLOCK;
    bbd_params.ClockThresholdVoltage = 5.0;
    bbd_params.ClockHysteresisVoltage = 1.0;
    bbd_params.ClockFeedthroughVolts = 0.0;
    bbd_params.NoiseDensityVPerSqrtHz = 0.0;

    constexpr int OSC = 1;
    constexpr int MOD = 2;
    constexpr int VDD = 3;
    constexpr int CP1 = 4;
    constexpr int CP2 = 5;
    constexpr int VGG = 6;
    constexpr int IN = 7;
    constexpr int OUT1 = 8;
    constexpr int OUT2 = 9;

    Nodalys::CircuitBuilder builder(9);
    builder.AddVdc("Vdd", VDD, 0, 10.0);
    builder.AddVdc("Vmod", MOD, 0, 0.0);
    builder.AddCapacitor("C22", OSC, 0, 47e-12);
    builder.AddBbdClockDriver("Uclk", OSC, MOD, VDD, 0, CP1, CP2, VGG, clk_params);
    builder.AddVpulse("Vin", IN, 0, {4.5, 5.5, 10e-6, 1e-6, 1e-6, 200e-6, 500e-6});
    builder.AddBbd("Ubbd", IN, CP1, VDD, 0, OUT1, OUT2, bbd_params);

    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    auto tr = Nodalys::ComputeTransient(*circuit, {.StopTime = 200e-6, .TimeStep = 0.5e-6, .MaxStep = 0.5e-6});
    REQUIRE(tr.has_value());

    const double t_in = FindCrossingTime(*tr, IN, 5.0, 0.0, 40e-6);
    const double t_out1 = FindCrossingTime(*tr, OUT1, 4.9, 30e-6, 180e-6);
    REQUIRE(std::isfinite(t_in));
    REQUIRE(std::isfinite(t_out1));
    CHECK(t_out1 > t_in + 20e-6);
}

TEST_CASE("BBD clock driver RejectStep restores tentative Schmitt oscillator state", "[nodalys][bbd_clock]") {
    Nodalys::BbdClockDriverParameters params;
    params.OutputMode = Nodalys::BbdClockOutputMode::TWO_PHASE_CLOCK;
    params.OscDriveResistance = 100e3;

    // Nodes: osc=0, mod=1, vdd=2, gnd=-1, cp1=3, cp2=4, vgg=5
    Nodalys::BbdClockDriverDevice device(0, 1, 2, -1, 3, 4, 5, params);
    std::vector<double> x{0.0, 0.0, 10.0, 0.0, 10.0, 9.333};
    std::vector<bool> is_node{true, true, true, true, true, true};
    Nodalys::MnaSystem sys(is_node);

    device.Stamp(sys, x, {.IsTransient = true, .IsTransientStart = true, .Time = 0.0});
    device.AcceptStep(x);
    CHECK_FALSE(device.HasSwitched());

    // Push OSC above high threshold (7.0 V), check HasSwitched, then reject
    x[0] = 8.0;
    sys.Clear();
    device.Stamp(sys, x, {.IsTransient = true, .Time = 1e-6, .TimeStep = 1e-6});
    CHECK(device.HasSwitched());
    device.RejectStep();
    CHECK_FALSE(device.HasSwitched());
    CHECK(device.EvaluateEvent(0, {1.0, 0.0, 10.0, 0.0, 10.0, 9.333}) < 0.0);
}

TEST_CASE("BBD clock driver refuses Pole-Zero and Harmonic Balance cleanly", "[nodalys][bbd_clock]") {
    Nodalys::CircuitBuilder builder(6);
    builder.AddVdc("Vdd", 3, 0, 15.0);
    builder.AddVsine("Vmod", 2, 0, {.Amplitude = 0.5, .Frequency = 1e3, .Offset = 2.5});
    builder.AddResistor("Rosc", 1, 0, 100e3);
    builder.AddBbdClockDriver("Uclk", 1, 2, 3, 0, 4, 5, 6, {});

    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    auto pz = Nodalys::ComputePoleZero(*circuit, {.OutputNode = 4, .InputSource = "Vmod"});
    REQUIRE(!pz.has_value());
    CHECK_THAT(pz.error(), ContainsSubstring("BBD clock drivers"));

    auto hb = Nodalys::ComputeHarmonicBalance(*circuit, {.FundamentalFrequency = 1e3, .Harmonics = 3});
    REQUIRE(!hb.has_value());
    CHECK_THAT(hb.error(), ContainsSubstring("BBD clock drivers"));
}
