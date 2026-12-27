/**
 * @file    trace_decimation_tests.cpp
 * @brief   Tests for pixel-aligned min-max envelope decimation of monotonic waveform traces.
 */

#include "plots/trace_decimation.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace {

constexpr double QUIET_NAN = std::numeric_limits<double>::quiet_NaN();

std::vector<double> LinearSeries(const std::size_t count, const double start = 0.0, const double step = 1.0) {
    std::vector<double> values;
    values.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        values.push_back(start + static_cast<double>(index) * step);
    }
    return values;
}

} // namespace

TEST_CASE("Empty, mismatched and out-of-range inputs produce an empty trace", "[trace_decimation]") {
    CHECK(GUI::DecimateMinMax({}, {}, 0.0, 10.0, 100).Xs.empty());

    // Mismatched lengths use the shorter span
    const std::vector<double> xs = {0.0, 1.0, 2.0, 3.0};
    const std::vector<double> short_ys = {10.0, 20.0};
    const GUI::DecimatedTrace clamped = GUI::DecimateMinMax(xs, short_ys, 0.0, 10.0, 100);
    CHECK(clamped.Xs == std::vector<double>{0.0, 1.0});
    CHECK(clamped.Ys == std::vector<double>{10.0, 20.0});

    // Non-finite or reversed visible bounds return empty
    CHECK(GUI::DecimateMinMax(xs, xs, QUIET_NAN, 2.0, 100).Xs.empty());
    CHECK(GUI::DecimateMinMax(xs, xs, 0.0, std::numeric_limits<double>::infinity(), 100).Xs.empty());
    CHECK(GUI::DecimateMinMax(xs, xs, 3.0, 1.0, 100).Xs.empty());

    // Traces wholly to the left or right of the visible range return empty
    CHECK(GUI::DecimateMinMax(xs, xs, 5.0, 8.0, 100).Xs.empty());
    CHECK(GUI::DecimateMinMax(xs, xs, -5.0, -1.0, 100).Xs.empty());
}

TEST_CASE("Zooming in returns the exact raw visible samples with one neighbor past each edge", "[trace_decimation]") {
    const std::vector<double> xs = LinearSeries(100);
    const std::vector<double> ys = LinearSeries(100, 0.0, 2.0);

    // Points 20..25 are strictly inside [20.0, 25.0], so neighbors 19 and 26 are kept for plot-border continuity
    const GUI::DecimatedTrace zoomed = GUI::DecimateMinMax(xs, ys, 20.0, 25.0, 20);
    REQUIRE(zoomed.Xs.size() == 8);
    CHECK(zoomed.Xs.front() == 19.0);
    CHECK(zoomed.Xs.back() == 26.0);
    for (std::size_t index = 0; index < zoomed.Xs.size(); ++index) {
        CHECK(zoomed.Ys[index] == 2.0 * zoomed.Xs[index]);
    }

    // At the exact threshold (visible count == 2 * pixel_width), raw samples pass through untouched
    const GUI::DecimatedTrace at_limit = GUI::DecimateMinMax(xs, ys, 10.0, 17.0, 5);
    REQUIRE(at_limit.Xs.size() == 10);
    CHECK(at_limit.Xs.front() == 9.0);
    CHECK(at_limit.Xs.back() == 18.0);

    // A non-positive pixel width disables decimation and returns raw visible points
    const GUI::DecimatedTrace no_width = GUI::DecimateMinMax(xs, ys, 10.0, 12.0, 0);
    CHECK(no_width.Xs == std::vector<double>{9.0, 10.0, 11.0, 12.0, 13.0});
    const GUI::DecimatedTrace negative_width = GUI::DecimateMinMax(xs, ys, 10.0, 12.0, -50);
    CHECK(negative_width.Xs == std::vector<double>{9.0, 10.0, 11.0, 12.0, 13.0});
}

TEST_CASE("Boundary neighbors keep lines crossing the plot even with zero samples inside the range",
          "[trace_decimation]") {
    const std::vector<double> xs = {0.0, 10.0};
    const std::vector<double> ys = {1.0, -1.0};

    const GUI::DecimatedTrace spanning = GUI::DecimateMinMax(xs, ys, 2.0, 8.0, 100);
    CHECK(spanning.Xs == std::vector<double>{0.0, 10.0});
    CHECK(spanning.Ys == std::vector<double>{1.0, -1.0});

    // When the visible range already starts at or before the first sample, there is no extra left neighbor
    const std::vector<double> short_xs = {0.0, 1.0, 2.0, 3.0};
    const GUI::DecimatedTrace left_edge = GUI::DecimateMinMax(short_xs, short_xs, -2.0, 1.0, 10);
    CHECK(left_edge.Xs == std::vector<double>{0.0, 1.0, 2.0});

    // A zero-width visible span returns matching samples plus available edge neighbors without dividing by zero
    const GUI::DecimatedTrace zero_span = GUI::DecimateMinMax(short_xs, short_xs, 2.0, 2.0, 1);
    CHECK(zero_span.Xs == std::vector<double>{1.0, 2.0, 3.0});
}

