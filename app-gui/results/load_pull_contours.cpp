/**
 * @file    load_pull_contours.cpp
 * @brief   The contours of constant output power and efficiency of a load-pull on the plane of the load reflection, and
 *          its optimum loads.
 */

#include "results/load_pull_contours.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <ranges>
#include <span>
#include <unordered_map>
#include <utility>

namespace GUI {

namespace {

/// Corners of a cell of the grid, as row and column offsets from its bottom left corner, going around it; edge k of
/// the cell joins corner k to corner k + 1.
constexpr std::array<std::pair<int, int>, 4> CELL_CORNERS = {{{0, 0}, {0, 1}, {1, 1}, {1, 0}}};

/**
 * @struct  GridValues
 * @brief   One figure of a load-pull laid out on its grid, with the reflection of each load, row by row.
 * @details A cell of the grid outside the disc, or whose load did not converge or has no value of the figure, holds
 *          not a number.
 */
struct GridValues {
    int Side = 0;
    std::vector<double> Values;
    std::vector<std::complex<double>> Reflections;

    std::size_t Flat(const int row, const int column) const {
        return static_cast<std::size_t>(row) * static_cast<std::size_t>(Side) + static_cast<std::size_t>(column);
    }
};

/**
 * @struct  ContourSegment
 * @brief   A straight piece of a contour across one cell, between the crossings of two edges of the grid.
 */
struct ContourSegment {
    std::size_t From = 0; ///< Edge of the grid the piece starts on.
    std::size_t To = 0;   ///< Edge of the grid the piece ends on.
};

/**
 * @struct  ContourCrossings
 * @brief   Where a contour crosses the edges of the grid, and the pieces that join the crossings cell by cell.
 */
struct ContourCrossings {
    std::unordered_map<std::size_t, std::complex<double>> Points; ///< The crossing of each edge, by edge.
    std::vector<ContourSegment> Segments;
};

GridValues LayOutValues(const Core::LoadPull &result, const LoadPullQuantity quantity) {
    const int side = std::max(result.PointsPerSide, 0);
    const auto cells = static_cast<std::size_t>(side) * static_cast<std::size_t>(side);
    GridValues grid{.Side = side,
                    .Values = std::vector<double>(cells, std::numeric_limits<double>::quiet_NaN()),
                    .Reflections = std::vector<std::complex<double>>(cells)};
    for (const Core::LoadPullPoint &point : result.Points) {
        const std::optional<double> value = ReadQuantity(point, quantity);
        if (!value || point.Row < 0 || point.Column < 0 || point.Row >= side || point.Column >= side) {
            continue;
        }
        grid.Values[grid.Flat(point.Row, point.Column)] = *value;
        grid.Reflections[grid.Flat(point.Row, point.Column)] = point.LoadReflection;
    }
    return grid;
}

/**
 * @brief   Names an edge of the grid by the corner it starts from and its direction, the same from either cell beside
 *          it, so the pieces of the two cells meet there.
 */
std::size_t GetEdgeId(const GridValues &grid, const std::pair<int, int> first, const std::pair<int, int> second) {
    const bool is_horizontal = first.first == second.first;
    const std::size_t start = grid.Flat(std::min(first.first, second.first), std::min(first.second, second.second));
    return 2 * start + (is_horizontal ? 0 : 1);
}

/**
 * @brief   Adds where the contour crosses the edge between two corners, by linear interpolation along it.
 * @return  The edge, which names the crossing.
 */
std::size_t AddCrossing(const GridValues &grid,
                        const std::pair<int, int> first,
                        const std::pair<int, int> second,
                        const double level,
                        ContourCrossings &crossings) {
    const std::size_t edge = GetEdgeId(grid, first, second);
    const std::size_t a = grid.Flat(first.first, first.second);
    const std::size_t b = grid.Flat(second.first, second.second);
    const double share = (level - grid.Values[a]) / (grid.Values[b] - grid.Values[a]);
    crossings.Points.emplace(edge, grid.Reflections[a] + share * (grid.Reflections[b] - grid.Reflections[a]));
    return edge;
}

/**
 * @brief   Adds the pieces of the contour across one cell, none when a corner has no value.
 * @details A cell whose corners alternate above and below the level, a saddle, has two pieces; the mean of the corners
 *          decides whether the two corners above the level are joined across the middle of the cell or kept apart.
 */
void AddCellSegments(const GridValues &grid,
                     const int row,
                     const int column,
                     const double level,
                     ContourCrossings &crossings) {
    std::array<std::pair<int, int>, CELL_CORNERS.size()> corners{};
    std::array<bool, CELL_CORNERS.size()> is_above{};
    double sum = 0.0;
    for (std::size_t k = 0; k < CELL_CORNERS.size(); ++k) {
        corners[k] = {row + CELL_CORNERS[k].first, column + CELL_CORNERS[k].second};
        const double value = grid.Values[grid.Flat(corners[k].first, corners[k].second)];
        if (!std::isfinite(value)) {
            return;
        }
        is_above[k] = value >= level;
        sum += value;
    }
    std::vector<std::size_t> crossed;
    std::array<std::size_t, CELL_CORNERS.size()> edges{};
    for (std::size_t k = 0; k < CELL_CORNERS.size(); ++k) {
        const std::size_t next = (k + 1) % CELL_CORNERS.size();
        if (is_above[k] != is_above[next]) {
            edges[k] = AddCrossing(grid, corners[k], corners[next], level, crossings);
            crossed.push_back(k);
        }
    }
    if (crossed.size() == 2) {
        crossings.Segments.push_back({.From = edges[crossed[0]], .To = edges[crossed[1]]});
        return;
    }
    if (crossed.size() != CELL_CORNERS.size()) {
        return;
    }
    const bool is_middle_above = sum / static_cast<double>(CELL_CORNERS.size()) >= level;
    if (is_middle_above == is_above[0]) {
        // Corners 0 and 2 are joined, so corners 1 and 3 are each cut off by a piece of their own
        crossings.Segments.push_back({.From = edges[0], .To = edges[1]});
        crossings.Segments.push_back({.From = edges[2], .To = edges[3]});
    } else {
        crossings.Segments.push_back({.From = edges[3], .To = edges[0]});
        crossings.Segments.push_back({.From = edges[1], .To = edges[2]});
    }
}

/**
 * @brief   Walks from an edge along the pieces not taken yet, taking each one, until the contour ends or closes.
 * @return  The edges reached after the one it starts from, in order.
 */
std::vector<std::size_t> FollowPieces(const ContourCrossings &crossings,
                                      const std::unordered_map<std::size_t, std::vector<std::size_t>> &at_edge,
                                      std::vector<bool> &is_taken,
                                      std::size_t edge) {
    std::vector<std::size_t> reached;
    while (true) {
        const auto found = at_edge.find(edge);
        const auto next =
            std::ranges::find_if(found->second, [&is_taken](const std::size_t segment) { return !is_taken[segment]; });
        if (next == found->second.end()) {
            return reached;
        }
        is_taken[*next] = true;
        const ContourSegment &segment = crossings.Segments[*next];
        edge = segment.From == edge ? segment.To : segment.From;
        reached.push_back(edge);
    }
}

/**
 * @brief   Joins the pieces of the cells into runs of points, each as long as the contour goes on without a gap.
 */
std::vector<std::vector<std::complex<double>>> JoinSegments(const ContourCrossings &crossings) {
    std::unordered_map<std::size_t, std::vector<std::size_t>> at_edge;
    for (std::size_t index = 0; index < crossings.Segments.size(); ++index) {
        at_edge[crossings.Segments[index].From].push_back(index);
        at_edge[crossings.Segments[index].To].push_back(index);
    }
    std::vector<bool> is_taken(crossings.Segments.size(), false);
    std::vector<std::vector<std::complex<double>>> pieces;
    for (std::size_t index = 0; index < crossings.Segments.size(); ++index) {
        if (is_taken[index]) {
            continue;
        }
        is_taken[index] = true;
        const ContourSegment &start = crossings.Segments[index];
        // A closed contour comes back to where it started while walking forward, so the walk backward finds nothing
        const std::vector<std::size_t> forward = FollowPieces(crossings, at_edge, is_taken, start.To);
        const std::vector<std::size_t> backward = FollowPieces(crossings, at_edge, is_taken, start.From);
        std::vector<std::complex<double>> piece;
        for (const std::size_t edge : std::views::reverse(backward)) {
            piece.push_back(crossings.Points.at(edge));
        }
        piece.push_back(crossings.Points.at(start.From));
        piece.push_back(crossings.Points.at(start.To));
        for (const std::size_t edge : forward) {
            piece.push_back(crossings.Points.at(edge));
        }
        pieces.push_back(std::move(piece));
    }
    return pieces;
}

/**
 * @brief   The levels the contours of a figure are drawn at, below its largest value by each step, as long as some load
 *          lies below the level.
 */
std::vector<std::pair<double, double>>
ListLevels(const Core::LoadPull &result, const LoadPullQuantity quantity, const std::span<const double> steps) {
    double smallest = std::numeric_limits<double>::infinity();
    double largest = -std::numeric_limits<double>::infinity();
    for (const Core::LoadPullPoint &point : result.Points) {
        if (const std::optional<double> value = ReadQuantity(point, quantity)) {
            smallest = std::min(smallest, *value);
            largest = std::max(largest, *value);
        }
    }
    std::vector<std::pair<double, double>> levels;
    for (const double step : steps) {
        if (largest - step > smallest) {
            levels.emplace_back(largest - step, step);
        }
    }
    return levels;
}

} // namespace

/**
 * @brief   Reads one figure of a load.
 * @param[in] point     The load.
 * @param[in] quantity  The figure to read.
 * @return  The output power in dBm or the efficiency in percent; none for the efficiency of a circuit without a
 *          supply, and for a value that is not finite.
 */
std::optional<double> ReadQuantity(const Core::LoadPullPoint &point, const LoadPullQuantity quantity) {
    std::optional<double> value;
    switch (quantity) {
    case LoadPullQuantity::OUTPUT_POWER:
        value = point.OutputPowerDbm;
        break;
    case LoadPullQuantity::EFFICIENCY:
        value = point.PowerAddedEfficiencyPercent;
        break;
    default:
        break;
    }
    if (value && !std::isfinite(*value)) {
        return std::nullopt;
    }
    return value;
}

/**
 * @brief   Traces the loads that give one level of a figure through the grid of a load-pull, by marching squares.
 * @details Each cell whose four corners have a value adds the pieces of the contour across it, from where it crosses
 *          the edges, interpolated linearly between the corners; the pieces of neighbouring cells meet on their shared
 *          edge and are joined into runs.
 * @param[in] result    The load-pull.
 * @param[in] quantity  The figure the contour is of.
 * @param[in] level     The value of the contour, in dBm or percent.
 * @return  One run of reflection coefficients per piece of the contour; none when no cell straddles the level.
 */
std::vector<std::vector<std::complex<double>>>
TraceLoadPullContour(const Core::LoadPull &result, const LoadPullQuantity quantity, const double level) {
    const GridValues grid = LayOutValues(result, quantity);
    ContourCrossings crossings;
    for (int row = 0; row + 1 < grid.Side; ++row) {
        for (int column = 0; column + 1 < grid.Side; ++column) {
            AddCellSegments(grid, row, column, level, crossings);
        }
    }
    return JoinSegments(crossings);
}

/**
 * @brief   Traces the contours of a figure a few steps below its largest value.
 * @param[in] result    The load-pull.
 * @param[in] quantity  The output power, whose contours are 1, 2 and 3 dB below its peak, or the efficiency, whose
 *                      contours are 5, 10 and 20 points below its peak.
 * @return  The contours that cross the grid, from the one nearest the peak; none for the efficiency of a circuit
 *          without a supply.
 */
std::vector<LoadPullContour> ComputeLoadPullContours(const Core::LoadPull &result, const LoadPullQuantity quantity) {
    const std::span<const double> steps = quantity == LoadPullQuantity::EFFICIENCY
                                            ? std::span<const double>(EFFICIENCY_CONTOUR_STEPS_PERCENT)
                                            : std::span<const double>(OUTPUT_POWER_CONTOUR_STEPS_DECIBELS);
    std::vector<LoadPullContour> contours;
    for (const auto &[level, step] : ListLevels(result, quantity, steps)) {
        LoadPullContour contour{.Quantity = quantity,
                                .Level = level,
                                .StepBelowPeak = step,
                                .Pieces = TraceLoadPullContour(result, quantity, level)};
        if (!contour.Pieces.empty()) {
            contours.push_back(std::move(contour));
        }
    }
    return contours;
}

/**
 * @brief   Finds the load that gives the largest value of a figure among those solved.
 * @param[in] result    The load-pull.
 * @param[in] quantity  The figure to maximize.
 * @return  The index of the load in the points, or none when no load has a value of the figure.
 * @note    The optimum is a load of the grid, so it is as near the true one as the grid is fine.
 */
std::optional<std::size_t> FindLoadPullOptimum(const Core::LoadPull &result, const LoadPullQuantity quantity) {
    std::optional<std::size_t> best;
    double best_value = -std::numeric_limits<double>::infinity();
    for (std::size_t index = 0; index < result.Points.size(); ++index) {
        const std::optional<double> value = ReadQuantity(result.Points[index], quantity);
        if (value && *value > best_value) {
            best_value = *value;
            best = index;
        }
    }
    return best;
}

} // namespace GUI
