/**
 * @file    hb_load_pull_grid.h
 * @brief   The grid of loads of a load-pull over the Smith chart, and the order that solves each load from a neighbour.
 */

#ifndef NODALYS_HB_LOAD_PULL_GRID_H
#define NODALYS_HB_LOAD_PULL_GRID_H

#include <complex>
#include <cstddef>
#include <expected>
#include <string>
#include <vector>

namespace Nodalys {

/// Fewest points across the diameter of the grid, which a contour needs at least to be drawn.
constexpr int MIN_LOAD_PULL_POINTS_PER_SIDE = 3;
/// Most points across the diameter of the grid: 41 x 41 is about 1300 loads in the disc, each a whole balance.
constexpr int MAX_LOAD_PULL_POINTS_PER_SIDE = 41;
/// Largest magnitude a load reflection coefficient may reach: a passive load, kept off the edge of the chart, where
/// the impedance or the admittance of the load would grow without bound.
constexpr double MAX_LOAD_REFLECTION = 0.99;

/**
 * @struct  LoadPullGridPoint
 * @brief   One load of the grid, and the loads before it in the order of the run that it may start from.
 */
struct LoadPullGridPoint {
    int Row = 0;    ///< Along the imaginary part, from the bottom.
    int Column = 0; ///< Along the real part, from the left.
    std::complex<double> Reflection;
    /// Indices, in the order of the run, of the neighbours of the grid solved before this load, nearest first: the
    /// four beside it before the four on its diagonals.
    std::vector<std::size_t> EarlierNeighbours;
};

// Plan
[[nodiscard]] std::expected<std::vector<LoadPullGridPoint>, std::string>
PlanLoadPullGrid(std::complex<double> center, double radius, int points_per_side);

} // namespace Nodalys

#endif // NODALYS_HB_LOAD_PULL_GRID_H
