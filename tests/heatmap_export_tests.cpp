/**
 * @file    heatmap_export_tests.cpp
 * @brief   Tests for exporting 2-D and 3-D AC sweep heat maps to SVG images and CSV tables.
 */

#include "plots/plot_export.h"
#include "plots/plot_export_heatmap.h"
#include "results/ac_heatmap.h"
#include "results/parameter_step.h"
#include "results/result_store.h"
#include "windows/output_tabs/ac_heatmap_view.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cstddef>
#include <limits>
#include <string>
#include <vector>

namespace {

using Catch::Matchers::ContainsSubstring;

Core::ACSweep MakeSweep(const double base) {
    Core::ACSweep sweep;
    sweep.Frequencies = {1.0, 10.0, 100.0};
    sweep.NodeMagnitudesDecibels = {{}, {base + 1.0, base + 2.0, base + 3.0}};
    sweep.NodePhasesDegrees = {{}, {base - 1.0, base - 2.0, base - 3.0}};
    sweep.CurrentMagnitudesDecibels = {{.Name = "I(R1)", .Values = {base + 10.0, base + 20.0, base + 30.0}}};
    sweep.CurrentPhasesDegrees = {{.Name = "I(R1)", .Values = {base - 10.0, base - 20.0, base - 30.0}}};
    return sweep;
}

GUI::StepFamily<Core::ACSweep> MakeStepFamily() {
    return {.Parameter = "R1",
            .Unit = "Ohm",
            .Values = {1e3, 2e3},
            .Results = {MakeSweep(0.0), MakeSweep(100.0)},
            .Selected = 0};
}

GUI::StepFamily2D<Core::ACSweep> MakeStepGrid() {
    GUI::StepFamily<Core::ACSweep> first = MakeStepFamily();
    GUI::StepFamily<Core::ACSweep> second = MakeStepFamily();
    second.Results = {MakeSweep(1000.0), MakeSweep(2000.0)};
    return {.Parameter = "C1", .Unit = "F", .Values = {1e-9, 2e-9}, .Families = {first, second}, .Selected = 0};
}

std::size_t CountOccurrences(const std::string &text, const std::string &pattern) {
    std::size_t count = 0;
    for (std::size_t position = text.find(pattern); position != std::string::npos;
         position = text.find(pattern, position + pattern.size())) {
        ++count;
    }
    return count;
}

} // namespace

TEST_CASE("A 2-D stepped AC sweep exports a heat map to SVG and CSV", "[heatmap_export]") {
    GUI::ResultStore results;
    results.SetACSweepSteps(MakeStepFamily());
    const GUI::HeatmapViewState state{.Trace = 0, .Quantity = GUI::HeatmapQuantity::MAGNITUDE};

    REQUIRE(GUI::CanExportACSweepHeatmap(results, state));
    const GUI::ExportFigure figure = GUI::BuildACSweepHeatmapFigure(results, state);
    REQUIRE(figure.Heatmap.has_value());
    CHECK(figure.Heatmap->Title == "V(1) \u2014 Gain (dB)");
    CHECK(figure.Heatmap->RowParameter == "R1");
    CHECK(figure.Heatmap->ColParameter == "Frequency");
    CHECK(figure.Heatmap->ValueUnit == "dB");
    REQUIRE(figure.Heatmap->Cells.size() == 6);

    const auto light_svg = GUI::RenderSvg(figure, {.Width = 1200, .Height = 800, .Dark = false});
    const auto dark_svg = GUI::RenderSvg(figure, {.Width = 1200, .Height = 800, .Dark = true});
    REQUIRE(light_svg.has_value());
    REQUIRE(dark_svg.has_value());

    // 1 canvas background + 1 plot background + 6 finite data cells + 64 Viridis colorbar segments
    CHECK(CountOccurrences(*light_svg, "<rect ") == 72);
    CHECK(CountOccurrences(*dark_svg, "<rect ") == 72);
    CHECK_THAT(*light_svg, ContainsSubstring("fill=\"#ffffff\""));
    CHECK_THAT(*dark_svg, ContainsSubstring("fill=\"#1e2229\""));
    CHECK_THAT(*light_svg, ContainsSubstring("V(1) \u2014 Gain (dB)"));
    CHECK_THAT(*light_svg, ContainsSubstring(">Frequency</text>"));
    CHECK_THAT(*light_svg, ContainsSubstring(">R1</text>"));
    CHECK_THAT(*light_svg, ContainsSubstring(">1kOhm</text>"));
    CHECK_THAT(*light_svg, ContainsSubstring(">1Hz</text>"));
    CHECK_THAT(*light_svg, ContainsSubstring(">100Hz</text>"));
    CHECK_THAT(*light_svg, ContainsSubstring(">dB</text>"));
    CHECK_THAT(*light_svg, ContainsSubstring(">1.0</text>"));
    CHECK_THAT(*light_svg, ContainsSubstring(">52.0</text>"));
    CHECK_THAT(*light_svg, ContainsSubstring(">103.0</text>"));

    const std::string csv = GUI::RenderCsv(figure);
    CHECK(csv
          == "R1 (Ohm) \\ Frequency (Hz),1,10,100\n"
             "1000,1,2,3\n"
             "2000,101,102,103\n");
}

