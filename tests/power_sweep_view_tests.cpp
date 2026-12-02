/**
 * @file    power_sweep_view_tests.cpp
 * @brief   Tests for the curves, readouts and export figure of a harmonic balance power sweep, and how the results keep
 * it.
 */

#include "plots/power_sweep_view.h"
#include "results/result_store.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace {

Core::PowerSweepPoint MakePoint(const double input_dbm, const double gain_db, const std::optional<double> efficiency) {
    return {.InputPowerDbm = input_dbm,
            .OutputPowerDbm = input_dbm + gain_db,
            .GainDecibels = gain_db,
            .TransmissionS21 = {},
            // The phase lags 0.5 degree more for each dB of input power above -10 dBm
            .PhaseDegrees = -170.0 - (input_dbm + 10.0) * 0.5,
            .SupplyPowerWatts = efficiency ? 0.1 : 0.0,
            .PowerAddedEfficiencyPercent = efficiency};
}

Core::PowerSweep MakeSweep(const bool has_supply) {
    const auto efficiency = [has_supply](const double value) {
        return has_supply ? std::optional(value) : std::nullopt;
    };
    return {.FundamentalFrequency = 1e6,
            .InputReferenceOhms = 50.0,
            .OutputReferenceOhms = 50.0,
            .Points = {MakePoint(-10.0, 15.0, efficiency(1.0)),
                       MakePoint(-5.0, 14.8, efficiency(3.0)),
                       MakePoint(0.0, 13.0, efficiency(20.0))},
            .OneDecibelCompression = Core::CompressionPoint{.InputPowerDbm = -3.0, .OutputPowerDbm = 11.0},
            .Warnings = {},
            .IsComplete = true};
}

} // namespace

TEST_CASE("A power sweep exports output power and gain, efficiency and AM/PM against the input power",
          "[power_sweep]") {
    const GUI::ExportFigure figure = GUI::BuildPowerSweepFigure(MakeSweep(true));
    CHECK(figure.XAxis.Unit == "dBm");
    REQUIRE(figure.Xs.size() == 3);
    REQUIRE(figure.Panels.size() == 3);
    REQUIRE(figure.Panels[0].Series.size() == 2);
    CHECK(figure.Panels[0].Series[1].Values[2] == 13.0);
    // The compression point is marked where it is, and named
    REQUIRE(figure.Panels[0].Notes.size() == 1);
    CHECK(figure.Panels[0].Notes[0].X == -3.0);
    CHECK(figure.Panels[0].Notes[0].Text.contains("P1dB"));
    CHECK(figure.Panels[1].Series[0].Values[2] == 20.0);
    // The AM/PM is the shift from the first point, with the compression point marked on it as well
    CHECK(figure.Panels[2].Series[0].LegendLabel == "AM/PM");
    CHECK(figure.Panels[2].Series[0].Values == std::vector<double>{0.0, -2.5, -5.0});
    REQUIRE(figure.Panels[2].Notes.size() == 1);
    CHECK(figure.Panels[2].Notes[0].X == -3.0);
    CHECK_THAT(figure.Panels[2].Notes[0].Y, Catch::Matchers::WithinAbs(-3.5, 1e-12));

    // Without a supply there is no efficiency to plot
    const GUI::ExportFigure passive = GUI::BuildPowerSweepFigure(MakeSweep(false));
    CHECK(passive.Panels.size() == 2);
}

TEST_CASE("The readout of a power sweep picks the nearest point and describes it", "[power_sweep]") {
    const Core::PowerSweep sweep = MakeSweep(true);
    CHECK(GUI::FindNearestPowerPoint(sweep, -20.0) == 0);
    CHECK(GUI::FindNearestPowerPoint(sweep, -6.0) == 1);
    CHECK(GUI::FindNearestPowerPoint(sweep, -2.0) == 2);
    CHECK(GUI::FindNearestPowerPoint(sweep, 9.0) == 2);
    CHECK(GUI::DescribePowerSweepPoint(sweep, 1).contains("Pin -5.00 dBm"));
    CHECK(GUI::DescribePowerSweepPoint(sweep, 1).contains("PAE 3.0 %"));
    CHECK(GUI::DescribePowerSweepPoint(sweep, 1).contains("AM/PM -2.5 deg (phase of S21 -172.5 deg)"));
    CHECK(GUI::DescribePowerSweepPoint(sweep, 7).empty());
    Core::PowerSweep flat = sweep;
    flat.OneDecibelCompression.reset();
    CHECK(GUI::DescribeCompression(flat).contains("No 1 dB"));
}

TEST_CASE("The results keep either the single harmonic balance or its power sweep, which grows point by point",
          "[power_sweep][result_store]") {
    GUI::ResultStore results;
    results.SetHarmonicBalance(Core::HarmonicBalance{});
    CHECK(results.HasResult(GUI::Analysis::HARMONIC_BALANCE));

    // A streamed point starts a sweep in place of the single balance, marked as not complete
    results.AppendPowerSweepPoint(MakePoint(-10.0, 15.0, std::nullopt));
    CHECK_FALSE(results.GetHarmonicBalance().has_value());
    REQUIRE(results.GetPowerSweep().has_value());
    CHECK_FALSE(results.GetPowerSweep()->IsComplete);
    const std::size_t version = results.GetPowerSweepVersion();
    results.AppendPowerSweepPoint(MakePoint(-5.0, 15.0, std::nullopt));
    CHECK(results.GetPowerSweep()->Points.size() == 2);
    CHECK(results.GetPowerSweepVersion() != version);

    // The finished sweep replaces the streamed points, and its warnings are those of the analysis
    Core::PowerSweep finished = MakeSweep(true);
    finished.Warnings = {"a warning"};
    results.SetPowerSweep(finished);
    CHECK(results.GetPowerSweep()->Points.size() == 3);
    CHECK(results.GetWarnings(GUI::Analysis::HARMONIC_BALANCE) == std::vector<std::string>{"a warning"});

    results.Clear(GUI::Analysis::HARMONIC_BALANCE);
    CHECK_FALSE(results.HasResult(GUI::Analysis::HARMONIC_BALANCE));
    results.SetPowerSweep(finished);
    results.OnCircuitChanged();
    CHECK_FALSE(results.GetPowerSweep().has_value());
}
