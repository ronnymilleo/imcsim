/**
 * @file    measure_labels_tests.cpp
 * @brief   Tests for how a measured quantity, and the node or the current it is measured on, is named in the pickers,
 *          tables and CSV headers of the Output window.
 */

#include "results/measure_labels.h"

#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <vector>

namespace {

/**
 * @brief   Nodes with no net labels, so each reads as its number.
 */
const GUI::Connectivity &GetUnnamedNodes() {
    static const std::vector<std::unique_ptr<GUI::UIElement>> no_elements;
    static const GUI::Connectivity connectivity(no_elements, {});
    return connectivity;
}

} // namespace

TEST_CASE("A column is named by its node or current, its quantity and the node it compares against",
          "[measure_labels]") {
    const GUI::MeasureColumn delay{.Node = 3, .Kind = GUI::MeasureKind::PROPAGATION_DELAY, .ReferenceNode = 1};
    CHECK(GUI::LabelMeasureTrace(delay, GetUnnamedNodes()) == "V(3)");
    CHECK(GUI::LabelMeasureKind(delay, GetUnnamedNodes()) == "Propagation delay (vs V(1))");
    CHECK(GUI::LabelMeasureColumn(delay, GetUnnamedNodes()) == "V(3) vs V(1) Propagation delay");
    CHECK(GUI::LabelMeasureHeader(delay, GetUnnamedNodes()) == "V(3) vs V(1) Propagation delay (s)");

    const GUI::MeasureColumn current{.Kind = GUI::MeasureKind::SLEW_RATE, .Current = "R1"};
    CHECK(GUI::LabelMeasureColumn(current, GetUnnamedNodes()) == "I(R1) Slew rate");
    CHECK(GUI::LabelMeasureHeader(current, GetUnnamedNodes()) == "I(R1) Slew rate (A/s)");
    // A ratio has no unit to add
    const GUI::MeasureColumn ratio{.Node = 2, .Kind = GUI::MeasureKind::TRACE_RATIO, .ReferenceNode = 1};
    CHECK(GUI::LabelMeasureHeader(ratio, GetUnnamedNodes()) == "V(2) vs V(1) Amplitude ratio");
}
