/**
 * @file    am_pm_table.h
 * @brief   The AM/AM-AM/PM table of a harmonic balance power sweep: output power and phase shift against the input
 *          power, as a behavioral model of an amplifier takes it.
 */

#ifndef IMCSIM_AM_PM_TABLE_H
#define IMCSIM_AM_PM_TABLE_H

#include "simulation/simulation_results.h"
#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace Core {

/// Fewest points a table holds, since a behavioral model interpolates between them.
inline constexpr std::size_t MIN_AM_PM_POINTS = 2;

/**
 * @struct  AmPmPoint
 * @brief   One row of an AM/AM-AM/PM table.
 */
struct AmPmPoint {
    double InputPowerDbm = 0.0;  ///< Power available from the source of port 1.
    double OutputPowerDbm = 0.0; ///< Power of the fundamental delivered into the reference impedance of port 2.
    /// Phase of S21 less the one at the first point, unwrapped; positive when the output leads more than it did.
    double PhaseShiftDegrees = 0.0;

    /**
     * @brief   Checks whether two AmPmPoint instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const AmPmPoint &) const = default;
};

/**
 * @struct  AmPmTable
 * @brief   The AM/AM and AM/PM conversion of a two-port, one row per input power, rising.
 */
struct AmPmTable {
    double ReferenceOhms = 0.0; ///< Reference impedance of port 1, which the input powers are taken in.
    std::vector<AmPmPoint> Points;

    /**
     * @brief   Checks whether two AmPmTable instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const AmPmTable &) const = default;
};

// Phase shift
[[nodiscard]] double GetPhaseShiftDegrees(const PowerSweep &sweep, std::size_t index);
[[nodiscard]] std::vector<double> ListPhaseShiftsDegrees(const PowerSweep &sweep);

// Table
[[nodiscard]] std::optional<std::string> CheckAmPmTable(const PowerSweep &sweep);
[[nodiscard]] std::expected<AmPmTable, std::string> BuildAmPmTable(const PowerSweep &sweep);

} // namespace Core

#endif // IMCSIM_AM_PM_TABLE_H
