/**
 * @file    hb_load_pull_grid_tests.cpp
 * @brief   Tests of the grid of loads of a load-pull: its points inside the disc, the order of the run and its limits.
 */

#include "analyses/hb/hb_load_pull_grid.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <complex>
#include <cstddef>
#include <set>
#include <utility>
#include <vector>

using Catch::Matchers::WithinAbs;

TEST_CASE("A load-pull grid keeps the points of its square inside the disc", "[nodalys][hb][load_pull]") {
    // Three per side leave the four corners out; five per side keep the 13 points within two steps of the center
    const auto small = Nodalys::PlanLoadPullGrid({0.0, 0.0}, 0.5, 3);
    REQUIRE(small.has_value());
    CHECK(small->size() == 5);
    const auto larger = Nodalys::PlanLoadPullGrid({0.1, -0.2}, 0.6, 5);
    REQUIRE(larger.has_value());
    CHECK(larger->size() == 13);
    for (const Nodalys::LoadPullGridPoint &point : *larger) {
        CHECK(std::abs(point.Reflection - std::complex<double>(0.1, -0.2)) <= 0.6 + 1e-12);
        // Columns run along the real part and rows along the imaginary part, half the radius apart
        CHECK_THAT(point.Reflection.real(), WithinAbs(0.1 - 0.6 + 0.3 * point.Column, 1e-12));
        CHECK_THAT(point.Reflection.imag(), WithinAbs(-0.2 - 0.6 + 0.3 * point.Row, 1e-12));
    }
}

TEST_CASE("A load-pull grid starts at its center and gives every later load a neighbour solved before it",
          "[nodalys][hb][load_pull]") {
    const auto grid = Nodalys::PlanLoadPullGrid({0.0, 0.3}, 0.6, 15);
    REQUIRE(grid.has_value());
    REQUIRE_FALSE(grid->empty());
    CHECK(grid->front().Row == 7);
    CHECK(grid->front().Column == 7);
    CHECK_THAT(std::abs(grid->front().Reflection - std::complex<double>(0.0, 0.3)), WithinAbs(0.0, 1e-12));
    CHECK(grid->front().EarlierNeighbours.empty());

    std::set<std::pair<int, int>> seen;
    for (std::size_t index = 0; index < grid->size(); ++index) {
        const Nodalys::LoadPullGridPoint &point = (*grid)[index];
        CHECK(seen.emplace(point.Row, point.Column).second);
        if (index == 0) {
            continue;
        }
        REQUIRE_FALSE(point.EarlierNeighbours.empty());
        for (const std::size_t neighbour : point.EarlierNeighbours) {
            CHECK(neighbour < index);
            const Nodalys::LoadPullGridPoint &other = (*grid)[neighbour];
            CHECK(std::abs(other.Row - point.Row) <= 1);
            CHECK(std::abs(other.Column - point.Column) <= 1);
        }
        // The nearest neighbour comes first: one beside the load before one on its diagonal, when it has both
        const Nodalys::LoadPullGridPoint &first = (*grid)[point.EarlierNeighbours.front()];
        const bool is_beside = first.Row == point.Row || first.Column == point.Column;
        const bool has_beside = std::ranges::any_of(point.EarlierNeighbours, [&](const std::size_t neighbour) {
            return (*grid)[neighbour].Row == point.Row || (*grid)[neighbour].Column == point.Column;
        });
        CHECK(is_beside == has_beside);
    }
}

TEST_CASE("A load-pull grid refuses a disc that leaves the chart and a size it cannot take",
          "[nodalys][hb][load_pull]") {
    CHECK_FALSE(Nodalys::PlanLoadPullGrid({0.5, 0.0}, 0.6, 9).has_value());
    CHECK_FALSE(Nodalys::PlanLoadPullGrid({0.0, 0.0}, 0.0, 9).has_value());
    CHECK_FALSE(Nodalys::PlanLoadPullGrid({0.0, 0.0}, -0.5, 9).has_value());
    CHECK_FALSE(Nodalys::PlanLoadPullGrid({0.0, 0.0}, 0.5, Nodalys::MIN_LOAD_PULL_POINTS_PER_SIDE - 1).has_value());
    CHECK_FALSE(Nodalys::PlanLoadPullGrid({0.0, 0.0}, 0.5, Nodalys::MAX_LOAD_PULL_POINTS_PER_SIDE + 1).has_value());
    // The largest disc the chart allows is accepted
    CHECK(Nodalys::PlanLoadPullGrid({0.0, 0.0}, Nodalys::MAX_LOAD_REFLECTION, 9).has_value());
}
