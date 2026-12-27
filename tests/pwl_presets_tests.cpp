/**
 * @file    pwl_presets_tests.cpp
 * @brief   Tests for built-in piecewise linear (PWL) test signal presets.
 */

#include "circuit/components/source.h"
#include "circuit/components/voltage_source.h"
#include "circuit/pwl_presets.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <limits>
#include <set>
#include <vector>

TEST_CASE("The PWL preset catalog lists guitar chord, guitar note, and log chirp", "[pwl_presets]") {
    const auto presets = Core::GetPwlPresets();
    REQUIRE(presets.size() == 3);

    std::set<Core::PwlPresetKind> kinds;
    for (const Core::PwlPresetInfo &preset : presets) {
        CHECK_FALSE(preset.Name.empty());
        CHECK_FALSE(preset.Description.empty());
        CHECK(preset.DurationSeconds > 0.0);
        kinds.insert(preset.Kind);
    }
    CHECK(kinds
          == std::set<Core::PwlPresetKind>{Core::PwlPresetKind::GUITAR_CHORD,
                                           Core::PwlPresetKind::GUITAR_NOTE,
                                           Core::PwlPresetKind::LOG_CHIRP});
}

TEST_CASE("Every PWL preset produces strictly increasing finite points scaled to the peak amplitude", "[pwl_presets]") {
    const Core::VoltageSource validator;
    for (const Core::PwlPresetInfo &preset : Core::GetPwlPresets()) {
        CAPTURE(preset.Name);
        for (const double peak : {0.25, 1.0, 3.3}) {
            CAPTURE(peak);
            const auto points = Core::GeneratePwlPreset(preset.Kind, peak);
            REQUIRE(points.has_value());
            REQUIRE(points->size() >= 700);

            CHECK(points->front().Time == 0.0);
            CHECK(points->front().Value == 0.0);
            CHECK(points->back().Time < preset.DurationSeconds + 1e-3);
            CHECK(points->back().Time > preset.DurationSeconds - 1e-3);

            double max_abs = 0.0;
            for (std::size_t index = 0; index < points->size(); ++index) {
                const Core::PWLPoint &point = (*points)[index];
                REQUIRE(std::isfinite(point.Time));
                REQUIRE(std::isfinite(point.Value));
                CHECK(point.Time >= 0.0);
                if (index > 0) {
                    CHECK(point.Time > (*points)[index - 1].Time);
                }
                CHECK(std::abs(point.Value) <= peak + 1e-12);
                max_abs = std::max(max_abs, std::abs(point.Value));
            }
            CHECK_THAT(max_abs, Catch::Matchers::WithinRel(peak, 1e-9));
            CHECK(validator.IsValidPWL({.Points = *points}));
        }
    }
}

TEST_CASE("Invalid peak amplitudes are rejected when generating a PWL preset", "[pwl_presets]") {
    const auto &presets = Core::GetPwlPresets();
    REQUIRE_FALSE(presets.empty());
    for (const double invalid_peak : {0.0,
                                      -0.5,
                                      std::numeric_limits<double>::quiet_NaN(),
                                      std::numeric_limits<double>::infinity(),
                                      -std::numeric_limits<double>::infinity()}) {
        CAPTURE(invalid_peak);
        const auto result = Core::GeneratePwlPreset(presets.front().Kind, invalid_peak);
        REQUIRE_FALSE(result.has_value());
        CHECK_FALSE(result.error().empty());
    }
}
