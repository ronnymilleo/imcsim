/**
 * @file    reading_definition_tests.cpp
 * @brief   Tests for the quantities measured on a node voltage or a current, and a reading of one as the schematic
 *          keeps it.
 */

#include "schematic/reading_definition.h"

#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <string_view>
#include <vector>

TEST_CASE("Every quantity has a name and a file key that reads back as the same quantity", "[reading_definition]") {
    for (int index = 0; index <= static_cast<int>(GUI::MeasureKind::DC_CURRENT); ++index) {
        const auto kind = static_cast<GUI::MeasureKind>(index);
        CHECK_FALSE(std::string_view(GUI::GetMeasureName(kind)).empty());
        CHECK(GUI::ParseMeasureKey(GUI::GetMeasureKey(kind)) == kind);
    }
    CHECK_FALSE(GUI::ParseMeasureKey("jitter").has_value());
}

TEST_CASE("Only the delay and the amplitude ratio compare against a reference node", "[reading_definition]") {
    std::vector<GUI::MeasureKind> compared;
    for (int index = 0; index <= static_cast<int>(GUI::MeasureKind::DC_CURRENT); ++index) {
        const auto kind = static_cast<GUI::MeasureKind>(index);
        if (GUI::IsComparedMeasure(kind)) {
            compared.push_back(kind);
        }
    }
    CHECK(compared == std::vector{GUI::MeasureKind::PROPAGATION_DELAY, GUI::MeasureKind::TRACE_RATIO});
}