TEST_CASE("A 3-D AC sweep grid exports every plane orientation and includes the fixed slice in its title",
          "[heatmap_export]") {
    GUI::ResultStore results;
    results.SetACSweepGrid(MakeStepGrid());

    // FREQUENCY_OUTER with inner R1 slice 1 (2kOhm)
    const GUI::HeatmapViewState outer_state{.Trace = 0,
                                            .Quantity = GUI::HeatmapQuantity::MAGNITUDE,
                                            .Plane = GUI::HeatmapPlane::FREQUENCY_OUTER,
                                            .Slice = 1};
    REQUIRE(GUI::CanExportACSweepHeatmap(results, outer_state));
    const GUI::ExportFigure outer_fig = GUI::BuildACSweepHeatmapFigure(results, outer_state);
    REQUIRE(outer_fig.Heatmap.has_value());
    CHECK(outer_fig.Heatmap->Title == "V(1) \u2014 Gain (dB) (R1=2kOhm)");
    CHECK(outer_fig.Heatmap->RowValues.size() == 2);
    CHECK(outer_fig.Heatmap->ColValues.size() == 3);
    CHECK(GUI::RenderCsv(outer_fig)
          == "C1 (F) \\ Frequency (Hz),1,10,100\n"
             "1e-09,101,102,103\n"
             "2e-09,2001,2002,2003\n");

    // FREQUENCY_INNER with outer C1 slice 1 (2nF)
    const GUI::HeatmapViewState inner_state{.Trace = 1,
                                            .Quantity = GUI::HeatmapQuantity::PHASE,
                                            .Plane = GUI::HeatmapPlane::FREQUENCY_INNER,
                                            .Slice = 1};
    const GUI::ExportFigure inner_fig = GUI::BuildACSweepHeatmapFigure(results, inner_state);
    REQUIRE(inner_fig.Heatmap.has_value());
    CHECK(inner_fig.Heatmap->Title == "I(R1) \u2014 Phase (deg) (C1=2nF)");
    CHECK(inner_fig.Heatmap->ValueUnit == "deg");
    const auto inner_svg = GUI::RenderSvg(inner_fig, {});
    REQUIRE(inner_svg.has_value());
    CHECK_THAT(*inner_svg, ContainsSubstring(">deg</text>"));
    CHECK(GUI::RenderCsv(inner_fig)
          == "R1 (Ohm) \\ Frequency (Hz),1,10,100\n"
             "1000,990,980,970\n"
             "2000,1990,1980,1970\n");

    // OUTER_INNER with frequency slice 2 (100Hz)
    const GUI::HeatmapViewState plane_state{.Trace = 0,
                                            .Quantity = GUI::HeatmapQuantity::MAGNITUDE,
                                            .Plane = GUI::HeatmapPlane::OUTER_INNER,
                                            .Slice = 2};
    const GUI::ExportFigure plane_fig = GUI::BuildACSweepHeatmapFigure(results, plane_state);
    REQUIRE(plane_fig.Heatmap.has_value());
    CHECK(plane_fig.Heatmap->Title == "V(1) \u2014 Gain (dB) (Frequency=100Hz)");
    const auto plane_svg = GUI::RenderSvg(plane_fig, {});
    REQUIRE(plane_svg.has_value());
    // 2x2 grid -> 1 + 1 + 4 + 64 = 70 <rect> elements
    CHECK(CountOccurrences(*plane_svg, "<rect ") == 70);
    CHECK(GUI::RenderCsv(plane_fig)
          == "C1 (F) \\ R1 (Ohm),1000,2000\n"
             "1e-09,3,103\n"
             "2e-09,1003,2003\n");
}

