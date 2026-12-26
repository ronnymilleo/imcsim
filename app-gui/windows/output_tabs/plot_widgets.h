/**
 * @file    plot_widgets.h
 * @brief   What the tabs of the Output window share to draw their plots: axes, traces, math channels and the markers of
 * poles and zeros.
 */

#ifndef IMCSIM_PLOT_WIDGETS_H
#define IMCSIM_PLOT_WIDGETS_H

#include "imgui.h"
#include "implot.h"
#include "plots/math_channels.h"
#include "plots/plot_types.h"
#include "plots/reference_traces.h"
#include "plots/statistics_table.h"
#include "plots/trace_decimation.h"
#include "plots/trace_fit_state.h"
#include "results/playback.h"
#include "schematic/schematic.h"
#include "simulation/simulation_results.h"
#include <cstddef>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace GUI {

/// In font sizes, so the layout follows the DPI scale.
inline constexpr float MIN_PLOT_HEIGHT = 12.0f;
/// Math channels, and the noise at the output, are drawn with a heavier line than the traces they come from.
inline constexpr float MATH_LINE_WEIGHT = 2.0f;
/// A new result starts with empty plots until the user picks what to measure.
inline constexpr const char *NOTHING_MEASURED =
    "Nothing is measured yet: pick nodes and parts with Probe in the editor, or check traces in the list";

/**
 * @enum    ReferenceAction
 * @brief   Action triggered by the compact Pin ref / Clear ref buttons on a plot header.
 */
enum class ReferenceAction {
    NONE,
    PIN,
    CLEAR
};

/**
 * @struct  PlottedTrace
 * @brief   A trace drawn in a plot, kept so the cursor readout can list its value at any sample.
 */
struct PlottedTrace {
    std::string Label;
    const std::vector<double> *Values;
    const char *Unit;
    ImU32 Color;
    /// Set for the lane of a logic signal, whose readout gives its logic state too.
    std::optional<double> LogicLevel = std::nullopt;
};

// Plots
int FormatAxisValue(double value, char *buffer, int size, void *unit);
bool BeginTracePlot(const char *id, ImVec2 size, bool has_legend = false);
float PlotHeight(int plot_count);
ImPlotAxisFlags VoltageAxisFlags(bool has_voltages, bool has_other_traces);
void SetNextFits(const TraceFits &fits, const std::vector<MathTrace> &math = {});
void SetupLogFrequencyAxis(PlotSpan *shared_view);
std::optional<DecimatedTrace> DecimateForCurrentPlot(std::span<const double> xs, std::span<const double> ys);

// Traces
void PlotNodes(const std::vector<double> &xs,
               const std::vector<std::vector<double>> &node_values,
               Schematic &schematic,
               const char *unit,
               const std::string &suffix,
               std::vector<PlottedTrace> &plotted,
               const std::vector<int> &excluded = {});
void PlotDashedLine(const std::string &label,
                    const std::vector<double> &xs,
                    const std::vector<double> &ys,
                    ImU32 color);
void PlotCurrents(const std::vector<double> &xs,
                  const std::vector<Core::ComponentTrace> &currents,
                  const Schematic &schematic,
                  const char *unit,
                  const std::string &suffix,
                  std::vector<PlottedTrace> &plotted);
bool HasMeasuredVoltage(std::size_t node_count, const Schematic &schematic);
std::vector<int>
ListMeasuredNodes(std::size_t node_count, const Schematic &schematic, const std::vector<int> &excluded = {});
std::vector<std::string> ListMeasuredCurrents(const std::vector<Core::ComponentTrace> &currents,
                                              const Schematic &schematic);
std::vector<PlottedTrace> ListTraces(const std::vector<std::vector<double>> &node_values,
                                     const std::vector<Core::ComponentTrace> &currents,
                                     Schematic &schematic,
                                     const char *voltage_unit,
                                     const char *current_unit);

// Math channels
void SetupMathAxes(const std::vector<MathTrace> &math, bool current_axis_ready, const std::string &third_unit);
void FitMathAxes(const std::vector<MathTrace> &math);
PlottedTrace ToPlottedTrace(const MathTrace &trace, const char *unit = nullptr);
void PlotMath(const std::vector<double> &xs,
              const std::vector<MathTrace> &math,
              const std::string &suffix,
              std::vector<PlottedTrace> &plotted,
              const char *readout_unit = nullptr);
void DrawMathErrors(const std::vector<std::string> &errors);

// Reference traces
float GetReferenceControlsWidth();
ReferenceAction DrawReferenceControls(bool can_pin, bool has_reference);
void SetupReferenceAxes(const std::vector<ReferenceSeries> &series,
                        bool current_axis_ready,
                        bool third_axis_ready,
                        const std::string &third_unit);
void PlotReferenceSeries(const std::vector<double> &xs, const std::vector<ReferenceSeries> &series);

// Poles and zeros
ImVec4 GetPoleZeroColor(bool is_pole, bool is_right_half_plane);
void DrawRootMarkers(const Core::PoleZero &result, bool has_labels);

// Lists
std::optional<bool> DrawAllNoneButtons(const char *id);

} // namespace GUI

#endif // IMCSIM_PLOT_WIDGETS_H
