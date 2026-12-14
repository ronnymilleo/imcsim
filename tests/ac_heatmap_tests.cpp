/**
 * @file    ac_heatmap_tests.cpp
 * @brief   Tests for the heat map grids of a stepped AC run: the traces they can color, the orientation of the cells
 *          and the plane a two-dimensional grid slices.
 */

#include "results/ac_heatmap.h"

#include "test_printers.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace {

/**
 * @brief   A sweep with one node and one current, whose values encode their origin so a cell can be traced back.
 */
Core::ACSweep MakeSweep(const double base) {
    Core::ACSweep sweep;
    sweep.Frequencies = {1.0, 10.0, 100.0};
    sweep.NodeMagnitudesDecibels = {{}, {base + 1.0, base + 2.0, base + 3.0}};
    sweep.NodePhasesDegrees = {{}, {base - 1.0, base - 2.0, base - 3.0}};
    sweep.CurrentMagnitudesDecibels = {{.Name = "I(R1)", .Values = {base + 10.0, base + 20.0, base + 30.0}}};
    sweep.CurrentPhasesDegrees = {{.Name = "I(R1)", .Values = {base - 10.0, base - 20.0, base - 30.0}}};
    return sweep;
}

GUI::StepFamily<Core::ACSweep> MakeFamily() {
    return {.Parameter = "R1",
            .Unit = "Ohm",
            .Values = {1e3, 2e3},
            .Results = {MakeSweep(0.0), MakeSweep(100.0)},
            .Selected = 0};
}

GUI::StepFamily2D<Core::ACSweep> MakeGrid() {
    GUI::StepFamily<Core::ACSweep> first = MakeFamily();
    GUI::StepFamily<Core::ACSweep> second = MakeFamily();
    second.Results = {MakeSweep(1000.0), MakeSweep(2000.0)};
    return {.Parameter = "C1", .Unit = "F", .Values = {1e-9, 2e-9}, .Families = {first, second}, .Selected = 0};
}

} // namespace

TEST_CASE("The heat map lists the node voltages and currents a sweep holds", "[ac_heatmap]") {
    const Core::ACSweep sweep = MakeSweep(0.0);
    const std::vector<GUI::HeatmapTrace> traces = GUI::ListHeatmapTraces(sweep);
    REQUIRE(traces.size() == 2);
    CHECK(traces[0].Name == "V(1)");
    CHECK(traces[0].Node == 1);
    CHECK(traces[1].Name == "I(R1)");
    CHECK(traces[1].Node == -1);
}

TEST_CASE("A one-dimensional step lays a row per step and a column per frequency", "[ac_heatmap]") {
    const GUI::StepFamily<Core::ACSweep> family = MakeFamily();
    const GUI::HeatmapGrid heatmap =
        GUI::MakeStepHeatmap(family, {.Name = "V(1)", .Node = 1}, GUI::HeatmapQuantity::MAGNITUDE);
    CHECK(heatmap.RowParameter == "R1");
    CHECK(heatmap.RowUnit == "Ohm");
    CHECK(heatmap.RowValues == std::vector<double>{1e3, 2e3});
    CHECK(heatmap.ColParameter == "Frequency");
    CHECK(heatmap.ColValues == std::vector<double>{1.0, 10.0, 100.0});
    REQUIRE(heatmap.Cells.size() == 6);
    // Row-major: the first row is the first step, the second row the second step
    CHECK(heatmap.Cells[0] == 1.0);
    CHECK(heatmap.Cells[2] == 3.0);
    CHECK(heatmap.Cells[3] == 101.0);
    CHECK(heatmap.Cells[5] == 103.0);

    const GUI::HeatmapGrid phase =
        GUI::MakeStepHeatmap(family, {.Name = "I(R1)", .Node = -1}, GUI::HeatmapQuantity::PHASE);
    REQUIRE(phase.Cells.size() == 6);
    CHECK(phase.Cells[0] == -10.0);
    CHECK(phase.Cells[4] == 80.0);
}

TEST_CASE("A trace the sweep does not hold leaves NaN cells", "[ac_heatmap]") {
    const GUI::StepFamily<Core::ACSweep> family = MakeFamily();
    const GUI::HeatmapGrid heatmap =
        GUI::MakeStepHeatmap(family, {.Name = "V(9)", .Node = 9}, GUI::HeatmapQuantity::MAGNITUDE);
    REQUIRE(heatmap.Cells.size() == 6);
    CHECK(std::isnan(heatmap.Cells[0]));
}

TEST_CASE("A grid heat map slices the third dimension of the plane asked for", "[ac_heatmap]") {
    const GUI::StepFamily2D<Core::ACSweep> grid = MakeGrid();
    const GUI::HeatmapTrace trace{.Name = "V(1)", .Node = 1};

    // Frequency x outer at the second inner value: rows are the outer values, cells read the inner slice
    const GUI::HeatmapGrid outer =
        GUI::MakeGridHeatmap(grid, trace, GUI::HeatmapQuantity::MAGNITUDE, GUI::HeatmapPlane::FREQUENCY_OUTER, 1);
    CHECK(outer.RowParameter == "C1");
    CHECK(outer.RowValues == std::vector<double>{1e-9, 2e-9});
    REQUIRE(outer.Cells.size() == 6);
    CHECK(outer.Cells[0] == 101.0);
    CHECK(outer.Cells[3] == 2001.0);

    // Frequency x inner at the second outer value: rows are the inner values of that family
    const GUI::HeatmapGrid inner =
        GUI::MakeGridHeatmap(grid, trace, GUI::HeatmapQuantity::MAGNITUDE, GUI::HeatmapPlane::FREQUENCY_INNER, 1);
    CHECK(inner.RowParameter == "R1");
    REQUIRE(inner.Cells.size() == 6);
    CHECK(inner.Cells[0] == 1001.0);
    CHECK(inner.Cells[3] == 2001.0);

    // Outer x inner at the third frequency: a row per outer value, a column per inner value
    const GUI::HeatmapGrid plane =
        GUI::MakeGridHeatmap(grid, trace, GUI::HeatmapQuantity::MAGNITUDE, GUI::HeatmapPlane::OUTER_INNER, 2);
    CHECK(plane.RowParameter == "C1");
    CHECK(plane.ColParameter == "R1");
    CHECK(plane.ColValues == std::vector<double>{1e3, 2e3});
    REQUIRE(plane.Cells.size() == 4);
    CHECK(plane.Cells[0] == 3.0);
    CHECK(plane.Cells[1] == 103.0);
    CHECK(plane.Cells[2] == 1003.0);
    CHECK(plane.Cells[3] == 2003.0);

    // A slice past the end clamps to the last value the grid holds
    const GUI::HeatmapGrid clamped =
        GUI::MakeGridHeatmap(grid, trace, GUI::HeatmapQuantity::MAGNITUDE, GUI::HeatmapPlane::FREQUENCY_INNER, 9);
    REQUIRE(clamped.Cells.size() == 6);
    CHECK(clamped.Cells[0] == 1001.0);
}
