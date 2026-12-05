/**
 * @file    check_load_pull_tests.cpp
 * @brief   Tests for the checks of the input power, the grid of loads and the ports of a harmonic balance load-pull.
 */

#include "check_fixtures.h"
#include "simulation/check_load_pull.h"
#include <catch2/catch_test_macros.hpp>
#include <limits>

TEST_CASE("A load-pull grid drives a finite power and stays on the Smith chart, within the points allowed",
          "[check_load_pull][hb]") {
    CHECK_FALSE(Core::CheckLoadPullGrid({}));
    CHECK_FALSE(Core::CheckLoadPullGrid({.CenterReal = 0.3, .CenterImaginary = -0.4, .GridRadius = 0.49}));
    CHECK(
        Core::CheckLoadPullGrid({.CenterReal = 0.3, .CenterImaginary = -0.4, .GridRadius = 0.6})->contains("|Gamma|"));
    CHECK(Core::CheckLoadPullGrid({.GridRadius = 0.0})->contains("positive"));
    CHECK(Core::CheckLoadPullGrid({.PointsPerSide = Core::MIN_LOAD_PULL_POINTS_PER_SIDE - 1})->contains("points"));
    CHECK(Core::CheckLoadPullGrid({.PointsPerSide = Core::MAX_LOAD_PULL_POINTS_PER_SIDE + 1})->contains("points"));
    CHECK(Core::CheckLoadPullGrid({.InputPowerDbm = std::numeric_limits<double>::infinity()})->contains("input power"));
    CHECK(Core::CheckLoadPullGrid({.CenterReal = std::numeric_limits<double>::quiet_NaN()}));
}

TEST_CASE("A load-pull needs port 1 at the input and port 2 at the output on nodes of their own",
          "[check_load_pull][hb]") {
    SourceAndResistor setup;
    const Core::HarmonicBalanceSettings settings{.FundamentalFrequency = 1e6,
                                                 .Harmonics = 5,
                                                 .Samples = 0,
                                                 .PowerSweep = {},
                                                 .LoadPull = {.IsEnabled = true}};
    CHECK(Core::CheckLoadPullSettings(setup.Circuit, settings)->contains("load-pull needs two S-parameter ports"));
    setup.Circuit.AddPort({.Number = 1, .Node = 1, .ReferenceOhms = 50.0});
    setup.Circuit.AddPort({.Number = 2, .Node = 1, .ReferenceOhms = 50.0});
    CHECK(Core::CheckLoadPullSettings(setup.Circuit, settings)->contains("same node"));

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
    CHECK_FALSE(Core::CheckLoadPullSettings(two_port, settings));
    // The grid is checked too, and so is the grid of the balance
    Core::HarmonicBalanceSettings bad_grid = settings;
    bad_grid.LoadPull.GridRadius = 1.5;
    CHECK(Core::CheckLoadPullSettings(two_port, bad_grid));
    Core::HarmonicBalanceSettings bad_balance = settings;
    bad_balance.Harmonics = 0;
    CHECK(Core::CheckLoadPullSettings(two_port, bad_balance));
    Core::HarmonicBalanceSettings with_second_tone = settings;
    with_second_tone.SecondTone.IsEnabled = true;
    CHECK(Core::CheckLoadPullSettings(two_port, with_second_tone)->contains("second tone"));
}
