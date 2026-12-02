/**
 * @file    load_pull_view.cpp
 * @brief   What the Output window shows of a harmonic balance load-pull: the names of its contours and optimum loads,
 *          the reading of a load, and the Smith chart and table of the export.
 */

#include "plots/load_pull_view.h"

#include "plots/power_sweep_view.h"
#include "plots/s_parameter_view.h"
#include "spice/spice_value.h"
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

namespace GUI {

namespace {

constexpr int POWER_DECIMALS = 2;
constexpr int EFFICIENCY_DECIMALS = 1;
constexpr int REFLECTION_DECIMALS = 3;
constexpr int ANGLE_DECIMALS = 1;
constexpr std::array<LoadPullQuantity, 2> QUANTITIES = {LoadPullQuantity::OUTPUT_POWER, LoadPullQuantity::EFFICIENCY};

double ToDegrees(const double radians) {
    return radians * 180.0 / std::numbers::pi;
}

std::vector<std::complex<double>> ListLoadReflections(const Core::LoadPull &result) {
    std::vector<std::complex<double>> reflections;
    reflections.reserve(result.Points.size());
    for (const Core::LoadPullPoint &point : result.Points) {
        reflections.push_back(point.LoadReflection);
    }
    return reflections;
}

/**
 * @brief   Words the best value of a figure and the load that gives it, such as "Max Pout 30.12 dBm at 61.2 + j30.1
 *          ohm".
 */
std::optional<std::string> DescribeOptimum(const Core::LoadPull &result, const LoadPullQuantity quantity) {
    const std::optional<std::size_t> optimum = FindLoadPullOptimum(result, quantity);
    if (!optimum) {
        return std::nullopt;
    }
    const Core::LoadPullPoint &point = result.Points[*optimum];
    const bool is_power = quantity == LoadPullQuantity::OUTPUT_POWER;
    const double value = ReadQuantity(point, quantity).value_or(0.0);
    return std::format("{} {} {} at {} ohm",
                       NameLoadPullOptimum(quantity),
                       Core::FormatFixed(value, is_power ? POWER_DECIMALS : EFFICIENCY_DECIMALS),
                       is_power ? "dBm" : "%",
                       FormatImpedance(point.LoadImpedance));
}

ExportTable BuildLoadTable(const Core::LoadPull &result) {
    ExportTable table{.Columns = {"Row",
                                  "Column",
                                  "Load reflection real",
                                  "Load reflection imaginary",
                                  "Load resistance (ohm)",
                                  "Load reactance (ohm)",
                                  "Output power (dBm)",
                                  "Gain (dB)",
                                  "PAE (%)",
                                  "Supply power (W)"},
                      .Rows = {}};
    for (const Core::LoadPullPoint &point : result.Points) {
        table.Rows.push_back({static_cast<double>(point.Row),
                              static_cast<double>(point.Column),
                              point.LoadReflection.real(),
                              point.LoadReflection.imag(),
                              point.LoadImpedance.real(),
                              point.LoadImpedance.imag(),
                              point.OutputPowerDbm,
                              point.GainDecibels,
                              point.PowerAddedEfficiencyPercent.value_or(std::numeric_limits<double>::quiet_NaN()),
                              point.SupplyPowerWatts});
    }
    return table;
}

} // namespace

/**
 * @brief   The color of the contours and the optimum load of a figure, the one the power sweep plots it in.
 * @param[in] quantity  The figure.
 * @return  The color of the output power or of the efficiency.
 */
ExportColor GetLoadPullColor(const LoadPullQuantity quantity) {
    switch (quantity) {
    case LoadPullQuantity::OUTPUT_POWER:
        return OUTPUT_POWER_COLOR;
    case LoadPullQuantity::EFFICIENCY:
        return EFFICIENCY_COLOR;
    default:
        return OUTPUT_POWER_COLOR;
    }
}

/**
 * @brief   Names a contour for the legend: the figure, its level and how far it is below the peak.
 * @param[in] contour  The contour.
 * @return  Text such as "Pout 27.50 dBm (-1 dB)" or "PAE 40.0 % (-5)".
 */
std::string NameLoadPullContour(const LoadPullContour &contour) {
    if (contour.Quantity == LoadPullQuantity::EFFICIENCY) {
        return std::format("PAE {} % (-{:g})",
                           Core::FormatFixed(contour.Level, EFFICIENCY_DECIMALS),
                           contour.StepBelowPeak);
    }
    return std::format("Pout {} dBm (-{:g} dB)",
                       Core::FormatFixed(contour.Level, POWER_DECIMALS),
                       contour.StepBelowPeak);
}

/**
 * @brief   Names the optimum load of a figure, for the legend and the summary.
 * @param[in] quantity  The figure.
 * @return  "Max Pout" or "Max PAE".
 */
std::string NameLoadPullOptimum(const LoadPullQuantity quantity) {
    return quantity == LoadPullQuantity::EFFICIENCY ? "Max PAE" : "Max Pout";
}

/**
 * @brief   Finds the load nearest a point of the reflection plane, such as the one under the pointer.
 * @param[in] result      The load-pull.
 * @param[in] reflection  The point.
 * @return  The index of the nearest load in the points, 0 when there is none.
 */
std::size_t FindNearestLoad(const Core::LoadPull &result, const std::complex<double> reflection) {
    return FindNearestReflection(ListLoadReflections(result), reflection);
}

/**
 * @brief   Describes one load for the tooltip of the Smith chart: its reflection and impedance, the output power, the
 *          gain and the efficiency.
 * @param[in] result  The load-pull.
 * @param[in] index   Index of the load in the points.
 * @return  A few lines of text, or nothing for an index past the points.
 */
std::string DescribeLoadPullPoint(const Core::LoadPull &result, const std::size_t index) {
    if (index >= result.Points.size()) {
        return {};
    }
    const Core::LoadPullPoint &point = result.Points[index];
    std::string text = std::format("Gamma {} at {} deg\nZ {} ohm\nPout {} dBm, gain {} dB",
                                   Core::FormatFixed(std::abs(point.LoadReflection), REFLECTION_DECIMALS),
                                   Core::FormatFixed(ToDegrees(std::arg(point.LoadReflection)), ANGLE_DECIMALS),
                                   FormatImpedance(point.LoadImpedance),
                                   Core::FormatFixed(point.OutputPowerDbm, POWER_DECIMALS),
                                   Core::FormatFixed(point.GainDecibels, POWER_DECIMALS));
    if (point.PowerAddedEfficiencyPercent) {
        text += std::format("\nPAE {} %, supply {}W",
                            Core::FormatFixed(*point.PowerAddedEfficiencyPercent, EFFICIENCY_DECIMALS),
                            Core::FormatValue(point.SupplyPowerWatts));
    }
    return text;
}

/**
 * @brief   Describes the best loads of a load-pull for the summary above the chart.
 * @param[in] result  The load-pull.
 * @return  The largest output power and its load, then the largest efficiency and its load when the circuit has a
 *          supply, separated by semicolons; empty without a point.
 */
std::string DescribeLoadPullOptima(const Core::LoadPull &result) {
    std::string text;
    for (const LoadPullQuantity quantity : QUANTITIES) {
        if (const std::optional<std::string> optimum = DescribeOptimum(result, quantity)) {
            text += (text.empty() ? "" : "; ") + *optimum;
        }
    }
    return text;
}

/**
 * @brief   Builds the figure of a load-pull: a Smith chart with the contours of output power and efficiency and a dot
 *          at each optimum load, and a table of every load for the CSV.
 * @param[in] result  The load-pull.
 * @return  The figure for an SVG image or a CSV table.
 */
ExportFigure BuildLoadPullFigure(const Core::LoadPull &result) {
    ExportSmith smith{.Title = std::format("Load-pull at {} dBm input, {}Hz",
                                           Core::FormatFixed(result.InputPowerDbm, POWER_DECIMALS),
                                           Core::FormatValue(result.FundamentalFrequency)),
                      .Traces = {},
                      .Circles = {},
                      .Contours = {},
                      .Markers = {},
                      .Table = BuildLoadTable(result)};
    for (const LoadPullQuantity quantity : QUANTITIES) {
        for (LoadPullContour &contour : ComputeLoadPullContours(result, quantity)) {
            smith.Contours.push_back({.Name = NameLoadPullContour(contour),
                                      .Color = GetLoadPullColor(quantity),
                                      .Dashed = quantity == LoadPullQuantity::EFFICIENCY,
                                      .Pieces = std::move(contour.Pieces)});
        }
        if (const std::optional<std::size_t> optimum = FindLoadPullOptimum(result, quantity)) {
            smith.Markers.push_back({.Name = NameLoadPullOptimum(quantity),
                                     .Color = GetLoadPullColor(quantity),
                                     .Point = result.Points[*optimum].LoadReflection});
        }
    }
    ExportFigure figure;
    figure.Smith = std::move(smith);
    return figure;
}

} // namespace GUI