TEST_CASE("NaN cells and constant grids render cleanly in SVG and leave empty CSV fields", "[heatmap_export]") {
    GUI::ExportFigure figure;
    figure.Heatmap = GUI::ExportHeatmap{
        .Title = "Gapped heat map",
        .ColParameter = "Frequency",
        .ColUnit = "Hz",
        .ColValues = {10.0, 100.0, 1000.0},
        .RowParameter = "R1",
        .RowUnit = "Ohm",
        .RowValues = {100.0, 200.0},
        .ValueLabel = "Gain (dB)",
        .ValueUnit = "dB",
        .Cells = {5.0, std::numeric_limits<double>::quiet_NaN(), 5.0, 5.0, 5.0, 5.0},
    };

    const auto svg = GUI::RenderSvg(figure, {});
    REQUIRE(svg.has_value());
    // 5 finite cells + 2 background rects + 64 colorbar segments
    CHECK(CountOccurrences(*svg, "<rect ") == 71);
    CHECK_THAT(*svg, ContainsSubstring(">5.0</text>"));

    const std::string csv = GUI::RenderCsv(figure);
    CHECK(csv
          == "R1 (Ohm) \\ Frequency (Hz),10,100,1000\n"
             "100,5,,5\n"
             "200,5,5,5\n");
}

TEST_CASE("Invalid heat maps and unstepped results are rejected cleanly", "[heatmap_export]") {
    GUI::ResultStore empty_results;
    const GUI::HeatmapViewState state{};
    CHECK_FALSE(GUI::CanExportACSweepHeatmap(empty_results, state));
    CHECK_FALSE(GUI::BuildACSweepHeatmapFigure(empty_results, state).Heatmap.has_value());

    empty_results.SetACSweep(MakeSweep(0.0));
    CHECK_FALSE(GUI::CanExportACSweepHeatmap(empty_results, state));

    GUI::ExportFigure empty_rows;
    empty_rows.Heatmap = GUI::ExportHeatmap{.ColValues = {1.0}, .RowValues = {}, .Cells = {}};
    CHECK_FALSE(GUI::RenderSvg(empty_rows, {}).has_value());

    GUI::ExportFigure empty_cols;
    empty_cols.Heatmap = GUI::ExportHeatmap{.ColValues = {}, .RowValues = {1.0}, .Cells = {}};
    CHECK_FALSE(GUI::RenderSvg(empty_cols, {}).has_value());

    GUI::ExportFigure mismatched;
    mismatched.Heatmap = GUI::ExportHeatmap{.ColValues = {1.0, 2.0}, .RowValues = {1.0, 2.0}, .Cells = {1.0, 2.0}};
    CHECK_FALSE(GUI::RenderSvg(mismatched, {}).has_value());
}
