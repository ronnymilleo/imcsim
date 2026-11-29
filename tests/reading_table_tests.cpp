/**
 * @file    reading_table_tests.cpp
 * @brief   Tests for what the Measurements tab reads: its readings evaluated on the last results, the choices offered
 *          for a new reading, and the table of the readings.
 */

#include "results/reading_table.h"

#include "test_printers.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

namespace {

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

/// Samples of the synthetic transient, 1 µs apart, over 10 ms.
constexpr int TRANSIENT_SAMPLES = 10'000;
constexpr double TIME_STEP = 1e-6;
/// How long each step of the synthetic transient takes to rise from 0 V to 1 V.
constexpr double STEP_RISE = 1e-4;

/**
 * @brief   A step from 0 V to 1 V that starts at `start` and rises linearly over STEP_RISE.
 */
double StepAt(const double time, const double start) {
    return std::clamp((time - start) / STEP_RISE, 0.0, 1.0);
}

/**
 * @brief   Three nodes that step from 0 V to 1 V at 1 ms, 3 ms and 6 ms, and a current of 1 mA through R1.
 */
Core::Transient MakeSteps() {
    Core::Transient transient;
    transient.NodeVoltages.assign(4, {});
    transient.Currents.push_back({.Name = "R1", .Values = {}});
    for (int sample = 0; sample <= TRANSIENT_SAMPLES; ++sample) {
        const double time = sample * TIME_STEP;
        transient.Times.push_back(time);
        transient.NodeVoltages[0].push_back(0.0);
        transient.NodeVoltages[1].push_back(StepAt(time, 1e-3));
        transient.NodeVoltages[2].push_back(StepAt(time, 3e-3));
        transient.NodeVoltages[3].push_back(StepAt(time, 6e-3));
        transient.Currents[0].Values.push_back(1e-3);
    }
    return transient;
}

/**
 * @brief   Node 1 flat at 0 dB and node 2 a first-order low pass with its corner at 1 kHz, from 10 Hz to 1 MHz.
 */
Core::ACSweep MakeLowPass() {
    constexpr double CORNER = 1e3;
    Core::ACSweep sweep;
    sweep.NodeMagnitudesDecibels.assign(3, {});
    sweep.NodePhasesDegrees.assign(3, {});
    for (int point = 0; point <= 100; ++point) {
        const double frequency = std::pow(10.0, 1.0 + point * 0.05);
        const double ratio = frequency / CORNER;
        sweep.Frequencies.push_back(frequency);
        for (std::size_t node = 0; node < 2; ++node) {
            sweep.NodeMagnitudesDecibels[node].push_back(0.0);
            sweep.NodePhasesDegrees[node].push_back(0.0);
        }
        sweep.NodeMagnitudesDecibels[2].push_back(-10.0 * std::log10(1.0 + ratio * ratio));
        sweep.NodePhasesDegrees[2].push_back(-std::atan(ratio) * 180.0 / std::numbers::pi);
    }
    return sweep;
}

/**
 * @brief   Nodes with no net labels, so each reads as its number.
 */
const GUI::Connectivity &GetUnnamedNodes() {
    static const std::vector<std::unique_ptr<GUI::UIElement>> no_elements;
    static const GUI::Connectivity connectivity(no_elements, {});
    return connectivity;
}

/**
 * @brief   The value cell of each row of a table of readings.
 */
std::vector<GUI::ResultCell> GetValues(const GUI::ResultTable &table) {
    std::vector<GUI::ResultCell> values;
    for (const std::vector<GUI::ResultCell> &row : table.Rows) {
        values.push_back(row.at(2));
    }
    return values;
}

} // namespace

