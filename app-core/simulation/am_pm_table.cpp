/**
 * @file    am_pm_table.cpp
 * @brief   The AM/AM-AM/PM table of a harmonic balance power sweep: output power and phase shift against the input
 *          power, as a behavioral model of an amplifier takes it.
 */

#include "simulation/am_pm_table.h"

#include <cmath>
#include <format>
#include <optional>

namespace Core {

namespace {

bool IsFinitePoint(const PowerSweepPoint &point) {
    return std::isfinite(point.InputPowerDbm) && std::isfinite(point.OutputPowerDbm)
        && std::isfinite(point.PhaseDegrees);
}

} // namespace

/**
 * @brief   Gives the AM/PM at one point of a sweep: its phase of S21 less the one at the first point.
 * @details The first point is taken as small signal, so its phase is the reference the conversion is measured from.
 *          The phases are already unwrapped along the sweep, so the shift does not jump by a turn.
 * @param[in] sweep  The power sweep, possibly still growing.
 * @param[in] index  Index of the point.
 * @return  The shift in degrees, 0 at the first point.
 * @note    The index must be one of the points of the sweep.
 */
double GetPhaseShiftDegrees(const PowerSweep &sweep, const std::size_t index) {
    return sweep.Points[index].PhaseDegrees - sweep.Points.front().PhaseDegrees;
}

/**
 * @brief   Lists the AM/PM of a sweep, as GetPhaseShiftDegrees() gives it at each point.
 * @param[in] sweep  The power sweep, possibly still growing.
 * @return  One shift in degrees per point, 0 at the first; empty for a sweep without points.
 */
std::vector<double> ListPhaseShiftsDegrees(const PowerSweep &sweep) {
    std::vector<double> shifts;
    shifts.reserve(sweep.Points.size());
    for (std::size_t index = 0; index < sweep.Points.size(); ++index) {
        shifts.push_back(GetPhaseShiftDegrees(sweep, index));
    }
    return shifts;
}

/**
 * @brief   Checks that a power sweep makes an AM/AM-AM/PM table a behavioral model can interpolate.
 * @param[in] sweep  The power sweep, possibly still growing.
 * @return  The first reason there is no table, which the export button shows while it is disabled: the sweep is not
 *          complete, has fewer than MIN_AM_PM_POINTS points, has no reference impedance, has a value that is not a
 *          finite number or an input power that does not rise. No value when the sweep makes a table.
 */
std::optional<std::string> CheckAmPmTable(const PowerSweep &sweep) {
    if (!sweep.IsComplete) {
        return "The power sweep is not complete: let it reach its stop power, then export its table";
    }
    if (sweep.Points.size() < MIN_AM_PM_POINTS) {
        return std::format("An AM/AM-AM/PM table needs at least {} points, and the power sweep has {}",
                           MIN_AM_PM_POINTS,
                           sweep.Points.size());
    }
    if (!std::isfinite(sweep.InputReferenceOhms) || sweep.InputReferenceOhms <= 0.0) {
        return "The power sweep has no reference impedance for port 1";
    }
    for (std::size_t index = 0; index < sweep.Points.size(); ++index) {
        const PowerSweepPoint &point = sweep.Points[index];
        if (!IsFinitePoint(point)) {
            return std::format("Point {} of the power sweep has a value that is not a number", index + 1);
        }
        if (index > 0 && point.InputPowerDbm <= sweep.Points[index - 1].InputPowerDbm) {
            return std::format("The input power of the power sweep does not rise at point {}", index + 1);
        }
    }
    return std::nullopt;
}

/**
 * @brief   Builds the AM/AM-AM/PM table of a finished power sweep.
 * @param[in] sweep  The power sweep.
 * @return  The input power, output power and phase shift of every point, with the reference impedance of port 1;
 *          or why there is no table, as CheckAmPmTable() tells it.
 */
std::expected<AmPmTable, std::string> BuildAmPmTable(const PowerSweep &sweep) {
    if (const std::optional<std::string> blocker = CheckAmPmTable(sweep)) {
        return std::unexpected(*blocker);
    }
    const std::vector<double> shifts = ListPhaseShiftsDegrees(sweep);
    AmPmTable table{.ReferenceOhms = sweep.InputReferenceOhms, .Points = {}};
    table.Points.reserve(sweep.Points.size());
    for (std::size_t index = 0; index < sweep.Points.size(); ++index) {
        table.Points.push_back({.InputPowerDbm = sweep.Points[index].InputPowerDbm,
                                .OutputPowerDbm = sweep.Points[index].OutputPowerDbm,
                                .PhaseShiftDegrees = shifts[index]});
    }
    return table;
}

} // namespace Core
