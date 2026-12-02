/**
 * @file    load_pull_contours_tests.cpp
 * @brief   Tests of the contours of a load-pull: they follow the loads that give their level, close around the peak,
 *          break where a load is missing, and the optimum is the best load.
 */

#include "results/load_pull_contours.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <complex>
#include <cstddef>
#include <optional>
#include <vector>

namespace {

using Catch::Matchers::WithinAbs;
using Complex = std::complex<double>;

constexpr int SIDE = 21;
constexpr double RADIUS = 0.9;
constexpr double PEAK_DBM = 30.0;
/// How fast the output power falls away from the peak load, in decibels per square unit of reflection.
constexpr double FALL_DECIBELS = 20.0;
/// The peak load, on a point of the grid: column 12 and row 9 of 21 across a radius of 0.9.
constexpr Complex PEAK_LOAD{0.18, -0.09};

Complex ReflectionAt(const int row, const int column) {
    const double spacing = 2.0 * RADIUS / (SIDE - 1);
    return {-RADIUS + spacing * column, -RADIUS + spacing * row};
}

/**
 * @brief   A load-pull whose output power is a paraboloid around the peak load, so its contours are circles, and whose
 *          efficiency, when asked for, is 60 % at the peak load and falls the same way.
 */
Core::LoadPull MakeParaboloid(const bool has_efficiency) {
    Core::LoadPull result{.FundamentalFrequency = 1e9,
                          .InputPowerDbm = 10.0,
                          .InputReferenceOhms = 50.0,
                          .OutputReferenceOhms = 50.0,
                          .GridCenter = {0.0, 0.0},
                          .GridRadius = RADIUS,
                          .PointsPerSide = SIDE};
    for (int row = 0; row < SIDE; ++row) {
        for (int column = 0; column < SIDE; ++column) {
            const Complex reflection = ReflectionAt(row, column);
            if (std::abs(reflection) > RADIUS + 1e-12) {
                continue;
            }
            const double fall = FALL_DECIBELS * std::norm(reflection - PEAK_LOAD);
            Core::LoadPullPoint point{.Row = row,
                                      .Column = column,
                                      .LoadReflection = reflection,
                                      .LoadImpedance = 50.0 * (1.0 + reflection) / (1.0 - reflection),
                                      .OutputPowerDbm = PEAK_DBM - fall,
                                      .GainDecibels = PEAK_DBM - fall - 10.0};
            if (has_efficiency) {
                point.PowerAddedEfficiencyPercent = 60.0 - 10.0 * fall;
            }
            result.Points.push_back(point);
        }
    }
    result.LoadCount = static_cast<int>(result.Points.size());
    return result;
}

} // namespace

TEST_CASE("The output power contours of a load-pull are closed rings around the peak load at their level",
          "[load_pull_contours]") {
    const Core::LoadPull result = MakeParaboloid(false);
    const std::vector<GUI::LoadPullContour> contours =
        GUI::ComputeLoadPullContours(result, GUI::LoadPullQuantity::OUTPUT_POWER);
    REQUIRE(contours.size() == GUI::OUTPUT_POWER_CONTOUR_STEPS_DECIBELS.size());
    for (std::size_t index = 0; index < contours.size(); ++index) {
        const GUI::LoadPullContour &contour = contours[index];
        const double step = GUI::OUTPUT_POWER_CONTOUR_STEPS_DECIBELS[index];
        CHECK(contour.StepBelowPeak == step);
        CHECK_THAT(contour.Level, WithinAbs(PEAK_DBM - step, 1e-12));
        REQUIRE(contour.Pieces.size() == 1);
        const std::vector<Complex> &ring = contour.Pieces.front();
        CHECK(ring.size() > 8);
        // The ring closes on itself, and every point of it lies on the circle of the level, within what a straight
        // line between two loads of the grid makes of a paraboloid
        CHECK(std::abs(ring.front() - ring.back()) < 1e-12);
        for (const Complex point : ring) {
            CHECK_THAT(std::abs(point - PEAK_LOAD), WithinAbs(std::sqrt(step / FALL_DECIBELS), 0.01));
        }
    }
}

TEST_CASE("A load-pull contour breaks open where a load is missing", "[load_pull_contours]") {
    Core::LoadPull result = MakeParaboloid(false);
    // The load two steps to the right of the peak lies inside the 1 dB ring, next to it
    std::erase_if(result.Points, [](const Core::LoadPullPoint &point) { return point.Row == 9 && point.Column == 14; });
    const auto pieces = GUI::TraceLoadPullContour(result, GUI::LoadPullQuantity::OUTPUT_POWER, PEAK_DBM - 1.0);
    REQUIRE(pieces.size() == 1);
    CHECK(std::abs(pieces.front().front() - pieces.front().back()) > 0.05);
}

TEST_CASE("A saddle cell of a load-pull grid gives two pieces of contour", "[load_pull_contours]") {
    // The corners on one diagonal are above the level and those on the other below it
    Core::LoadPull result{.PointsPerSide = 2};
    const auto add = [&result](const int row, const int column, const double power_dbm) {
        result.Points.push_back(
            {.Row = row, .Column = column, .LoadReflection = {0.1 * column, 0.1 * row}, .OutputPowerDbm = power_dbm});
    };
    add(0, 0, 1.0);
    add(0, 1, -1.0);
    add(1, 0, -2.0);
    add(1, 1, 2.0);
    const auto pieces = GUI::TraceLoadPullContour(result, GUI::LoadPullQuantity::OUTPUT_POWER, 0.0);
    REQUIRE(pieces.size() == 2);
    CHECK(pieces[0].size() == 2);
    CHECK(pieces[1].size() == 2);
}

TEST_CASE("The optimum loads of a load-pull are those with the most output power and the most efficiency",
          "[load_pull_contours]") {
    const Core::LoadPull result = MakeParaboloid(true);
    const std::optional<std::size_t> power_optimum =
        GUI::FindLoadPullOptimum(result, GUI::LoadPullQuantity::OUTPUT_POWER);
    REQUIRE(power_optimum.has_value());
    CHECK(std::abs(result.Points[*power_optimum].LoadReflection - PEAK_LOAD) < 1e-12);
    const std::optional<std::size_t> efficiency_optimum =
        GUI::FindLoadPullOptimum(result, GUI::LoadPullQuantity::EFFICIENCY);
    REQUIRE(efficiency_optimum.has_value());
    CHECK(*efficiency_optimum == *power_optimum);
    // The efficiency falls ten times as fast, so its 5 point ring is the size of the 0.5 dB ring of the power
    const std::vector<GUI::LoadPullContour> rings =
        GUI::ComputeLoadPullContours(result, GUI::LoadPullQuantity::EFFICIENCY);
    REQUIRE_FALSE(rings.empty());
    CHECK(rings.front().Quantity == GUI::LoadPullQuantity::EFFICIENCY);
    CHECK_THAT(std::abs(rings.front().Pieces.front().front() - PEAK_LOAD),
               WithinAbs(std::sqrt(0.5 / FALL_DECIBELS), 0.01));

    // Without a supply there is no efficiency, so no ring and no optimum of it
    const Core::LoadPull passive = MakeParaboloid(false);
    CHECK(GUI::ComputeLoadPullContours(passive, GUI::LoadPullQuantity::EFFICIENCY).empty());
    CHECK_FALSE(GUI::FindLoadPullOptimum(passive, GUI::LoadPullQuantity::EFFICIENCY).has_value());
    CHECK_FALSE(GUI::FindLoadPullOptimum(Core::LoadPull{}, GUI::LoadPullQuantity::OUTPUT_POWER).has_value());
}