TEST_CASE("A reading takes its value from the analysis that measures it, in SI units", "[reading_table]") {
    const Core::Transient transient = MakeSteps();
    const Core::ACSweep sweep = MakeLowPass();
    const GUI::ReadingSources sources{.Transient = &transient, .ACSweep = &sweep};
    const std::vector<GUI::MeasureColumn> readings = {
        {.Node = 3, .Kind = GUI::MeasureKind::MAXIMUM},
        {.Kind = GUI::MeasureKind::MEAN, .Current = "R1"},
        {.Node = 2, .Kind = GUI::MeasureKind::UPPER_CUTOFF},
    };

    const GUI::ResultTable table =
        GUI::TabulateReadings(readings, GUI::MeasureReadingSources(sources, readings), GetUnnamedNodes());

    CHECK(table.Columns == std::vector<std::string>{"Target", "Measure", "Value", "Unit"});
    REQUIRE(table.Rows.size() == 3);
    CHECK(table.Rows[0][0].Text == "V(3)");
    CHECK(table.Rows[0][1].Text == "Maximum");
    CHECK(table.Rows[0][3].Text == "V");
    CHECK(table.Rows[1][0].Text == "I(R1)");
    // A current reads in amperes, though the quantity is read in volts on a node
    CHECK(table.Rows[1][3].Text == "A");
    const std::vector<GUI::ResultCell> values = GetValues(table);
    REQUIRE(values[0].Value.has_value());
    CHECK_THAT(*values[0].Value, WithinAbs(1.0, 1e-9));
    REQUIRE(values[1].Value.has_value());
    CHECK_THAT(*values[1].Value, WithinRel(1e-3, 1e-6));
    REQUIRE(values[2].Value.has_value());
    CHECK_THAT(*values[2].Value, WithinRel(1e3, 2e-2));
    CHECK(table.Rows[2][3].Text == "Hz");
}

TEST_CASE("A reading the trace does not have reads a dash, and one no result measures reads no result",
          "[reading_table]") {
    const Core::ACSweep sweep = MakeLowPass();
    const GUI::ReadingSources sources{.ACSweep = &sweep};
    const std::vector<GUI::MeasureColumn> readings = {
        // A low pass never falls 3 dB at the low end
        {.Node = 2, .Kind = GUI::MeasureKind::LOWER_CUTOFF},
        // A rise time needs a transient, which has no result
        {.Node = 2, .Kind = GUI::MeasureKind::RISE_TIME},
        {.Kind = GUI::MeasureKind::DC_CURRENT, .Current = "R1"},
    };

    const GUI::ResultTable table =
        GUI::TabulateReadings(readings, GUI::MeasureReadingSources(sources, readings), GetUnnamedNodes());

    CHECK(GetValues(table)
          == std::vector<GUI::ResultCell>{GUI::MakeTextCell("-"),
                                          GUI::MakeTextCell("no result"),
                                          GUI::MakeTextCell("no result")});
}

TEST_CASE("A delay compares its node against the reference node the reading names", "[reading_table]") {
    const Core::Transient transient = MakeSteps();
    const GUI::ReadingSources sources{.Transient = &transient};
    const std::vector<GUI::MeasureColumn> readings = {
        {.Node = 2, .Kind = GUI::MeasureKind::PROPAGATION_DELAY, .ReferenceNode = 1},
        // Node 2 is no reference of the transient measured alone, so it is measured for this reading
        {.Node = 3, .Kind = GUI::MeasureKind::PROPAGATION_DELAY, .ReferenceNode = 2},
    };

    const GUI::ResultTable table =
        GUI::TabulateReadings(readings, GUI::MeasureReadingSources(sources, readings), GetUnnamedNodes());

    REQUIRE(table.Rows.size() == 2);
    CHECK(table.Rows[1][1].Text == "Propagation delay (vs V(2))");
    const std::vector<GUI::ResultCell> values = GetValues(table);
    REQUIRE(values[0].Value.has_value());
    CHECK_THAT(*values[0].Value, WithinRel(2e-3, 1e-2));
    REQUIRE(values[1].Value.has_value());
    CHECK_THAT(*values[1].Value, WithinRel(3e-3, 1e-2));
}

