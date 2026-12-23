/**
 * @file    xy_plot.h
 * @brief   XY and Lissajous plot data preparation, X-axis trace selection, min/max readout and export figures.
 */

#ifndef IMCSIM_XY_PLOT_H
#define IMCSIM_XY_PLOT_H

#include "base/svg_writer.h"
#include "plots/plot_export.h"
#include "simulation/simulation_results.h"
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace GUI {

/**
 * @enum    XYValueAxis
 * @brief   Target Y axis role for a trace in an XY plot.
 */
enum class XYValueAxis {
    Y1, ///< Voltage axis on the left.
    Y2, ///< Current axis on the right.
    Y3  ///< Auxiliary math axis on the right.
};

/**
 * @struct  DefaultXAxis
 * @brief   Selects the analysis default X axis (Time for Transient, swept source for DC sweep).
 */
struct DefaultXAxis {
    /**
     * @brief   Compares two DefaultXAxis values for equality.
     * @return  Always true.
     */
    bool operator==(const DefaultXAxis &) const = default;
};

/**
 * @struct  NodeVoltageXAxis
 * @brief   Selects a measured node voltage as the plot X axis.
 */
struct NodeVoltageXAxis {
    int Node = 0;

    /**
     * @brief   Compares two NodeVoltageXAxis selections for equality.
     * @return  True when both select the same node index.
     */
    bool operator==(const NodeVoltageXAxis &) const = default;
};

/**
 * @struct  ComponentCurrentXAxis
 * @brief   Selects a measured component current as the plot X axis.
 */
struct ComponentCurrentXAxis {
    std::string Name;

    /**
     * @brief   Compares two ComponentCurrentXAxis selections for equality.
     * @return  True when both select the same component current name.
     */
    bool operator==(const ComponentCurrentXAxis &) const = default;
};

/**
 * @struct  MathChannelXAxis
 * @brief   Selects an evaluated math channel as the plot X axis.
 */
struct MathChannelXAxis {
    std::string Label;

    /**
     * @brief   Compares two MathChannelXAxis selections for equality.
     * @return  True when both select the same math channel label.
     */
    bool operator==(const MathChannelXAxis &) const = default;
};

/// Selects either the default sweep/time axis or a measured/math trace as the plot X axis.
using XAxisSelection = std::variant<DefaultXAxis, NodeVoltageXAxis, ComponentCurrentXAxis, MathChannelXAxis>;

/**
 * @struct  XAxisOption
 * @brief   One candidate X axis offered in the X-axis selector.
 */
struct XAxisOption {
    XAxisSelection Selection;
    std::string Label;
    std::string Unit;

    /**
     * @brief   Compares two XAxisOption descriptors for equality.
     * @return  True when selection, label and unit match.
     */
    bool operator==(const XAxisOption &) const = default;
};

/**
 * @struct  XYMeasuredNode
 * @brief   Descriptor of a measured node voltage eligible for X or Y plotting.
 */
struct XYMeasuredNode {
    int Node = 0;
    std::string Label;
    ExportColor Color;
};

/**
 * @struct  XYMeasuredCurrent
 * @brief   Descriptor of a measured component current eligible for X or Y plotting.
 */
struct XYMeasuredCurrent {
    std::string Name;
    std::string Label;
    ExportColor Color;
};

/**
 * @struct  XYMathTrace
 * @brief   Descriptor of an evaluated math trace eligible for X or Y plotting.
 */
struct XYMathTrace {
    std::string Label;
    std::string Unit;
    XYValueAxis Axis = XYValueAxis::Y3;
    ExportColor Color;
    std::span<const double> Values;
};

/**
 * @struct  XYSeries
 * @brief   One Y trace paired sample-by-sample against the selected X trace.
 */
struct XYSeries {
    std::string Label;       ///< Base trace label, such as "V(2)" or "I(R1)".
    std::string StepSuffix;  ///< Empty for single runs; step suffix such as " at V2=5V" for stepped sweeps.
    std::string LegendLabel; ///< Non-empty on the first curve of a stepped family, empty on later curves.
    std::string Unit;
    XYValueAxis Axis = XYValueAxis::Y1;
    ExportColor Color;
    bool Dashed = false;
    bool Heavy = false;
    std::vector<double> Xs;
    std::vector<double> Values;
};

/**
 * @struct  XYTraceRange
 * @brief   Minimum and maximum finite sample values of an X or Y trace in XY mode.
 */
struct XYTraceRange {
    std::string Label;
    std::string Unit;
    ExportColor Color;
    std::optional<double> Min;
    std::optional<double> Max;
};

/**
 * @struct  XYPlotData
 * @brief   Complete paired XY plot dataset for ImPlot rendering, min/max readout and figure export.
 */
struct XYPlotData {
    XAxisOption XAxis;
    ExportColor XColor;
    std::vector<XYTraceRange> XRanges; ///< One X range per step, or a single range for single runs.
    std::vector<XYSeries> Series;
    bool HasY1 = false;
    bool HasY2 = false;
    bool HasY3 = false;
    std::string ThirdAxisUnit;
    bool IsStepped = false;
};

// Selection
bool IsDefaultXAxis(const XAxisSelection &selection);
std::vector<XAxisOption> ListXAxisOptions(std::string_view default_label,
                                          std::string_view default_unit,
                                          std::span<const XYMeasuredNode> nodes,
                                          std::span<const XYMeasuredCurrent> currents,
                                          std::span<const XYMathTrace> math);
XAxisSelection ResolveXAxisSelection(const XAxisSelection &selection, std::span<const XAxisOption> options);
XAxisOption FindXAxisOption(const XAxisSelection &selection, std::span<const XAxisOption> options);

// Dataset
XYPlotData BuildXYPlotData(const Core::Transient &transient,
                           const XAxisSelection &selection,
                           std::span<const XYMeasuredNode> nodes,
                           std::span<const XYMeasuredCurrent> currents,
                           std::span<const XYMathTrace> math);
XYPlotData BuildXYPlotData(const Core::DCSweep &sweep,
                           const XAxisSelection &selection,
                           std::span<const XYMeasuredNode> nodes,
                           std::span<const XYMeasuredCurrent> currents,
                           std::span<const std::vector<XYMathTrace>> math);
std::vector<XYTraceRange> ListXYTraceRanges(const XYPlotData &data);
std::string FormatXYBound(std::optional<double> value, std::string_view unit);

// Export
ExportFigure BuildXYExportFigure(const XYPlotData &data, const std::optional<ExportRange> &x_range = std::nullopt);

} // namespace GUI

#endif // IMCSIM_XY_PLOT_H
