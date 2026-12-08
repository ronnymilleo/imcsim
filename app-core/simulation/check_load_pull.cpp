/**
 * @file    check_load_pull.cpp
 * @brief   Checks the input power, the grid of loads and the ports of a harmonic balance load-pull before it runs.
 */

#include "simulation/check_load_pull.h"

#include "simulation/check_harmonic_balance.h"
#include "simulation/check_s_parameters.h"
#include <cmath>
#include <complex>
#include <format>

namespace Core {

namespace {

/// Share of the largest reflection a grid may reach past it and still be accepted, against rounding.
constexpr double REFLECTION_ROUNDING_SHARE = 1e-9;

} // namespace

/**
 * @brief   Checks that a load-pull drives a finite power and that its grid stays on the Smith chart, within the points
 *          allowed.
 * @param[in] grid  Input power, center, radius and points per side; whether the load-pull is on does not matter.
 * @return  The first reason the grid is refused, or no value when it is fine.
 * @note    The wording is the one the Nodalys engine uses for the same causes.
 */
std::optional<std::string> CheckLoadPullGrid(const LoadPullGrid &grid) {
    if (!std::isfinite(grid.InputPowerDbm)) {
        return "The load-pull needs a finite input power";
    }
    if (!std::isfinite(grid.CenterReal) || !std::isfinite(grid.CenterImaginary) || !std::isfinite(grid.GridRadius)) {
        return "The load-pull needs a finite center and radius of its grid";
    }
    if (grid.GridRadius <= 0.0) {
        return "The radius of the load-pull grid must be positive";
    }
    const double center_magnitude = std::abs(std::complex<double>(grid.CenterReal, grid.CenterImaginary));
    if (center_magnitude + grid.GridRadius > MAX_LOAD_PULL_REFLECTION * (1.0 + REFLECTION_ROUNDING_SHARE)) {
        return std::format("The load-pull grid must stay inside |Gamma| <= {}: its center is {:.3g} from the middle of "
                           "the chart and its radius {:.3g}",
                           MAX_LOAD_PULL_REFLECTION,
                           center_magnitude,
                           grid.GridRadius);
    }
    if (grid.PointsPerSide < MIN_LOAD_PULL_POINTS_PER_SIDE || grid.PointsPerSide > MAX_LOAD_PULL_POINTS_PER_SIDE) {
        return std::format("The load-pull grid takes {} to {} points per side",
                           MIN_LOAD_PULL_POINTS_PER_SIDE,
                           MAX_LOAD_PULL_POINTS_PER_SIDE);
    }
    return std::nullopt;
}

/**
 * @brief   Checks a harmonic balance load-pull: the balance itself, the input power, the grid and the two ports.
 * @param[in] circuit   Circuit to load-pull; its ports are the pin markers set as ports, port 1 the input and port 2
 *                      the output.
 * @param[in] settings  Fundamental, harmonics, samples, input power and grid.
 * @return  The first reason the load-pull cannot run, such as a circuit with fewer than two ports, or no value when it
 *          can.
 */
std::optional<std::string> CheckLoadPullSettings(const Circuit &circuit, const HarmonicBalanceSettings &settings) {
    if (settings.SecondTone.IsEnabled) {
        return "Harmonic balance load-pull does not support a second tone";
    }
    if (std::optional<std::string> error = CheckHarmonicBalanceSettings(circuit, settings)) {
        return error;
    }
    if (std::optional<std::string> error = CheckLoadPullGrid(settings.LoadPull)) {
        return error;
    }
    return CheckTwoPortPorts(circuit.GetPorts(), "load-pull");
}

} // namespace Core