TEST_CASE("A quantity two analyses measure is read in the transient first", "[reading_table]") {
    const Core::Transient transient = MakeSteps();
    Core::DCSweep dc_sweep;
    dc_sweep.SweptValues = {0.0, 1.0};
    dc_sweep.Curves.push_back({});
    dc_sweep.Curves.front().NodeVoltages = {{0.0, 0.0}, {5.0, 5.0}};
    const std::vector<GUI::MeasureColumn> readings = {{.Node = 1, .Kind = GUI::MeasureKind::MAXIMUM}};

    const GUI::Measurement both = GUI::MeasureReadingSources({.Transient = &transient, .DCSweep = &dc_sweep}, readings);
    const GUI::Measurement swept = GUI::MeasureReadingSources({.DCSweep = &dc_sweep}, readings);

    CHECK(GetValues(GUI::TabulateReadings(readings, both, GetUnnamedNodes()))[0].Value == 1.0);
    CHECK(GetValues(GUI::TabulateReadings(readings, swept, GetUnnamedNodes()))[0].Value == 5.0);
}

TEST_CASE("The tab has a result once it has a reading and some analysis it reads has a result", "[reading_table]") {
    const Core::OperatingPoint operating_point;
    const std::vector<GUI::MeasureColumn> readings = {{.Node = 1, .Kind = GUI::MeasureKind::DC_VOLTAGE}};

    CHECK(GUI::CanShowReadings(readings, {.OperatingPoint = &operating_point}));
    CHECK_FALSE(GUI::CanShowReadings(readings, {}));
    CHECK_FALSE(GUI::CanShowReadings({}, {.OperatingPoint = &operating_point}));
}

TEST_CASE("The pickers offer the nodes, then the currents, and the quantities measured on each", "[reading_table]") {
    const Core::Transient transient = MakeSteps();
    const GUI::Measurement measured = GUI::MeasureReadingSources({.Transient = &transient}, {});

    const std::vector<GUI::MeasurementTarget> targets = GUI::ListReadingTargets(measured);
    CHECK(targets
          == std::vector<GUI::MeasurementTarget>{{.Node = 1, .Current = ""},
                                                 {.Node = 2, .Current = ""},
                                                 {.Node = 3, .Current = ""},
                                                 {.Node = std::nullopt, .Current = "R1"}});
    // Node 1 is the reference of the transient measured alone, yet it can be compared against the others
    const std::vector<GUI::MeasureKind> node_kinds = GUI::ListReadingKinds(measured, targets[0]);
    CHECK(std::ranges::contains(node_kinds, GUI::MeasureKind::RISE_TIME));
    CHECK(std::ranges::contains(node_kinds, GUI::MeasureKind::PROPAGATION_DELAY));
    const std::vector<GUI::MeasureKind> current_kinds = GUI::ListReadingKinds(measured, targets[3]);
    CHECK(std::ranges::contains(current_kinds, GUI::MeasureKind::RMS));
    CHECK_FALSE(std::ranges::contains(current_kinds, GUI::MeasureKind::PROPAGATION_DELAY));
    CHECK(GUI::ListReferenceNodes(measured, 2) == std::vector<int>{1, 3});
}

TEST_CASE("A reading being picked falls back to the first choice the results offer", "[reading_table]") {
    const Core::ACSweep sweep = MakeLowPass();
    const GUI::Measurement measured = GUI::MeasureReadingSources({.ACSweep = &sweep}, {});

    // The AC sweep measures no rise time, and has no node 7
    const std::optional<GUI::MeasureColumn> fitted =
        GUI::FitReadingDraft(measured, {.Node = 7, .Kind = GUI::MeasureKind::RISE_TIME});
    REQUIRE(fitted.has_value());
    CHECK(*fitted == GUI::MeasureColumn{.Node = 1, .Kind = GUI::MeasureKind::UPPER_CUTOFF});

    const GUI::MeasureColumn kept{.Node = 2, .Kind = GUI::MeasureKind::PHASE_MARGIN};
    CHECK(GUI::FitReadingDraft(measured, kept) == kept);
    CHECK_FALSE(GUI::FitReadingDraft({}, kept).has_value());
}
