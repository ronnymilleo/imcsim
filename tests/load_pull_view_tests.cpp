/**
 * @file    load_pull_view_tests.cpp
 * @brief   Tests for the names, readouts and export figure of a harmonic balance load-pull, and how the results keep
 * it.
 */

#include "plots/load_pull_view.h"
#include "plots/plot_export.h"
#include "results/result_store.h"
#include <catch2/catch_test_macros.hpp>
#include <complex>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace {

/**
 * @brief   A load-pull of five by five loads over a disc of radius 0.5, whose output power and efficiency peak at the
 *          center and fall by 1 dB and 10 points per step of the grid.
 */
Core::LoadPull MakeLoadPull(const bool has_supply) {
    Core::LoadPull result{.FundamentalFrequency = 2e9,
                          .InputPowerDbm = 5.0,
                          .InputReferenceOhms = 50.0,
                          .OutputReferenceOhms = 50.0,
                          .GridCenter = {0.0, 0.0},
                          .GridRadius = 0.5,
                          .PointsPerSide = 5};
    for (int row = 0; row < 5; ++row) {
        for (int column = 0; column < 5; ++column) {
            const std::complex<double> reflection(-0.5 + 0.25 * column, -0.5 + 0.25 * row);
            const double steps = std::abs(row - 2) + std::abs(column - 2);
            Core::LoadPullPoint point{.Row = row,
                                      .Column = column,
                                      .LoadReflection = reflection,
                                      .LoadImpedance = 50.0 * (1.0 + reflection) / (1.0 - reflection),
                                      .OutputPowerDbm = 20.0 - steps,
                                      .GainDecibels = 15.0 - steps,
                                      .SupplyPowerWatts = has_supply ? 0.2 : 0.0};
            if (has_supply) {
                point.PowerAddedEfficiencyPercent = 50.0 - 10.0 * steps;
            }
            result.Points.push_back(point);
        }
    }
    result.LoadCount = static_cast<int>(result.Points.size());
    return result;
}

} // namespace

TEST_CASE("A load-pull exports a Smith chart of its contours and optimum loads and a table of its loads",
          "[load_pull]") {
    const GUI::ExportFigure figure = GUI::BuildLoadPullFigure(MakeLoadPull(true));
    REQUIRE(figure.Smith.has_value());
    const GUI::ExportSmith &smith = *figure.Smith;
    CHECK(smith.Title.contains("5.00 dBm"));
    // Three rings of output power and three of efficiency, and a dot at each optimum, both at the center
    CHECK(smith.Contours.size() == 6);
    CHECK(smith.Contours.front().Name.contains("Pout 19.00 dBm"));
    CHECK(smith.Contours.back().Dashed);
    REQUIRE(smith.Markers.size() == 2);
    CHECK(std::abs(smith.Markers.front().Point) < 1e-12);
    CHECK(smith.Markers.back().Name == "Max PAE");

    // The CSV lists every load with its reflection, impedance and figures
    REQUIRE(smith.Table.has_value());
    CHECK(smith.Table->Rows.size() == 25);
    CHECK(smith.Table->Columns.size() == smith.Table->Rows.front().size());
    const std::string csv = GUI::RenderCsv(figure);
    CHECK(csv.starts_with("Row,Column,Load reflection real"));
    CHECK(csv.contains("PAE (%)"));
    CHECK(GUI::RenderSvg(figure, {}).has_value());

    // Without a supply the efficiency has no contour, no optimum and an empty field in the table
    const GUI::ExportFigure passive = GUI::BuildLoadPullFigure(MakeLoadPull(false));
    CHECK(passive.Smith->Contours.size() == 3);
    CHECK(passive.Smith->Markers.size() == 1);
    CHECK(GUI::RenderCsv(passive).contains(",,"));
}

TEST_CASE("The readout of a load-pull picks the nearest load and describes it", "[load_pull]") {
    const Core::LoadPull result = MakeLoadPull(true);
    const std::size_t center = GUI::FindNearestLoad(result, {0.02, -0.03});
    CHECK(result.Points[center].Row == 2);
    CHECK(result.Points[center].Column == 2);
    const std::string reading = GUI::DescribeLoadPullPoint(result, center);
    CHECK(reading.contains("Gamma 0.000"));
    CHECK(reading.contains("Z 50 + j0 ohm"));
    CHECK(reading.contains("Pout 20.00 dBm, gain 15.00 dB"));
    CHECK(reading.contains("PAE 50.0 %"));
    CHECK(GUI::DescribeLoadPullPoint(result, 99).empty());
    CHECK(GUI::DescribeLoadPullOptima(result) == "Max Pout 20.00 dBm at 50 + j0 ohm; Max PAE 50.0 % at 50 + j0 ohm");
    CHECK(GUI::DescribeLoadPullOptima(MakeLoadPull(false)).starts_with("Max Pout"));
    CHECK_FALSE(GUI::DescribeLoadPullOptima(MakeLoadPull(false)).contains("PAE"));
}

TEST_CASE("The results keep one harmonic balance result: a single balance, a power sweep or a load-pull",
          "[load_pull][result_store]") {
    GUI::ResultStore results;
    results.SetPowerSweep(Core::PowerSweep{});
    CHECK(results.HasResult(GUI::Analysis::HARMONIC_BALANCE));

    // A load-pull started with its grid takes the place of the sweep, and grows load by load
    results.SetLoadPull(Core::LoadPull{.PointsPerSide = 5, .IsComplete = false});
    CHECK_FALSE(results.GetPowerSweep().has_value());
    const std::size_t version = results.GetLoadPullVersion();
    results.AppendLoadPullPoint(MakeLoadPull(false).Points.front());
    REQUIRE(results.GetLoadPull().has_value());
    CHECK(results.GetLoadPull()->Points.size() == 1);
    CHECK(results.GetLoadPull()->PointsPerSide == 5);
    CHECK(results.GetLoadPullVersion() != version);

    // The finished load-pull replaces the streamed loads, and its warnings are those of the analysis
    Core::LoadPull finished = MakeLoadPull(true);
    finished.Warnings = {"a warning"};
    results.SetLoadPull(finished);
    CHECK(results.GetLoadPull()->Points.size() == 25);
    CHECK(results.GetWarnings(GUI::Analysis::HARMONIC_BALANCE) == std::vector<std::string>{"a warning"});

    results.SetHarmonicBalance(Core::HarmonicBalance{});
    CHECK_FALSE(results.GetLoadPull().has_value());
    results.SetLoadPull(finished);
    CHECK_FALSE(results.GetHarmonicBalance().has_value());
    results.Clear(GUI::Analysis::HARMONIC_BALANCE);
    CHECK_FALSE(results.HasResult(GUI::Analysis::HARMONIC_BALANCE));

    // A load streamed after a change of the circuit starts a load-pull of its own
    results.AppendLoadPullPoint(finished.Points.front());
    CHECK_FALSE(results.GetLoadPull()->IsComplete);
    results.OnCircuitChanged();
    CHECK_FALSE(results.GetLoadPull().has_value());
}
