/**
 * @file    power_sweep_view.h
 * @brief   Curves, readouts and the SVG/CSV export figure of a harmonic balance power sweep.
 */

#ifndef IMCSIM_POWER_SWEEP_VIEW_H
#define IMCSIM_POWER_SWEEP_VIEW_H

#include "base/svg_writer.h"
#include "plots/plot_export.h"
#include "simulation/simulation_results.h"
#include <cstddef>
#include <string>
#include <vector>

namespace GUI {

// Colors of the curves, the same on screen and in an export
inline constexpr ExportColor OUTPUT_POWER_COLOR{.Red = 90, .Green = 170, .Blue = 250};
inline constexpr ExportColor IM3_COLOR{.Red = 240, .Green = 95, .Blue = 95};
inline constexpr ExportColor GAIN_COLOR{.Red = 250, .Green = 160, .Blue = 60};
inline constexpr ExportColor EFFICIENCY_COLOR{.Red = 110, .Green = 210, .Blue = 120};
inline constexpr ExportColor PHASE_COLOR{.Red = 200, .Green = 120, .Blue = 230};

/**
 * @struct  PowerSweepCurves
 * @brief   The columns of a power sweep, one value per point, ready to plot against the input power.
 */
struct PowerSweepCurves {
    std::vector<double> InputPowerDbm;
    std::vector<double> OutputPowerDbm;
    std::vector<double> GainDecibels;
    /// AM/PM: the phase of S21 less the one at the first point, which is taken as small signal.
    std::vector<double> PhaseShiftDegrees;
    /// Not a number at a point without a supply; empty when no point has one, so there is no efficiency to show.
    std::vector<double> PowerAddedEfficiencyPercent;
    /// Worst-case IM3 output power in dBm per point, or empty for single-tone sweeps.
    std::vector<double> Im3OutputPowerDbm;
    std::vector<double> Im3LowOutputPowerDbm;  ///< Lower IM3 output power (2*f1 - f2), empty for single-tone.
    std::vector<double> Im3HighOutputPowerDbm; ///< Upper IM3 output power (2*f2 - f1), empty for single-tone.
};

// Curves and readouts
PowerSweepCurves BuildPowerSweepCurves(const Core::PowerSweep &result);
std::size_t FindNearestPowerPoint(const Core::PowerSweep &result, double input_power_dbm);
std::string DescribePowerSweepPoint(const Core::PowerSweep &result, std::size_t index);
std::string DescribeCompression(const Core::PowerSweep &result);
std::string DescribeIntercept(const Core::PowerSweep &result);

// Export
ExportFigure BuildPowerSweepFigure(const Core::PowerSweep &result);

} // namespace GUI

#endif // IMCSIM_POWER_SWEEP_VIEW_H
