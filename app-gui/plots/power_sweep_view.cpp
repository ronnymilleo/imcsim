/**
 * @file    power_sweep_view.cpp
 * @brief   Curves, readouts and the SVG/CSV export figure of a harmonic balance power sweep.
 */

#include "plots/power_sweep_view.h"

#include "results/trace_statistics.h"
#include "simulation/am_pm_table.h"
#include "spice/spice_value.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <optional>
#include <utility>

namespace GUI {

namespace {

constexpr int POWER_DECIMALS = 2;
constexpr int PHASE_DECIMALS = 1;
constexpr int EFFICIENCY_DECIMALS = 1;

bool HasEfficiency(const Core::PowerSweep &result) {
    return std::ranges::any_of(result.Points, [](const Core::PowerSweepPoint &point) {
        return point.PowerAddedEfficiencyPercent.has_value();
    });
}

std::vector<double> ListSupplyPowers(const Core::PowerSweep &result) {
    std::vector<double> powers;
    powers.reserve(result.Points.size());
    for (const Core::PowerSweepPoint &point : result.Points) {
        powers.push_back(point.SupplyPowerWatts);
    }
    return powers;
}

ExportPanel BuildPowerPanel(const Core::PowerSweep &result, const PowerSweepCurves &curves) {
    ExportPanel panel;
    panel.Title = curves.Im3OutputPowerDbm.empty() ? "Output power and gain" : "Output power, IM3 and gain";
    panel.YAxes.push_back({.Name = "Output power", .Unit = "dBm", .UsesPrefixes = false});
    panel.YAxes.push_back({.Name = "Gain", .Unit = "dB", .UsesPrefixes = false});
    panel.Series.push_back({.Name = "Output power",
                            .LegendLabel = "Pout",
                            .Values = curves.OutputPowerDbm,
                            .Color = OUTPUT_POWER_COLOR,
                            .Heavy = true});
    if (!curves.Im3OutputPowerDbm.empty()) {
        panel.Series.push_back({.Name = "IM3 low",
                                .LegendLabel = "IM3 low",
                                .Values = curves.Im3LowOutputPowerDbm,
                                .Color = IM3_COLOR,
                                .Dashed = true});
        panel.Series.push_back({.Name = "IM3 high",
                                .LegendLabel = "IM3 high",
                                .Values = curves.Im3HighOutputPowerDbm,
                                .Color = IM3_COLOR});
    }
    panel.Series.push_back({.Name = "Gain",
                            .LegendLabel = "Gain",
                            .Values = curves.GainDecibels,
                            .Axis = 1,
                            .Color = GAIN_COLOR,
                            .Dashed = true});
    if (const std::optional<Core::CompressionPoint> &compression = result.OneDecibelCompression) {
        panel.Notes.push_back(
            {.X = compression->InputPowerDbm, .Y = compression->OutputPowerDbm, .Text = DescribeCompression(result)});
    }
    if (const std::optional<Core::InterceptPoint> &intercept = result.ThirdOrderIntercept) {
        panel.Notes.push_back(
            {.X = intercept->InputPowerDbm, .Y = intercept->OutputPowerDbm, .Text = DescribeIntercept(result)});
    }
    return panel;
}

ExportPanel BuildEfficiencyPanel(const Core::PowerSweep &result, const PowerSweepCurves &curves) {
    ExportPanel panel;
    panel.Title = "Power-added efficiency";
    panel.YAxes.push_back({.Name = "PAE", .Unit = "%", .UsesPrefixes = false});
    panel.YAxes.push_back({.Name = "Supply power", .Unit = "W", .UsesPrefixes = true});
    panel.Series.push_back({.Name = "PAE",
                            .LegendLabel = "PAE",
                            .Values = curves.PowerAddedEfficiencyPercent,
                            .Color = EFFICIENCY_COLOR,
                            .Heavy = true});
    panel.Series.push_back({.Name = "Supply power",
                            .LegendLabel = "Pdc",
                            .Values = ListSupplyPowers(result),
                            .Axis = 1,
                            .Color = EFFICIENCY_COLOR,
                            .Dashed = true});
    return panel;
}

ExportPanel BuildPhasePanel(const Core::PowerSweep &result, const PowerSweepCurves &curves) {
    ExportPanel panel;
    panel.Title = "AM/PM: phase shift of S21 from the first point";
    panel.YAxes.push_back({.Name = "Phase shift", .Unit = "deg", .UsesPrefixes = false});
    panel.Series.push_back({.Name = "Phase shift of S21",
                            .LegendLabel = "AM/PM",
                            .Values = curves.PhaseShiftDegrees,
                            .Color = PHASE_COLOR,
                            .Heavy = true});
    if (const std::optional<Core::CompressionPoint> &compression = result.OneDecibelCompression) {
        const double shift =
            InterpolateAt(curves.InputPowerDbm, curves.PhaseShiftDegrees, compression->InputPowerDbm, false);
        panel.Notes.push_back({.X = compression->InputPowerDbm, .Y = shift, .Text = DescribeCompression(result)});
    }
    return panel;
}

} // namespace

/**
 * @brief   Lays the points of a power sweep out as columns against the input power.
 * @param[in] result  The sweep.
 * @return  One value per point in each column; the efficiency is not a number where a point has none, and empty when
 *          no point has one.
 */
PowerSweepCurves BuildPowerSweepCurves(const Core::PowerSweep &result) {
    PowerSweepCurves curves;
    curves.PhaseShiftDegrees = Core::ListPhaseShiftsDegrees(result);
    const bool has_efficiency = HasEfficiency(result);
    const bool has_two_tone = result.SecondToneFrequency.has_value();
    for (const Core::PowerSweepPoint &point : result.Points) {
        curves.InputPowerDbm.push_back(point.InputPowerDbm);
        curves.OutputPowerDbm.push_back(point.OutputPowerDbm);
        curves.GainDecibels.push_back(point.GainDecibels);
        if (has_efficiency) {
            curves.PowerAddedEfficiencyPercent.push_back(
                point.PowerAddedEfficiencyPercent.value_or(std::numeric_limits<double>::quiet_NaN()));
        }
        if (has_two_tone) {
            if (const std::optional<Core::TwoTonePowerMetrics> &two_tone = point.TwoTone) {
                curves.Im3LowOutputPowerDbm.push_back(two_tone->Im3LowOutputPowerDbm);
                curves.Im3HighOutputPowerDbm.push_back(two_tone->Im3HighOutputPowerDbm);
                curves.Im3OutputPowerDbm.push_back(
                    std::max(two_tone->Im3LowOutputPowerDbm, two_tone->Im3HighOutputPowerDbm));
            } else {
                const double nan_value = std::numeric_limits<double>::quiet_NaN();
                curves.Im3LowOutputPowerDbm.push_back(nan_value);
                curves.Im3HighOutputPowerDbm.push_back(nan_value);
                curves.Im3OutputPowerDbm.push_back(nan_value);
            }
        }
    }
    return curves;
}

/**
 * @brief   Finds the point whose input power is nearest a hovered one.
 * @param[in] result           The sweep, whose points rise in input power.
 * @param[in] input_power_dbm  The hovered input power.
 * @return  The index of the nearest point, 0 when the sweep has none.
 */
std::size_t FindNearestPowerPoint(const Core::PowerSweep &result, const double input_power_dbm) {
    if (result.Points.empty()) {
        return 0;
    }
    const auto above =
        std::ranges::lower_bound(result.Points, input_power_dbm, {}, &Core::PowerSweepPoint::InputPowerDbm);
    if (above == result.Points.begin()) {
        return 0;
    }
    if (above == result.Points.end()) {
        return result.Points.size() - 1;
    }
    const auto index = static_cast<std::size_t>(above - result.Points.begin());
    const bool is_below_nearer = input_power_dbm - result.Points[index - 1].InputPowerDbm
                              <= result.Points[index].InputPowerDbm - input_power_dbm;
    return is_below_nearer ? index - 1 : index;
}

/**
 * @brief   Describes one point for the tooltip of the plots: its powers, gain, AM/PM, phase and efficiency.
 * @param[in] result  The sweep.
 * @param[in] index   Index of the point.
 * @return  A few lines of text, or nothing for an index past the points.
 */
std::string DescribePowerSweepPoint(const Core::PowerSweep &result, const std::size_t index) {
    if (index >= result.Points.size()) {
        return {};
    }
    const Core::PowerSweepPoint &point = result.Points[index];
    const double shift = Core::GetPhaseShiftDegrees(result, index);
    std::string text = std::format("Pin {} dBm\nPout {} dBm, gain {} dB\nAM/PM {} deg (phase of S21 {} deg)",
                                   Core::FormatFixed(point.InputPowerDbm, POWER_DECIMALS),
                                   Core::FormatFixed(point.OutputPowerDbm, POWER_DECIMALS),
                                   Core::FormatFixed(point.GainDecibels, POWER_DECIMALS),
                                   Core::FormatFixed(shift, PHASE_DECIMALS),
                                   Core::FormatFixed(point.PhaseDegrees, PHASE_DECIMALS));
    if (const std::optional<Core::TwoTonePowerMetrics> &two_tone = point.TwoTone) {
        text += std::format("\nIM3: low {} dBc, high {} dBc",
                            Core::FormatFixed(two_tone->Im3LowDbc, POWER_DECIMALS),
                            Core::FormatFixed(two_tone->Im3HighDbc, POWER_DECIMALS));
        if (two_tone->InputInterceptDbm && two_tone->OutputInterceptDbm) {
            text += std::format("\nIIP3 {} dBm, OIP3 {} dBm",
                                Core::FormatFixed(*two_tone->InputInterceptDbm, POWER_DECIMALS),
                                Core::FormatFixed(*two_tone->OutputInterceptDbm, POWER_DECIMALS));
        }
    }
    if (point.PowerAddedEfficiencyPercent) {
        text += std::format("\nPAE {} %, supply {}W",
                            Core::FormatFixed(*point.PowerAddedEfficiencyPercent, EFFICIENCY_DECIMALS),
                            Core::FormatValue(point.SupplyPowerWatts));
    }
    return text;
}

/**
 * @brief   Describes the 1 dB compression point of a sweep.
 * @param[in] result  The sweep.
 * @return  Its input and output power, or that the gain never fell by 1 dB.
 */
std::string DescribeCompression(const Core::PowerSweep &result) {
    if (!result.OneDecibelCompression) {
        return "No 1 dB compression in the sweep";
    }
    return std::format("P1dB: input {} dBm, output {} dBm",
                       Core::FormatFixed(result.OneDecibelCompression->InputPowerDbm, POWER_DECIMALS),
                       Core::FormatFixed(result.OneDecibelCompression->OutputPowerDbm, POWER_DECIMALS));
}

/**
 * @brief   Describes the extrapolated third-order intercept point of a two-tone power sweep.
 * @param[in] result  The sweep.
 * @return  IIP3 and OIP3 in dBm, or why none was extrapolated.
 */
std::string DescribeIntercept(const Core::PowerSweep &result) {
    if (!result.SecondToneFrequency) {
        return {};
    }
    if (!result.ThirdOrderIntercept) {
        return "No extrapolated IP3 in the sweep";
    }
    return std::format("IIP3 {} dBm, OIP3 {} dBm",
                       Core::FormatFixed(result.ThirdOrderIntercept->InputPowerDbm, POWER_DECIMALS),
                       Core::FormatFixed(result.ThirdOrderIntercept->OutputPowerDbm, POWER_DECIMALS));
}

/**
 * @brief   Builds the figure of a power sweep: output power and gain with the 1 dB compression point marked, the
 *          power-added efficiency with the supply power when the circuit has a supply, and the AM/PM (the phase shift
 *          of S21 from the first point) with the compression point marked too, all against the input power.
 * @param[in] result  The sweep.
 * @return  The figure for an SVG image or a CSV table, one column per curve.
 */
ExportFigure BuildPowerSweepFigure(const Core::PowerSweep &result) {
    PowerSweepCurves curves = BuildPowerSweepCurves(result);
    ExportFigure figure;
    figure.XAxis = {.Name = "Input power", .Unit = "dBm", .UsesPrefixes = false};
    figure.Panels.push_back(BuildPowerPanel(result, curves));
    if (!curves.PowerAddedEfficiencyPercent.empty()) {
        figure.Panels.push_back(BuildEfficiencyPanel(result, curves));
    }
    figure.Panels.push_back(BuildPhasePanel(result, curves));
    figure.Xs = std::move(curves.InputPowerDbm);
    return figure;
}

} // namespace GUI
