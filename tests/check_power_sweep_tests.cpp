/**
 * @file    check_power_sweep_tests.cpp
 * @brief   Tests for the checks of the range of powers and the ports of a harmonic balance power sweep.
 */

#include "check_fixtures.h"
#include "simulation/check_power_sweep.h"
#include <catch2/catch_test_macros.hpp>
#include <limits>

TEST_CASE("A power sweep rises from its start to its stop in positive steps, within the points allowed",
          "[check_power_sweep][hb]") {
    CHECK_FALSE(Core::CheckPowerSweepRange({.StartPowerDbm = -30.0, .StopPowerDbm = 10.0, .StepPowerDbm = 1.0}));
    // A single power is a sweep of one point
    CHECK_FALSE(Core::CheckPowerSweepRange({.StartPowerDbm = 0.0, .StopPowerDbm = 0.0, .StepPowerDbm = 1.0}));
    CHECK(Core::CheckPowerSweepRange({.StartPowerDbm = 0.0, .StopPowerDbm = 10.0, .StepPowerDbm = 0.0})
              ->contains("step must be positive"));
    CHECK(Core::CheckPowerSweepRange({.StartPowerDbm = 10.0, .StopPowerDbm = 0.0, .StepPowerDbm = 1.0})
              ->contains("below the start"));
    CHECK(Core::CheckPowerSweepRange({.StartPowerDbm = 0.0, .StopPowerDbm = 100.0, .StepPowerDbm = 0.01})
              ->contains("larger step"));
    CHECK(Core::CheckPowerSweepRange(
        {.StartPowerDbm = std::numeric_limits<double>::quiet_NaN(), .StopPowerDbm = 0.0, .StepPowerDbm = 1.0}));
}

TEST_CASE("A power sweep needs port 1 at the input and port 2 at the output on nodes of their own",
          "[check_power_sweep][hb]") {
    SourceAndResistor setup;
    const Core::HarmonicBalanceSettings settings{
        .FundamentalFrequency = 1e6,
        .Harmonics = 5,
        .Samples = 0,
        .PowerSweep = {.IsEnabled = true, .StartPowerDbm = -20.0, .StopPowerDbm = 0.0, .StepPowerDbm = 1.0}};
    CHECK(Core::CheckPowerSweepSettings(setup.Circuit, settings)->contains("two S-parameter ports"));
    setup.Circuit.AddPort({.Number = 1, .Node = 1, .ReferenceOhms = 50.0});
    CHECK(Core::CheckPowerSweepSettings(setup.Circuit, settings)->contains("two S-parameter ports"));
    // The second port on the node of the first one is refused as the S-parameter analysis refuses it
    setup.Circuit.AddPort({.Number = 2, .Node = 1, .ReferenceOhms = 50.0});
    CHECK(Core::CheckPowerSweepSettings(setup.Circuit, settings)->contains("same node"));

    Core::Resistor series;
    series.SetName("R2");
    series.SetValue(50.0);
    Core::Resistor shunt;
    shunt.SetName("R3");
    shunt.SetValue(1e3);
    Core::Ground ground;
    Core::Circuit two_port;
    two_port.Add(series, {1, 2});
    two_port.Add(shunt, {2, 0});
    two_port.Add(ground, {0});
    two_port.AddPort({.Number = 1, .Node = 1, .ReferenceOhms = 50.0});
    two_port.AddPort({.Number = 2, .Node = 2, .ReferenceOhms = 50.0});
    CHECK_FALSE(Core::CheckPowerSweepSettings(two_port, settings));
    // The range is checked too, and so is the grid of the balance
    Core::HarmonicBalanceSettings bad_range = settings;
    bad_range.PowerSweep.StepPowerDbm = -1.0;
    CHECK(Core::CheckPowerSweepSettings(two_port, bad_range));
    Core::HarmonicBalanceSettings bad_grid = settings;
    bad_grid.Harmonics = 0;
    CHECK(Core::CheckPowerSweepSettings(two_port, bad_grid));
    Core::HarmonicBalanceSettings with_second_tone = settings;
    with_second_tone.SecondTone.IsEnabled = true;
    with_second_tone.SecondTone.Frequency = 1.05e6;
    with_second_tone.Harmonics = 3;
    CHECK_FALSE(Core::CheckPowerSweepSettings(two_port, with_second_tone));

    with_second_tone.Harmonics = 2;
    CHECK(Core::CheckPowerSweepSettings(two_port, with_second_tone)->contains("diamond order >= 3"));

    with_second_tone.Harmonics = 3;
    with_second_tone.SecondTone.Truncation = Core::MixingTruncation::BOX;
    with_second_tone.SecondTone.Harmonics = 2;
    CHECK_FALSE(Core::CheckPowerSweepSettings(two_port, with_second_tone));

    with_second_tone.SecondTone.Harmonics = 1;
    CHECK(Core::CheckPowerSweepSettings(two_port, with_second_tone)->contains("box orders >= 2"));

    with_second_tone.SecondTone.Harmonics = 2;
    with_second_tone.SecondTone.Frequency = 2.0 * with_second_tone.FundamentalFrequency;
    CHECK(Core::CheckPowerSweepSettings(two_port, with_second_tone)->contains("IM3 frequencies off DC"));
}