TEST_CASE("Min-max bucketing preserves narrow positive and negative spikes in original time order",
          "[trace_decimation]") {
    const std::vector<double> xs = LinearSeries(20);
    std::vector<double> ys(20, 0.0);
    // In bucket 0 ([0, 10)), the positive spike comes before the negative dip
    ys[3] = 12.5;
    ys[7] = -9.5;
    // In bucket 1 ([10, 20]), the negative dip comes before the positive spike
    ys[12] = -4.0;
    ys[18] = 7.0;

    const GUI::DecimatedTrace decimated = GUI::DecimateMinMax(xs, ys, 0.0, 20.0, 2);
    CHECK(decimated.Xs == std::vector<double>{3.0, 7.0, 12.0, 18.0});
    CHECK(decimated.Ys == std::vector<double>{12.5, -9.5, -4.0, 7.0});

    // Flat buckets emit one point rather than duplicating the identical min and max sample
    const std::vector<double> flat_ys(20, 5.0);
    const GUI::DecimatedTrace flat = GUI::DecimateMinMax(xs, flat_ys, 0.0, 20.0, 2);
    CHECK(flat.Xs == std::vector<double>{0.0, 10.0});
    CHECK(flat.Ys == std::vector<double>{5.0, 5.0});
}

TEST_CASE("Decimation bounds output size and keeps outer neighbors and global extrema on large traces",
          "[trace_decimation]") {
    constexpr std::size_t POINT_COUNT = 200'000;
    constexpr int PIXEL_WIDTH = 200;
    const std::vector<double> xs = LinearSeries(POINT_COUNT);
    std::vector<double> ys(POINT_COUNT, 0.0);
    ys[50'001] = 123.0;
    ys[120'555] = -456.0;

    const GUI::DecimatedTrace decimated = GUI::DecimateMinMax(xs, ys, 10'000.0, 190'000.0, PIXEL_WIDTH);
    CHECK(decimated.Xs.size() <= static_cast<std::size_t>(PIXEL_WIDTH) * 2 + 2);
    CHECK(decimated.Xs.size() == decimated.Ys.size());
    CHECK(decimated.Xs.front() == 9'999.0);
    CHECK(decimated.Xs.back() == 190'001.0);
    CHECK(std::ranges::is_sorted(decimated.Xs));
    CHECK(std::ranges::max(decimated.Ys) == 123.0);
    CHECK(std::ranges::min(decimated.Ys) == -456.0);
}

TEST_CASE("NaN values never hide valid peaks and all-NaN buckets emit a NaN gap", "[trace_decimation]") {
    const std::vector<double> xs = LinearSeries(30);
    std::vector<double> ys(30, 0.0);
    // Bucket 0 ([0, 10)): starts with NaN, still must keep the valid spike and dip
    ys[0] = QUIET_NAN;
    ys[2] = 8.0;
    ys[4] = QUIET_NAN;
    ys[6] = -3.0;
    // Bucket 1 ([10, 20)): completely NaN, must emit a NaN sample to break the line
    for (std::size_t index = 10; index < 20; ++index) {
        ys[index] = QUIET_NAN;
    }
    // Bucket 2 ([20, 30]): valid points mixed with trailing NaN
    ys[23] = -2.0;
    ys[27] = 9.0;
    ys[29] = QUIET_NAN;

    const GUI::DecimatedTrace decimated = GUI::DecimateMinMax(xs, ys, 0.0, 30.0, 3);
    REQUIRE(decimated.Xs.size() == 5);
    CHECK(decimated.Xs[0] == 2.0);
    CHECK(decimated.Ys[0] == 8.0);
    CHECK(decimated.Xs[1] == 6.0);
    CHECK(decimated.Ys[1] == -3.0);
    CHECK(decimated.Xs[2] >= 10.0);
    CHECK(decimated.Xs[2] < 20.0);
    CHECK(std::isnan(decimated.Ys[2]));
    CHECK(decimated.Xs[3] == 23.0);
    CHECK(decimated.Ys[3] == -2.0);
    CHECK(decimated.Xs[4] == 27.0);
    CHECK(decimated.Ys[4] == 9.0);
}

TEST_CASE("Single-point traces and duplicate timestamps are handled cleanly", "[trace_decimation]") {
    const std::vector<double> one_x = {5.0};
    const std::vector<double> one_y = {3.0};
    const GUI::DecimatedTrace single = GUI::DecimateMinMax(one_x, one_y, 0.0, 10.0, 10);
    CHECK(single.Xs == std::vector<double>{5.0});
    CHECK(single.Ys == std::vector<double>{3.0});

    // Repeated X values inside the same bucket keep the true extrema in index order
    const std::vector<double> dup_x = {0.0, 1.0, 1.0, 1.0, 1.0, 2.0, 2.0, 2.0, 2.0, 3.0};
    const std::vector<double> dup_y = {0.0, 2.0, 9.0, -4.0, 1.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    const GUI::DecimatedTrace dup = GUI::DecimateMinMax(dup_x, dup_y, 0.0, 3.0, 2);
    CHECK(dup.Xs == std::vector<double>{1.0, 1.0, 2.0});
    CHECK(dup.Ys == std::vector<double>{9.0, -4.0, 0.0});
}
