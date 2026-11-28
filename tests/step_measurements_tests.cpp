/**
 * @file    step_measurements_tests.cpp
 * @brief   Tests for MeasureKind extraction, default-column selection and CSV export across parameter steps.
 */

#include "results/step_measurements.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <numbers>
#include <string>
#include <vector>

namespace {

using Catch::Matchers::WithinRel;

Core::Transient MakeRCStep(const double tau) {
    Core::Transient transient;
    transient.NodeVoltages.assign(3, {});
    for (int sample = 0; sample <= 4000; ++sample) {
        const double time = sample * 5e-6;
        transient.Times.push_back(time);
        transient.NodeVoltages[0].push_back(0.0);
        transient.NodeVoltages[1].push_back(1.0);
        transient.NodeVoltages[2].push_back(1.0 - std::exp(-time / tau));
    }
    return transient;
}

Core::ACSweep MakeLowPassSweep(const double corner) {
    Core::ACSweep sweep;
    sweep.NodeMagnitudesDecibels.assign(3, {});
    sweep.NodePhasesDegrees.assign(3, {});
    for (int point = 0; point <= 80; ++point) {
        const double frequency = std::pow(10.0, 1.0 + point * 0.05);
        const double ratio = frequency / corner;
        sweep.Frequencies.push_back(frequency);
        sweep.NodeMagnitudesDecibels[0].push_back(0.0);
        sweep.NodePhasesDegrees[0].push_back(0.0);
        sweep.NodeMagnitudesDecibels[1].push_back(0.0);
        sweep.NodePhasesDegrees[1].push_back(0.0);
        sweep.NodeMagnitudesDecibels[2].push_back(-10.0 * std::log10(1.0 + ratio * ratio));
        sweep.NodePhasesDegrees[2].push_back(-std::atan(ratio) * 180.0 / std::numbers::pi);
    }
    return sweep;
}

} // namespace

TEST_CASE("Stepped transients measure rise and settling times across steps and export CSV", "[step_measurements]") {
    GUI::StepFamily<Core::Transient> steps{
        .Parameter = "C1",
        .Unit = "F",
        .Values = {100e-9, 200e-9, 400e-9},
        .Results = {MakeRCStep(0.5e-3), MakeRCStep(1.0e-3), MakeRCStep(2.0e-3)},
        .Selected = 0,
    };
    const GUI::StepMeasureTable table = GUI::MeasureTransientSteps(steps, 1);
    REQUIRE(table.StepMeasures.size() == 3);
    CHECK(GUI::ListStepMeasureNodes(table) == std::vector<int>{1, 2});

    const std::vector<std::size_t> node2_cols = GUI::ListStepTraceColumns(table, 2, {});
    std::size_t rise_col = 0;
    for (const std::size_t col : node2_cols) {
        if (table.Columns[col].Kind == GUI::MeasureKind::RISE_TIME) {
            rise_col = col;
        }
    }
    const std::vector<double> rises = GUI::CollectStepColumnSamples(table, rise_col);
    REQUIRE(rises.size() == 3);
    CHECK_THAT(rises[0], WithinRel(0.5e-3 * std::log(9.0), 5e-3));
    CHECK_THAT(rises[1], WithinRel(1.0e-3 * std::log(9.0), 5e-3));
    CHECK_THAT(rises[2], WithinRel(2.0e-3 * std::log(9.0), 5e-3));

    std::vector<std::string> labels(table.Columns.size(), "col");
    labels[rise_col] = "V(2) Rise time (s)";
    const std::string csv = GUI::WriteStepMeasuresCsv(table, labels);
    CHECK(csv.starts_with("C1 (F),"));
    CHECK(csv.find("V(2) Rise time (s)") != std::string::npos);
    CHECK(csv.find("\n1e-07,") != std::string::npos);
}

TEST_CASE("Stepped AC sweeps pick the output cutoff column that varies across steps", "[step_measurements]") {
    GUI::StepFamily<Core::ACSweep> steps{
        .Parameter = "R1",
        .Unit = "Ohm",
        .Values = {1e3, 2e3, 4e3},
        .Results = {MakeLowPassSweep(2e3), MakeLowPassSweep(1e3), MakeLowPassSweep(500.0)},
        .Selected = 0,
    };
    const GUI::StepMeasureTable table = GUI::MeasureACSweepSteps(steps);
    const std::size_t best = GUI::FindDefaultStepColumn(table, std::vector<int>{1, 2});
    CHECK(table.Columns[best].Node == 2);
    CHECK(table.Columns[best].Kind == GUI::MeasureKind::UPPER_CUTOFF);
}
