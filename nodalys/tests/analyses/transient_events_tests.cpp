/**
 * @file    transient_events_tests.cpp
 * @brief   Tests for exact threshold-crossing event root finding and cubic dense output in transient analysis.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "analyses/transient/dense_output.h"
#include "devices/passive/switch_device.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <nodalys/nodalys.h>
#include <numbers>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

/**
 * @brief   Finds the first time instant in `result.Times` where `predicate(value)` holds on `node`.
 */
template <typename Predicate>
double FindCrossingTime(const Nodalys::TransientResult &result, const int node, const Predicate &predicate) {
    const std::vector<double> &voltages = result.NodeVoltages[static_cast<std::size_t>(node)];
    for (std::size_t i = 0; i < result.Times.size(); ++i) {
        if (predicate(voltages[i])) {
            return result.Times[i];
        }
    }
    FAIL("no output point satisfied the crossing predicate");
    return 0.0;
}

/**
 * @brief   Finds the recorded corner timestamp closest to `expected` inside `times`.
 */
double ClosestTimestamp(const std::vector<double> &times, const double expected) {
    REQUIRE_FALSE(times.empty());
    return *std::ranges::min_element(times, [expected](const double a, const double b) {
        return std::fabs(a - expected) < std::fabs(b - expected);
    });
}

} // namespace

TEST_CASE("SwitchDevice respects HoldDiscreteState and exposes signed hysteretic indicators",
          "[nodalys][transient][events]") {
    const Nodalys::SwitchParameters params{.Threshold = 2.5,
                                           .Hysteresis = 0.5,
                                           .OnResistance = 1.0,
                                           .OffResistance = 1e6};
    Nodalys::SwitchDevice sw(0, -1, 1, -1, params);
    Nodalys::MnaSystem sys(2, 0);

    // Committed state is open: closing threshold is Threshold + Hysteresis = 3.0 V
    const std::vector<double> x_below = {0.0, 2.0};
    const std::vector<double> x_above = {0.0, 3.5};
    CHECK_THAT(sw.EvaluateEvent(0, x_below), WithinAbs(-1.0, 1e-12));
    CHECK_THAT(sw.EvaluateEvent(0, x_above), WithinAbs(0.5, 1e-12));

    // Holding discrete state keeps the switch open even when control exceeds 3.0 V
    sys.Clear();
    sw.Stamp(sys, x_above, {.IsTransient = true, .HoldDiscreteState = true, .Time = 1e-3, .TimeStep = 1e-3});
    CHECK_FALSE(sw.HasSwitched());
    CHECK_THAT(sys.Entry(0, 0), WithinRel(1.0 / params.OffResistance, 1e-12));

    // Releasing HoldDiscreteState commits the transition to closed
    sys.Clear();
    sw.Stamp(sys, x_above, {.IsTransient = true, .HoldDiscreteState = false, .Time = 1e-3, .TimeStep = 1e-3});
    CHECK(sw.HasSwitched());
    sw.AcceptStep(x_above);
    CHECK_FALSE(sw.HasSwitched());

    // Committed state is now closed: opening threshold is Threshold - Hysteresis = 2.0 V
    const std::vector<double> x_mid = {0.0, 2.2};
    const std::vector<double> x_low = {0.0, 1.5};
    CHECK_THAT(sw.EvaluateEvent(0, x_mid), WithinAbs(-0.2, 1e-12));
    CHECK_THAT(sw.EvaluateEvent(0, x_low), WithinAbs(0.5, 1e-12));
}

