/**
 * @file    trace_events_tests.cpp
 * @brief   Tests for time-domain event and two-trace waveform measurements.
 */

#include "results/trace_events.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <numbers>
#include <vector>

namespace {

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

} // namespace

TEST_CASE("An RC step measures its 10-90% rise time, 2% settling time, zero overshoot and 50% crossing",
          "[trace_events]") {
    // V(t) = V0 * (1 - exp(-t / tau)): t_90 - t_10 = tau * ln(9), t_50 = tau * ln(2), t_2% = -tau * ln(0.02)
    constexpr double TAU = 1e-3;
    constexpr double AMPLITUDE = 5.0;
    std::vector<double> times;
    std::vector<double> values;
    for (int step = 0; step <= 4000; ++step) {
        const double time = step * 2.5e-6;
        times.push_back(time);
        values.push_back(AMPLITUDE * (1.0 - std::exp(-time / TAU)));
    }
    const auto events = GUI::ComputeTransientEvents(times, values, 0.0, 10e-3);
    REQUIRE(events);
    REQUIRE(events->RiseTime);
    CHECK_THAT(*events->RiseTime, WithinRel(TAU * std::log(9.0), 1e-3));
    CHECK_FALSE(events->FallTime);
    REQUIRE(events->SlewRate);
    CHECK_THAT(*events->SlewRate, WithinRel(0.8 * AMPLITUDE / (TAU * std::log(9.0)), 1e-3));
    REQUIRE(events->Overshoot);
    CHECK_THAT(*events->Overshoot, WithinAbs(0.0, 1e-3));
    REQUIRE(events->SettlingTime);
    CHECK_THAT(*events->SettlingTime, WithinRel(-TAU * std::log(0.02), 5e-3));
    REQUIRE(events->CrossingTime);
    CHECK_THAT(*events->CrossingTime, WithinRel(TAU * std::log(2.0), 1e-3));
    CHECK_FALSE(events->DutyCycle);
}

TEST_CASE("An underdamped second-order step measures its percent overshoot and final 2% entry", "[trace_events]") {
    // Standard second-order underdamped step with zeta = 0.5 and wn = 1000 rad/s:
    // peak overshoot = exp(-pi * zeta / sqrt(1 - zeta^2)) = exp(-pi / sqrt(3)) = 16.303%
    constexpr double ZETA = 0.5;
    constexpr double OMEGA_N = 1000.0;
    const double omega_d = OMEGA_N * std::sqrt(1.0 - ZETA * ZETA);
    std::vector<double> times;
    std::vector<double> values;
    for (int step = 0; step <= 5000; ++step) {
        const double time = step * 4e-6;
        const double env = std::exp(-ZETA * OMEGA_N * time);
        const double y =
            1.0 - env * (std::cos(omega_d * time) + (ZETA / std::sqrt(1.0 - ZETA * ZETA)) * std::sin(omega_d * time));
        times.push_back(time);
        values.push_back(y);
    }
    const auto events = GUI::ComputeTransientEvents(times, values, 0.0, 0.02);
    REQUIRE(events);
    const double expected_overshoot = 100.0 * std::exp(-std::numbers::pi * ZETA / std::sqrt(1.0 - ZETA * ZETA));
    REQUIRE(events->Overshoot);
    CHECK_THAT(*events->Overshoot, WithinAbs(expected_overshoot, 0.1));
    REQUIRE(events->SettlingTime);
    CHECK(*events->SettlingTime > 3e-3);
    CHECK(*events->SettlingTime < 9e-3);
}

TEST_CASE("A trapezoidal pulse train measures its duty cycle, rise time, fall time and slew rate", "[trace_events]") {
    // Period = 1 ms, high 25% of each period with symmetric 20 us linear edges between 0 V and 5 V
    constexpr double PERIOD = 1e-3;
    constexpr double EDGE = 20e-6;
    constexpr double HIGH_SPAN = 0.25 * PERIOD;
    std::vector<double> times;
    std::vector<double> values;
    for (int step = 0; step <= 4000; ++step) {
        const double time = step * 1e-6;
        const double phase = std::fmod(time, PERIOD);
        double voltage = 0.0;
        if (phase < EDGE) {
            voltage = 5.0 * (phase / EDGE);
        } else if (phase < HIGH_SPAN) {
            voltage = 5.0;
        } else if (phase < HIGH_SPAN + EDGE) {
            voltage = 5.0 * (1.0 - (phase - HIGH_SPAN) / EDGE);
        }
        times.push_back(time);
        values.push_back(voltage);
    }
    const auto events = GUI::ComputeTransientEvents(times, values, 0.0, 4e-3);
    REQUIRE(events);
    REQUIRE(events->DutyCycle);
    CHECK_THAT(*events->DutyCycle, WithinAbs(25.0, 0.2));
    // 10% to 90% of a 20 us linear ramp is 80% of 20 us = 16 us, giving 4 V / 16 us = 250 kV/s
    REQUIRE(events->RiseTime);
    CHECK_THAT(*events->RiseTime, WithinRel(16e-6, 1e-3));
    REQUIRE(events->FallTime);
    CHECK_THAT(*events->FallTime, WithinRel(16e-6, 1e-3));
    REQUIRE(events->SlewRate);
    CHECK_THAT(*events->SlewRate, WithinRel(250e3, 1e-3));
    CHECK_FALSE(events->Overshoot);
    CHECK_FALSE(events->SettlingTime);
}

TEST_CASE("A flat trace with floating-point residue reports no spurious events", "[trace_events]") {
    const std::vector<double> times = {0.0, 1e-3, 2e-3, 3e-3};
    const std::vector<double> values = {3.3, 3.3 + 1e-15, 3.3 - 1e-15, 3.3};
    const auto events = GUI::ComputeTransientEvents(times, values, 0.0, 3e-3);
    REQUIRE(events);
    CHECK_FALSE(events->DutyCycle);
    CHECK_FALSE(events->RiseTime);
    CHECK_FALSE(events->FallTime);
    CHECK_FALSE(events->SlewRate);
    CHECK_FALSE(events->Overshoot);
    CHECK_FALSE(events->SettlingTime);
    CHECK_FALSE(events->CrossingTime);
}

TEST_CASE("Propagation delay and swing ratio handle both non-inverting and inverting stages", "[trace_events]") {
    // Rising input step at 10 ns driving an inverting stage that falls at 14.5 ns with 2x voltage swing
    const std::vector<double> times = {0.0, 9e-9, 11e-9, 13.5e-9, 15.5e-9, 30e-9};
    const std::vector<double> input = {0.0, 0.0, 1.0, 1.0, 1.0, 1.0};
    const std::vector<double> inverted = {5.0, 5.0, 5.0, 5.0, 3.0, 3.0};
    const auto delay = GUI::ComputePropagationDelay(times, input, inverted, 0.0, 30e-9);
    REQUIRE(delay);
    CHECK_THAT(*delay, WithinAbs(4.5e-9, 1e-12));

    // Swing ratio ignores the 3 V DC bias and compares 2 Vpp to 1 Vpp = 2.0
    const auto ratio = GUI::ComputeTraceRatio(times, input, inverted, 0.0, 30e-9);
    REQUIRE(ratio);
    CHECK_THAT(*ratio, WithinAbs(2.0, 1e-9));
}
