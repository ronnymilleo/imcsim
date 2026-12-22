/**
 * @file    reference_traces.cpp
 * @brief   Pinned reference trace snapshots for comparing Transient, AC sweep and DC sweep runs.
 */

#include "plots/reference_traces.h"

#include "base/node_colors.h"
#include "plots/math_channels.h"
#include "plots/plot_figures.h"
#include "schematic/probing.h"
#include <algorithm>
#include <cstddef>
#include <format>

namespace GUI {

namespace {

std::size_t GetCurvePointCount(const Core::DCSweepCurve &curve) {
    if (curve.NodeVoltages.size() > 1) {
        return curve.NodeVoltages[1].size();
    }
    if (!curve.Currents.empty()) {
        return curve.Currents.front().Values.size();
    }
    return 0;
}

std::vector<double> CopyPrefix(const std::vector<double> &values, const std::size_t count) {
    const std::size_t clipped = std::min(values.size(), count);
    return {values.begin(), values.begin() + static_cast<std::ptrdiff_t>(clipped)};
}

void AppendMeasuredSeries(const std::vector<std::vector<double>> &node_values,
                          const std::vector<Core::ComponentTrace> &currents,
                          Schematic &schematic,
                          const std::string &voltage_unit,
                          const std::string &current_unit,
                          const std::string &label_suffix,
                          const std::vector<int> &excluded_nodes,
                          const std::size_t max_points,
                          std::vector<ReferenceSeries> &out) {
    const Measurements &measurements = schematic.GetMeasurements();
    for (std::size_t node = 1; node < node_values.size(); ++node) {
        const int node_index = static_cast<int>(node);
        if (!measurements.IsVoltageMeasured(node_index) || std::ranges::contains(excluded_nodes, node_index)) {
            continue;
        }
        out.push_back({.Label = GetVoltageLabel(schematic.GetConnectivity(), node_index) + label_suffix,
                       .Values = CopyPrefix(node_values[node], max_points),
                       .Axis = ImAxis_Y1,
                       .Color = GetNodeColor(node_index),
                       .Unit = voltage_unit});
    }
    for (std::size_t index = 0; index < currents.size(); ++index) {
        const Core::ComponentTrace &current = currents[index];
        if (!measurements.IsCurrentMeasured(current.Name)) {
            continue;
        }
        out.push_back({.Label = std::format("I({}){}", current.Name, label_suffix),
                       .Values = CopyPrefix(current.Values, max_points),
                       .Axis = ImAxis_Y2,
                       .Color = GetCurrentColor(index),
                       .Unit = current_unit});
    }
}

void AppendMathSeries(const std::vector<MathTrace> &math,
                      const std::string &label_suffix,
                      const std::string *unit_override,
                      const std::size_t max_points,
                      std::vector<ReferenceSeries> &out) {
    for (const MathTrace &trace : math) {
        out.push_back({.Label = trace.Label + label_suffix,
                       .Values = CopyPrefix(trace.Values, max_points),
                       .Axis = trace.Axis,
                       .Color = trace.Color,
                       .Unit = unit_override != nullptr ? *unit_override : trace.Unit});
    }
}

} // namespace

/**
 * @brief   Captures the currently measured analog traces and math channels of a transient run.
 * @param[in] transient       Transient result whose samples are copied.
 * @param[in] math            Evaluated math channels matching the transient.
 * @param[in] schematic       Schematic supplying measured flags and net names.
 * @param[in] excluded_nodes  Node numbers omitted from the analog plot, such as logic lane signals.
 * @return  The captured snapshot, or no value when there are no samples or no measured or math traces.
 * @note    Needs an ImPlot context when currents are measured.
 */
std::optional<SinglePlotReference> CaptureTransientReference(const Core::Transient &transient,
                                                             const std::vector<MathTrace> &math,
                                                             Schematic &schematic,
                                                             const std::vector<int> &excluded_nodes) {
    if (transient.Times.empty()) {
        return std::nullopt;
    }
    SinglePlotReference reference;
    reference.Xs = transient.Times;
    const std::size_t count = reference.Xs.size();
    AppendMeasuredSeries(transient.NodeVoltages,
                         transient.Currents,
                         schematic,
                         "V",
                         "A",
                         "",
                         excluded_nodes,
                         count,
                         reference.Series);
    AppendMathSeries(math, "", nullptr, count, reference.Series);
    if (reference.Series.empty()) {
        return std::nullopt;
    }
    reference.ThirdAxisUnit = ThirdAxisUnit(math);
    return reference;
}

/**
 * @brief   Captures the currently measured magnitude and phase traces and math channels of an AC sweep.
 * @param[in] sweep      AC sweep result whose frequencies, magnitudes and phases are copied.
 * @param[in] math       Evaluated complex math channels matching the sweep.
 * @param[in] schematic  Schematic supplying measured flags and net names.
 * @return  The captured Bode snapshot, or no value when there are no frequencies or no measured or math traces.
 * @note    Needs an ImPlot context when currents are measured.
 */
std::optional<BodeReference>
CaptureACSweepReference(const Core::ACSweep &sweep, const ACMathTraces &math, Schematic &schematic) {
    if (sweep.Frequencies.empty()) {
        return std::nullopt;
    }
    BodeReference reference;
    reference.Frequencies = sweep.Frequencies;
    const std::size_t count = reference.Frequencies.size();
    const std::string magnitude_unit = " dB";
    const std::string phase_unit = " deg";
    AppendMeasuredSeries(sweep.NodeMagnitudesDecibels,
                         sweep.CurrentMagnitudesDecibels,
                         schematic,
                         magnitude_unit,
                         magnitude_unit,
                         "",
                         {},
                         count,
                         reference.Magnitudes);
    AppendMathSeries(math.Magnitudes, "", &magnitude_unit, count, reference.Magnitudes);
    AppendMeasuredSeries(sweep.NodePhasesDegrees,
                         sweep.CurrentPhasesDegrees,
                         schematic,
                         phase_unit,
                         phase_unit,
                         "",
                         {},
                         count,
                         reference.Phases);
    AppendMathSeries(math.Phases, "", &phase_unit, count, reference.Phases);
    if (reference.Magnitudes.empty() && reference.Phases.empty()) {
        return std::nullopt;
    }
    reference.ThirdAxisUnit = ThirdAxisUnit(math.Magnitudes);
    return reference;
}

/**
 * @brief   Captures the currently measured traces and math channels across every curve of a DC sweep.
 * @param[in] sweep      DC sweep result whose swept values and curves are copied.
 * @param[in] math       Evaluated math channels, one list per curve of the sweep.
 * @param[in] schematic  Schematic supplying measured flags and net names.
 * @return  The captured snapshot, or no value when there are no swept values, curves, or measured or math traces.
 * @note    Needs an ImPlot context when currents are measured.
 */
std::optional<SinglePlotReference> CaptureDCSweepReference(const Core::DCSweep &sweep,
                                                           const std::vector<std::vector<MathTrace>> &math,
                                                           Schematic &schematic) {
    if (sweep.SweptValues.empty() || sweep.Curves.empty()) {
        return std::nullopt;
    }
    SinglePlotReference reference;
    reference.Xs = sweep.SweptValues;
    const bool stepped = !sweep.SteppedSource.empty();
    for (std::size_t curve_index = 0; curve_index < sweep.Curves.size(); ++curve_index) {
        const Core::DCSweepCurve &curve = sweep.Curves[curve_index];
        const std::size_t points = std::min(GetCurvePointCount(curve), reference.Xs.size());
        const std::string suffix = stepped ? " at " + FormatStepLabel(sweep, curve) : "";
        AppendMeasuredSeries(curve.NodeVoltages,
                             curve.Currents,
                             schematic,
                             "V",
                             "A",
                             suffix,
                             {},
                             points,
                             reference.Series);
        if (curve_index < math.size()) {
            AppendMathSeries(math[curve_index], suffix, nullptr, points, reference.Series);
        }
    }
    if (reference.Series.empty()) {
        return std::nullopt;
    }
    reference.ThirdAxisUnit = math.empty() ? std::string{} : ThirdAxisUnit(math.front());
    return reference;
}

/**
 * @brief   Clears the pinned Transient reference snapshot.
 * @param[in,out] references  Reference collection to update.
 */
void ClearTransientReference(PinnedReferenceTraces &references) {
    references.Transient.reset();
}

/**
 * @brief   Clears the pinned AC sweep reference snapshot.
 * @param[in,out] references  Reference collection to update.
 */
void ClearACSweepReference(PinnedReferenceTraces &references) {
    references.ACSweep.reset();
}

/**
 * @brief   Clears the pinned DC sweep reference snapshot.
 * @param[in,out] references  Reference collection to update.
 */
void ClearDCSweepReference(PinnedReferenceTraces &references) {
    references.DCSweep.reset();
}

/**
 * @brief   Clears all pinned reference snapshots across Transient, AC sweep and DC sweep.
 * @param[in,out] references  Reference collection to clear.
 */
void ClearAllReferences(PinnedReferenceTraces &references) {
    ClearTransientReference(references);
    ClearACSweepReference(references);
    ClearDCSweepReference(references);
}

/**
 * @brief   Tells whether any pinned series in a list targets the given Y axis.
 * @param[in] series  Reference series list to inspect.
 * @param[in] axis    Target ImPlot Y axis.
 * @return  True when at least one series uses that axis.
 */
bool HasReferenceOnAxis(const std::vector<ReferenceSeries> &series, const ImAxis axis) {
    return std::ranges::any_of(series, [axis](const ReferenceSeries &entry) { return entry.Axis == axis; });
}

/**
 * @brief   Formats a pinned trace label with the standard legend suffix.
 * @param[in] label  Base trace label, such as "V(out)" or "I(R1)".
 * @return  Label with " (ref)" appended.
 */
std::string FormatReferenceLabel(const std::string_view label) {
    return std::format("{}{}", label, REFERENCE_LABEL_SUFFIX);
}

} // namespace GUI