TEST_CASE("SwitchDevice rising and falling hysteretic transitions land within 1 ns of exact roots",
          "[nodalys][transient][events]") {
    // 1 kHz triangle-like slow piecewise ramp up then down across Threshold +/- Hysteresis = 3.0 V / 2.0 V
    // Ramp up: 0 V at t=0 to 5 V at t=1 ms => crosses 3.0 V at t = 0.6 ms
    // Ramp down: 5 V at t=1 ms to 0 V at t=2 ms => crosses 2.0 V at t = 1.6 ms
    const Nodalys::PwlParameters ramp{.Points = {{0.0, 0.0}, {1e-3, 5.0}, {2e-3, 0.0}}};
    const Nodalys::SwitchParameters params{.Threshold = 2.5,
                                           .Hysteresis = 0.5,
                                           .OnResistance = 0.01,
                                           .OffResistance = 1e9};

    Nodalys::CircuitBuilder builder;
    builder.AddVpwl("Vctrl", 1, 0, ramp);
    builder.AddVdc("Vsup", 2, 0, 10.0);
    builder.AddSwitch("S1", 2, 3, 1, 0, params);
    builder.AddResistor("Rload", 3, 0, 100.0);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto result = Nodalys::ComputeTransient(*circuit, {.StopTime = 2e-3, .TimeStep = 100e-6, .MaxStep = 500e-6});
    REQUIRE(result.has_value());

    const double close_time = FindCrossingTime(*result, 3, [](const double v) { return v > 5.0; });
    CHECK_THAT(close_time, WithinAbs(0.6e-3, 1e-9));

    // Find falling crossing after t = 1 ms
    double open_time = 0.0;
    for (std::size_t i = 0; i < result->Times.size(); ++i) {
        if (result->Times[i] > 1e-3 && result->NodeVoltages[3][i] < 1.0) {
            open_time = result->Times[i];
            break;
        }
    }
    CHECK_THAT(open_time, WithinAbs(1.6e-3, 1e-9));
}

TEST_CASE("Relay coil exponential current buildup closes contact at the exact analytical instant",
          "[nodalys][transient][events]") {
    // Coil: R = 10 Ohm, L = 100 mH (tau = 10 ms), stepped to 5 V via a 1 ns edge.
    // Switch senses resistor voltage V_coil_R = 5 * (1 - exp(-t / 10 ms)); threshold = 3.0 V -> t* = -10 ms * ln(0.4).
    constexpr double COIL_R = 10.0;
    constexpr double COIL_L = 100e-3;
    constexpr double SUPPLY_V = 5.0;
    constexpr double THRESHOLD = 2.5;
    constexpr double HYSTERESIS = 0.5;
    const double expected_t = -(COIL_L / COIL_R) * std::log(1.0 - (THRESHOLD + HYSTERESIS) / SUPPLY_V);

    Nodalys::CircuitBuilder builder;
    builder.AddVpulse(
        "Vcoil",
        1,
        0,
        {.Low = 0.0, .High = SUPPLY_V, .Delay = 0.0, .RiseTime = 1e-9, .FallTime = 1e-9, .Width = 1.0, .Period = 2.0});
    builder.AddRelay("K1",
                     1,
                     0,
                     2,
                     3,
                     COIL_R,
                     COIL_L,
                     {.Threshold = THRESHOLD, .Hysteresis = HYSTERESIS, .OnResistance = 0.01, .OffResistance = 1e9});
    builder.AddVdc("Vload", 2, 0, 10.0);
    builder.AddResistor("Rload", 3, 0, 100.0);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto result = Nodalys::ComputeTransient(
        *circuit,
        {.StopTime = 20e-3, .TimeStep = 500e-6, .MaxStep = 20e-6, .Method = Nodalys::IntegrationMethod::TRAPEZOIDAL});
    REQUIRE(result.has_value());

    const double contact_close = FindCrossingTime(*result, 3, [](const double v) { return v > 5.0; });
    CHECK_THAT(contact_close, WithinAbs(expected_t, 5e-8));
    CHECK_THAT(ClosestTimestamp(result->Times, expected_t), WithinAbs(contact_close, 1e-12));
}

