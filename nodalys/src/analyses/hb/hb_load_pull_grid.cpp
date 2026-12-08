/**
 * @file    hb_load_pull_grid.cpp
 * @brief   The grid of loads of a load-pull over the Smith chart, and the order that solves each load from a neighbour.
 */

#include "analyses/hb/hb_load_pull_grid.h"

#include <array>
#include <cmath>
#include <deque>
#include <format>
#include <optional>
#include <utility>

namespace Nodalys {

namespace {

/// Share of the radius a point may lie past the edge of the disc and still be in it, against rounding.
constexpr double DISC_ROUNDING_SHARE = 1e-9;
/// Row and column offsets of the eight neighbours of a point of the grid: the four beside it, then the four on its
/// diagonals, which are farther.
constexpr std::array<std::pair<int, int>, 8> NEIGHBOUR_OFFSETS = {
    {{0, 1}, {1, 0}, {0, -1}, {-1, 0}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}}};

/**
 * @struct  GridLayout
 * @brief   Where the rows and columns of a square grid over a disc of the reflection plane lie.
 */
struct GridLayout {
    std::complex<double> Center;
    double Radius = 0.0;
    int PointsPerSide = 0;

    /**
     * @brief   The reflection coefficient of a point of the grid.
     */
    std::complex<double> ReflectionAt(const int row, const int column) const {
        const double spacing = 2.0 * Radius / static_cast<double>(PointsPerSide - 1);
        return Center
             + std::complex<double>(-Radius + spacing * static_cast<double>(column),
                                    -Radius + spacing * static_cast<double>(row));
    }

    /**
     * @brief   Whether a row and column are on the grid and their point inside the disc.
     */
    bool IsInside(const int row, const int column) const {
        if (row < 0 || column < 0 || row >= PointsPerSide || column >= PointsPerSide) {
            return false;
        }
        return std::abs(ReflectionAt(row, column) - Center) <= Radius * (1.0 + DISC_ROUNDING_SHARE);
    }

    /**
     * @brief   Where a row and column sit in a table of the whole grid, row by row.
     */
    std::size_t Flat(const int row, const int column) const {
        return static_cast<std::size_t>(row) * static_cast<std::size_t>(PointsPerSide)
             + static_cast<std::size_t>(column);
    }
};

std::optional<std::string>
CheckGrid(const std::complex<double> center, const double radius, const int points_per_side) {
    if (!std::isfinite(center.real()) || !std::isfinite(center.imag()) || !std::isfinite(radius)) {
        return "The load-pull needs a finite center and radius of its grid";
    }
    if (radius <= 0.0) {
        return "The radius of the load-pull grid must be positive";
    }
    if (std::abs(center) + radius > MAX_LOAD_REFLECTION * (1.0 + DISC_ROUNDING_SHARE)) {
        return std::format("The load-pull grid must stay inside |Gamma| <= {}: its center is {:.3g} from the middle of "
                           "the chart and its radius {:.3g}",
                           MAX_LOAD_REFLECTION,
                           std::abs(center),
                           radius);
    }
    if (points_per_side < MIN_LOAD_PULL_POINTS_PER_SIDE || points_per_side > MAX_LOAD_PULL_POINTS_PER_SIDE) {
        return std::format("The load-pull grid takes {} to {} points per side",
                           MIN_LOAD_PULL_POINTS_PER_SIDE,
                           MAX_LOAD_PULL_POINTS_PER_SIDE);
    }
    return std::nullopt;
}

/**
 * @brief   Lists the points of the disc outward from the one nearest its center, breadth first over the eight
 *          neighbours, so each point after the first has a neighbour before it.
 * @param[in]  layout       The grid.
 * @param[out] order_index  Receives, for each point of the whole grid, its index in the list, or -1 outside the disc.
 * @return  The points in the order of the run, without their neighbours yet.
 */
std::vector<LoadPullGridPoint> OrderFromCenter(const GridLayout &layout, std::vector<int> &order_index) {
    order_index.assign(layout.Flat(layout.PointsPerSide - 1, layout.PointsPerSide - 1) + 1, -1);
    std::vector<LoadPullGridPoint> points;
    std::deque<std::pair<int, int>> queue;
    const auto visit = [&](const int row, const int column) {
        order_index[layout.Flat(row, column)] = static_cast<int>(points.size());
        points.push_back({.Row = row, .Column = column, .Reflection = layout.ReflectionAt(row, column)});
        queue.emplace_back(row, column);
    };
    const int middle = (layout.PointsPerSide - 1) / 2;
    visit(middle, middle);
    while (!queue.empty()) {
        const auto [row, column] = queue.front();
        queue.pop_front();
        for (const auto &[row_offset, column_offset] : NEIGHBOUR_OFFSETS) {
            const int next_row = row + row_offset;
            const int next_column = column + column_offset;
            if (layout.IsInside(next_row, next_column) && order_index[layout.Flat(next_row, next_column)] < 0) {
                visit(next_row, next_column);
            }
        }
    }
    return points;
}

/**
 * @brief   Gives each point the neighbours solved before it, nearest first.
 */
void LinkEarlierNeighbours(const GridLayout &layout,
                           const std::vector<int> &order_index,
                           std::vector<LoadPullGridPoint> &points) {
    for (std::size_t index = 0; index < points.size(); ++index) {
        LoadPullGridPoint &point = points[index];
        for (const auto &[row_offset, column_offset] : NEIGHBOUR_OFFSETS) {
            const int row = point.Row + row_offset;
            const int column = point.Column + column_offset;
            if (!layout.IsInside(row, column)) {
                continue;
            }
            const int neighbour = order_index[layout.Flat(row, column)];
            if (neighbour >= 0 && static_cast<std::size_t>(neighbour) < index) {
                point.EarlierNeighbours.push_back(static_cast<std::size_t>(neighbour));
            }
        }
    }
}

} // namespace

/**
 * @brief   Lays a square grid over a disc of the plane of the load reflection coefficient and orders its points so that
 *          each one can start from the solution of a neighbour.
 * @details The grid has `points_per_side` rows and columns, evenly spaced across the diameter of the disc; the points
 *          outside the disc are left out. The run starts at the point nearest the center, at the middle of the grid,
 *          and works outward ring by ring.
 * @param[in] center           Reflection coefficient at the center of the disc.
 * @param[in] radius           Radius of the disc, positive; the disc must stay inside |Gamma| <= 0.99.
 * @param[in] points_per_side  Rows and columns of the grid, 3 to 41.
 * @return  The points of the disc in the order of the run, each with its neighbours solved before it, or why the grid
 *          is refused.
 */
std::expected<std::vector<LoadPullGridPoint>, std::string>
PlanLoadPullGrid(const std::complex<double> center, const double radius, const int points_per_side) {
    if (std::optional<std::string> error = CheckGrid(center, radius, points_per_side)) {
        return std::unexpected(std::move(*error));
    }
    const GridLayout layout{.Center = center, .Radius = radius, .PointsPerSide = points_per_side};
    std::vector<int> order_index;
    std::vector<LoadPullGridPoint> points = OrderFromCenter(layout, order_index);
    LinkEarlierNeighbours(layout, order_index, points);
    return points;
}

} // namespace Nodalys
