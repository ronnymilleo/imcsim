/**
 * @file    load_pull_contours.h
 * @brief   The contours of constant output power and efficiency of a load-pull on the plane of the load reflection, and
 *          its optimum loads.
 * @details Pure geometry, shared by the Smith chart of the Output window and the SVG export. The loads of a load-pull
 *          lie on a square grid of rows and columns over a disc of the chart; a contour is traced through it by
 *          marching squares, cell by cell, so a cell with a corner outside the disc or a load that did not converge
 *          leaves a gap in it.
 */

#ifndef IMCSIM_LOAD_PULL_CONTOURS_H
#define IMCSIM_LOAD_PULL_CONTOURS_H

#include "simulation/simulation_results.h"
#include <array>
#include <complex>
#include <cstddef>
#include <optional>
#include <vector>

namespace GUI {

/// How far below the largest output power the Smith chart draws a contour, in decibels.
constexpr std::array<double, 3> OUTPUT_POWER_CONTOUR_STEPS_DECIBELS = {1.0, 2.0, 3.0};

/// How far below the largest power-added efficiency the Smith chart draws a contour, in percentage points.
constexpr std::array<double, 3> EFFICIENCY_CONTOUR_STEPS_PERCENT = {5.0, 10.0, 20.0};

/**
 * @enum    LoadPullQuantity
 * @brief   The figure of a load-pull a contour or an optimum is of.
 */
enum class LoadPullQuantity {
    OUTPUT_POWER, ///< Output power, in dBm.
    EFFICIENCY,   ///< Power-added efficiency, in percent.
};

/**
 * @struct  LoadPullContour
 * @brief   The loads that give one level of output power or efficiency, as runs of points on the reflection plane.
 */
struct LoadPullContour {
    LoadPullQuantity Quantity = LoadPullQuantity::OUTPUT_POWER;
    double Level = 0.0;         ///< In dBm for the output power, in percent for the efficiency.
    double StepBelowPeak = 0.0; ///< How far the level is below the largest value, in the same unit.
    /// One run of points per piece, open where the contour leaves the grid or meets a gap in it, closed otherwise.
    std::vector<std::vector<std::complex<double>>> Pieces;
};

// Values
std::optional<double> ReadQuantity(const Core::LoadPullPoint &point, LoadPullQuantity quantity);

// Contours
std::vector<std::vector<std::complex<double>>>
TraceLoadPullContour(const Core::LoadPull &result, LoadPullQuantity quantity, double level);
std::vector<LoadPullContour> ComputeLoadPullContours(const Core::LoadPull &result, LoadPullQuantity quantity);

// Optimum
std::optional<std::size_t> FindLoadPullOptimum(const Core::LoadPull &result, LoadPullQuantity quantity);

} // namespace GUI

#endif // IMCSIM_LOAD_PULL_CONTOURS_H