TEST_CASE("Thyristor breakover and GTO ramp turn-off locate exact threshold crossing instants",
          "[nodalys][transient][events]") {
    SECTION("SCR breakover under slow ramp locates exact breakover instant") {
        // Linear ramp 0 -> 10 V in 2 ms crosses 5.0 V breakover at t* = 1.0 ms
        const Nodalys::PwlParameters supply_ramp{.Points = {{0.0, 0.0}, {2e-3, 10.0}}};
        Nodalys::ThyristorParameters params;
        params.BreakoverVoltage = 5.0;
        params.OnThresholdVoltage = 0.9;
        params.OnResistance = 0.01;
        params.OffResistance = 1e9;
        params.HoldingCurrent = 5e-3;

        Nodalys::CircuitBuilder builder;
        builder.AddVpwl("V1", 1, 0, supply_ramp);
        builder.AddThyristor("SCR1", 1, 2, 3, params);
        builder.AddResistor("Rload", 2, 0, 100.0);
        builder.AddVdc("Vg", 3, 2, 0.0);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const auto result =
            Nodalys::ComputeTransient(*circuit, {.StopTime = 2e-3, .TimeStep = 100e-6, .MaxStep = 400e-6});
        REQUIRE(result.has_value());

        const double fire_time = FindCrossingTime(*result, 2, [](const double v) { return v > 1.0; });
        CHECK_THAT(fire_time, WithinAbs(1.0e-3, 1e-9));
    }

    SECTION("GTO slow negative gate ramp turns off at exact gate turn-off threshold") {
        // Gate ramps from 0 to -15 V over [2 ms, 3 ms]; with V_GT = 0.7 V, R_G = 10 Ohm, I_GQ = 0.5 A,
        // turn-off occurs at V_G = -5.7 V => t* = 2 ms + (5.7 / 15) * 1 ms = 2.38 ms
        Nodalys::ThyristorParameters gto;
        gto.GateResistance = 10.0;
        gto.GateTurnOffCurrent = 0.5;
        const Nodalys::PwlParameters gate_drive{
            .Points =
                {{0.0, 0.0}, {0.5e-3, 0.0}, {0.51e-3, 5.0}, {0.7e-3, 5.0}, {0.71e-3, 0.0}, {2e-3, 0.0}, {3e-3, -15.0}}};
        Nodalys::CircuitBuilder builder;
        builder.AddVdc("V1", 1, 0, 100.0);
        builder.AddThyristor("GTO1", 1, 2, 3, gto);
        builder.AddResistor("R1", 2, 0, 10.0);
        builder.AddVpwl("Vg", 3, 2, gate_drive);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const auto result =
            Nodalys::ComputeTransient(*circuit, {.StopTime = 3e-3, .TimeStep = 100e-6, .MaxStep = 400e-6});
        REQUIRE(result.has_value());

        double turn_off = 0.0;
        for (std::size_t i = 0; i < result->Times.size(); ++i) {
            if (result->Times[i] > 2e-3 && result->NodeVoltages[2][i] < 1.0) {
                turn_off = result->Times[i];
                break;
            }
        }
        CHECK_THAT(turn_off, WithinAbs(2.38e-3, 1e-9));
    }
}

TEST_CASE("DigitalEngineDevice A2D threshold crossing on slow analog ramp locates exact crossing instant",
          "[nodalys][transient][events][digital]") {
    // Slow piecewise linear ramp 0 -> 5 V over 2 ms crosses VThresholdHigh = 3.5 V at t* = 1.4 ms
    constexpr double EXPECTED_CROSSING = 1.4e-3;
    constexpr double PROP_DELAY = 10e-9;

    Nodalys::CircuitBuilder builder(3);
    builder.AddVpwl("Vin", 1, 0, {.Points = {{0.0, 0.0}, {2e-3, 5.0}}});
    builder.AddDigitalBuffer("U1",
                             2,
                             1,
                             {.VThresholdLow = 1.5,
                              .VThresholdHigh = 3.5,
                              .PropagationDelay = PROP_DELAY,
                              .RiseTime = 1e-9,
                              .FallTime = 1e-9});
    builder.AddResistor("Rload", 2, 0, 1e3);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    const auto result = Nodalys::ComputeTransient(*circuit, {.StopTime = 2e-3, .TimeStep = 100e-6, .MaxStep = 500e-6});
    REQUIRE(result.has_value());

    const double input_cross_corner = ClosestTimestamp(result->Times, EXPECTED_CROSSING);
    CHECK_THAT(input_cross_corner, WithinAbs(EXPECTED_CROSSING, 1e-9));

    const double output_rise_time = FindCrossingTime(*result, 2, [](const double v) { return v > 2.5; });
    CHECK(output_rise_time >= EXPECTED_CROSSING + PROP_DELAY - 1e-9);
    CHECK(output_rise_time <= EXPECTED_CROSSING + PROP_DELAY + 2e-9);
}

TEST_CASE("DenseOutput interpolates cubic polynomials exactly and delivers sub-linear error for MaxStep > TimeStep",
          "[nodalys][transient][dense_output]") {
    SECTION("Unit test reproduces an arbitrary cubic polynomial to machine precision") {
        auto cubic = [](const double t) { return 2.5 * t * t * t - 1.2 * t * t + 0.7 * t + 3.1; };
        const double t_older = 0.1;
        const double t_old = 0.25;
        const double t_start = 0.55;
        const double t_end = 1.05;
        const Nodalys::DenseTimeGrid grid{.StartTime = t_start,
                                          .EndTime = t_end,
                                          .PreviousStep = t_start - t_old,
                                          .OlderStep = t_old - t_older};
        const std::vector<double> v_older = {cubic(t_older)};
        const std::vector<double> v_old = {cubic(t_old)};
        const std::vector<double> v_start = {cubic(t_start)};
        const std::vector<double> v_end = {cubic(t_end)};
        const Nodalys::DensePoints points{.Older = v_older, .Old = v_old, .Start = v_start, .End = v_end};

        std::vector<double> out;
        for (const double target : {0.55, 0.62, 0.78, 0.91, 1.05}) {
            const Nodalys::InterpolationWeights w = Nodalys::ComputeDenseOutputWeights(target, grid);
            Nodalys::EvaluateDenseOutput(w, points, out);
            CHECK_THAT(out[0], WithinAbs(cubic(target), 1e-12));
        }
    }

    SECTION("Smooth sinusoid with sparse MaxStep achieves orders-of-magnitude better accuracy than linear") {
        // 50 Hz sine sampled on a fine 10 us output grid while allowing MaxStep = 400 us
        constexpr double FREQ = 50.0;
        constexpr double AMP = 10.0;
        constexpr double STOP = 20e-3;
        constexpr double OUT_STEP = 10e-6;
        constexpr double MAX_STEP = 400e-6;

        Nodalys::CircuitBuilder builder;
        builder.AddVsine("V1", 1, 0, {.Amplitude = AMP, .Frequency = FREQ});
        builder.AddResistor("R1", 1, 2, 1e3);
        builder.AddCapacitor("C1", 2, 0, 100e-9);
        auto circuit = builder.Build();
        REQUIRE(circuit.has_value());

        const auto result = Nodalys::ComputeTransient(*circuit,
                                                      {.StopTime = STOP,
                                                       .TimeStep = OUT_STEP,
                                                       .MaxStep = MAX_STEP,
                                                       .Method = Nodalys::IntegrationMethod::TRAPEZOIDAL});
        REQUIRE(result.has_value());

        // Compare dense-output node 1 (smooth sine) across the cubic history regime (t >= 1.5 ms)
        double max_err = 0.0;
        for (std::size_t i = 0; i < result->Times.size(); ++i) {
            const double t = result->Times[i];
            if (t < 1.5e-3) {
                continue;
            }
            const double exact = AMP * std::sin(2.0 * std::numbers::pi * FREQ * t);
            max_err = std::max(max_err, std::fabs(result->NodeVoltages[1][i] - exact));
        }
        // Linear interpolation over 400 us on 50 Hz 10 V sine has peak sag ~ 0.5 * A * (w*h/2)^2 ~ 0.020 V;
        // cubic dense output must be orders of magnitude smaller (< 2e-4 V).
        CHECK(max_err < 2e-4);
    }
}

TEST_CASE("Dense output shows zero polynomial ringing or overshoot across a sharp switch discontinuity",
          "[nodalys][transient][events][dense_output]") {
    const Nodalys::PwlParameters ramp{.Points = {{0.0, 0.0}, {2e-3, 5.0}}};
    const Nodalys::SwitchParameters params{.Threshold = 2.5,
                                           .Hysteresis = 0.0,
                                           .OnResistance = 0.01,
                                           .OffResistance = 1e9};

    Nodalys::CircuitBuilder builder;
    builder.AddVpwl("Vctrl", 1, 0, ramp);
    builder.AddVdc("Vsup", 2, 0, 10.0);
    builder.AddSwitch("S1", 2, 3, 1, 0, params);
    builder.AddResistor("Rload", 3, 0, 100.0);
    auto circuit = builder.Build();
    REQUIRE(circuit.has_value());

    // Output grid is fine (5 us) while MaxStep is coarse (200 us)
    const auto result = Nodalys::ComputeTransient(*circuit, {.StopTime = 2e-3, .TimeStep = 5e-6, .MaxStep = 200e-6});
    REQUIRE(result.has_value());

    const double v_closed = 10.0 * 100.0 / (100.0 + params.OnResistance);
    for (std::size_t i = 0; i < result->Times.size(); ++i) {
        const double v = result->NodeVoltages[3][i];
        INFO("t=" << result->Times[i] << " v=" << v);
        CHECK(v >= -1e-12);
        CHECK(v <= v_closed + 1e-12);
    }
}
