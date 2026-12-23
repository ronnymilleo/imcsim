/**
 * @file    dc_sweep_tab.cpp
 * @brief   The DC sweep tab of the Output window: the measured traces against the swept source, and their statistics.
 */

#include "windows/output_tabs/dc_sweep_tab.h"

#include "base/export_color.h"
#include "base/node_colors.h"
#include "base/value_field.h"
#include "implot.h"
#include "plots/plot_figures.h"
#include "plots/plot_helpers.h"
#include "plots/statistics_table.h"
#include "results/parameter_step.h"
#include "results/trace_statistics.h"
#include "schematic/probing.h"
#include "spice/spice_value.h"
#include "windows/output_tabs/cursor_widgets.h"
#include "windows/output_tabs/plot_widgets.h"
#include "windows/output_tabs/statistics_widgets.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <string_view>

namespace GUI {

namespace {

/// Width of the X-axis selector combo box, in font sizes.
constexpr float X_AXIS_COMBO_WIDTH = 10.0f;

XYValueAxis ToXYValueAxis(const ImAxis axis) {
    switch (axis) {
    case ImAxis_Y1:
        return XYValueAxis::Y1;
    case ImAxis_Y2:
        return XYValueAxis::Y2;
    default:
        return XYValueAxis::Y3;
    }
}

ImAxis ToImAxis(const XYValueAxis axis) {
    switch (axis) {
    case XYValueAxis::Y1:
        return ImAxis_Y1;
    case XYValueAxis::Y2:
        return ImAxis_Y2;
    case XYValueAxis::Y3:
    default:
        return ImAxis_Y3;
    }
}

std::vector<XYMeasuredNode> ListXYNodes(const Core::DCSweep &sweep, Schematic &schematic) {
    std::vector<XYMeasuredNode> nodes;
    if (sweep.Curves.empty()) {
        return nodes;
    }
    for (const int node : ListMeasuredNodes(sweep.Curves.front().NodeVoltages.size(), schematic)) {
        nodes.push_back({.Node = node,
                         .Label = GetVoltageLabel(schematic.GetConnectivity(), node),
                         .Color = ToExportColor(GetNodeColor(node))});
    }
    return nodes;
}

std::vector<XYMeasuredCurrent> ListXYCurrents(const Core::DCSweep &sweep, const Schematic &schematic) {
    std::vector<XYMeasuredCurrent> measured;
    if (sweep.Curves.empty()) {
        return measured;
    }
    const std::vector<Core::ComponentTrace> &currents = sweep.Curves.front().Currents;
    for (std::size_t index = 0; index < currents.size(); ++index) {
        const std::string &name = currents[index].Name;
        if (schematic.GetMeasurements().IsCurrentMeasured(name)) {
            measured.push_back(
                {.Name = name, .Label = std::format("I({})", name), .Color = ToExportColor(GetCurrentColor(index))});
        }
    }
    return measured;
}

std::vector<std::vector<XYMathTrace>> ToXYMathCurves(const std::vector<std::vector<MathTrace>> &math) {
    std::vector<std::vector<XYMathTrace>> curves;
    curves.reserve(math.size());
    for (const std::vector<MathTrace> &curve_math : math) {
        std::vector<XYMathTrace> converted;
        converted.reserve(curve_math.size());
        for (const MathTrace &trace : curve_math) {
            converted.push_back({.Label = trace.Label,
                                 .Unit = trace.Unit,
                                 .Axis = ToXYValueAxis(trace.Axis),
                                 .Color = ToExportColor(trace.Color),
                                 .Values = trace.Values});
        }
        curves.push_back(std::move(converted));
    }
    return curves;
}

ShownTraces BuildXYShownTraces(const std::vector<XYMeasuredNode> &nodes,
                               const std::vector<XYMeasuredCurrent> &currents,
                               const std::vector<MathTrace> &first_math,
                               const XAxisSelection &resolved,
                               std::vector<MathTrace> &remaining_math) {
    ShownTraces shown;
    const auto *x_node = std::get_if<NodeVoltageXAxis>(&resolved);
    for (const XYMeasuredNode &node : nodes) {
        if (x_node == nullptr || x_node->Node != node.Node) {
            shown.Nodes.push_back(node.Node);
        }
    }
    const auto *x_current = std::get_if<ComponentCurrentXAxis>(&resolved);
    for (const XYMeasuredCurrent &current : currents) {
        if (x_current == nullptr || x_current->Name != current.Name) {
            shown.Currents.push_back(current.Name);
        }
    }
    const auto *x_math = std::get_if<MathChannelXAxis>(&resolved);
    remaining_math.clear();
    for (const MathTrace &trace : first_math) {
        if (x_math == nullptr || x_math->Label != trace.Label) {
            remaining_math.push_back(trace);
            shown.MathLabels.push_back(trace.Label + trace.Unit);
        }
    }
    return shown;
}

std::vector<XAxisOption> ListSweepXAxisOptions(const Core::DCSweep &sweep,
                                               const std::vector<XYMeasuredNode> &nodes,
                                               const std::vector<XYMeasuredCurrent> &currents,
                                               const std::vector<std::vector<XYMathTrace>> &math) {
    const std::string_view default_label = sweep.SweptSource.empty() ? "Sweep" : std::string_view(sweep.SweptSource);
    const std::span<const XYMathTrace> first_math = math.empty() ? std::span<const XYMathTrace>{} : math.front();
    return ListXAxisOptions(default_label, sweep.SweptUnit, nodes, currents, first_math);
}

void DrawXAxisCombo(XAxisSelection &selection, const std::vector<XAxisOption> &options) {
    const XAxisOption current = FindXAxisOption(selection, options);
    DrawFieldLabel("X axis");
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * X_AXIS_COMBO_WIDTH);
    if (ImGui::BeginCombo("##x_axis", current.Label.c_str())) {
        for (std::size_t index = 0; index < options.size(); ++index) {
            ImGui::PushID(static_cast<int>(index));
            const bool is_selected = options[index].Selection == selection;
            if (ImGui::Selectable(options[index].Label.c_str(), is_selected)) {
                selection = options[index].Selection;
            }
            if (is_selected) {
                ImGui::SetItemDefaultFocus();
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip(
        "Choose the swept source for normal sweep curves, or a trace for XY / I-V / hysteresis plots");
}

/**
 * @brief   Tells whether a pinned DC sweep reference has a series on the given axis.
 * @param[in] reference  Pinned reference snapshot, or null when none is pinned.
 * @param[in] axis       Plot axis to check.
 * @return  True when the reference is present and carries at least one series on @p axis.
 */
bool HasReferenceAxis(const SinglePlotReference *const reference, const ImAxis axis) {
    return reference != nullptr && HasReferenceOnAxis(reference->Series, axis);
}

/**
 * @brief   Draws the explanatory note above a stepped or Monte Carlo DC sweep plot.
 * @param[in] sweep  DC sweep being plotted.
 * @param[in] is_xy  True when plotting in XY mode, which omits step spread annotations.
 */
void DrawSteppedSweepNote(const Core::DCSweep &sweep, const bool is_xy) {
    if (sweep.SteppedSource.empty()) {
        return;
    }
    std::string note;
    if (sweep.SteppedSource == MONTE_CARLO_PARAMETER) {
        note = is_xy ? "One curve per Monte Carlo run"
                     : "One curve per Monte Carlo run, the nominal one first, labeled where the curves part most";
    } else {
        note = is_xy
                 ? std::format("One curve per value of {}", sweep.SteppedSource)
                 : std::format("One curve per value of {}, labeled where the curves part most", sweep.SteppedSource);
    }
    ImGui::TextDisabled("%s", note.c_str());
}

/**
 * @brief   Configures the axes of the DC sweep plot and draws any pinned reference overlay.
 * @param[in] sweep          DC sweep being plotted.
 * @param[in] first_math     Math channels of the first curve, used to determine auxiliary axes.
 * @param[in] show_currents  Whether measured currents use the secondary axis.
 * @param[in] reference      Pinned reference snapshot, or null when none is pinned.
 * @param[in] schematic      Schematic providing measured-voltage state.
 */
void SetupDCPlotAxes(const Core::DCSweep &sweep,
                     const std::vector<MathTrace> &first_math,
                     const bool show_currents,
                     const SinglePlotReference *const reference,
                     const Schematic &schematic) {
    const Core::DCSweepCurve &first_curve = sweep.Curves.front();
    const bool has_ref_y1 = HasReferenceAxis(reference, ImAxis_Y1);
    const bool has_ref_y2 = HasReferenceAxis(reference, ImAxis_Y2);
    const bool has_ref_y3 = HasReferenceAxis(reference, ImAxis_Y3);
    const bool has_voltages =
        HasMeasuredVoltage(first_curve.NodeVoltages.size(), schematic) || UsesAxis(first_math, ImAxis_Y1) || has_ref_y1;
    const bool has_other_axes = show_currents || !first_math.empty() || has_ref_y2 || has_ref_y3;
    ImPlot::SetupAxes(sweep.SweptSource.c_str(),
                      "Voltage",
                      ImPlotAxisFlags_None,
                      VoltageAxisFlags(has_voltages, has_other_axes));
    ImPlot::SetupAxisFormat(ImAxis_X1, FormatAxisValue, const_cast<char *>(sweep.SweptUnit.c_str()));
    ImPlot::SetupAxisFormat(ImAxis_Y1, FormatAxisValue, const_cast<char *>("V"));
    if (show_currents) {
        ImPlot::SetupAxis(ImAxis_Y2, "Current", ImPlotAxisFlags_AuxDefault);
        ImPlot::SetupAxisFormat(ImAxis_Y2, FormatAxisValue, const_cast<char *>("A"));
    }
    const std::string third_unit = ThirdAxisUnit(first_math);
    SetupMathAxes(first_math, show_currents, third_unit);
    if (reference != nullptr && !reference->Series.empty()) {
        SetupReferenceAxes(reference->Series,
                           show_currents || UsesAxis(first_math, ImAxis_Y2),
                           UsesAxis(first_math, ImAxis_Y3),
                           reference->ThirdAxisUnit);
        PlotReferenceSeries(reference->Xs, reference->Series);
    }
}

/**
 * @brief   The number of points a curve holds, which a streamed or stopped sweep may leave partial.
 * @param[in] curve  One curve of the sweep.
 * @return  The points of its first non-ground node voltage, or of its first current when there is no such node.
 */
std::size_t CurvePointCount(const Core::DCSweepCurve &curve) {
    if (curve.NodeVoltages.size() > 1) {
        return curve.NodeVoltages[1].size();
    }
    if (!curve.Currents.empty()) {
        return curve.Currents.front().Values.size();
    }
    return 0;
}

/**
 * @brief   Plots all curves of the DC sweep along with their optional currents and math channels.
 * @param[in] sweep          DC sweep being plotted.
 * @param[in] math           Math channels per curve.
 * @param[in] show_currents  Whether measured currents are plotted.
 * @param[in] schematic      Schematic providing trace selection and naming.
 * @return  The plotted traces, for cursor readout.
 */
std::vector<PlottedTrace> PlotSweepCurves(const Core::DCSweep &sweep,
                                          const std::vector<std::vector<MathTrace>> &math,
                                          const bool show_currents,
                                          Schematic &schematic) {
    const bool is_stepped = !sweep.SteppedSource.empty();
    std::vector<PlottedTrace> plotted;
    for (std::size_t curve_index = 0; curve_index < sweep.Curves.size(); ++curve_index) {
        const Core::DCSweepCurve &curve = sweep.Curves[curve_index];
        // A streamed or stopped sweep carries partial curves: plot only the points the curve has, not the whole axis
        const std::size_t points = std::min(CurvePointCount(curve), sweep.SweptValues.size());
        const std::vector<double> xs(sweep.SweptValues.begin(),
                                     sweep.SweptValues.begin() + static_cast<std::ptrdiff_t>(points));
        const std::string suffix = is_stepped ? " at " + FormatStepLabel(sweep, curve) : "";
        PlotNodes(xs, curve.NodeVoltages, schematic, "V", suffix, plotted);
        if (show_currents) {
            PlotCurrents(xs, curve.Currents, schematic, "A", suffix, plotted);
        }
        if (curve_index < math.size()) {
            PlotMath(xs, math[curve_index], suffix, plotted);
        }
    }
    return plotted;
}

/**
 * @brief   Labels every curve of each shown trace with the value of the stepped source, so the curves of a family tell
 *          apart.
 * @details The labels of a trace go where its curves are furthest apart, which is the end for most traces but the peak
 *          for a derivative, whose curves all end near zero. Each label sits on the axis of its curve.
 */
void LabelCurves(const Core::DCSweep &sweep,
                 Schematic &schematic,
                 const bool show_currents,
                 const std::vector<std::vector<MathTrace>> &math) {
    const ImVec4 color = ImGui::GetStyleColorVec4(ImGuiCol_PopupBg);
    for (const CurveFamily &family : ListCurveFamilies(sweep, schematic, show_currents, math)) {
        const std::size_t sample = FindWidestSpread(family.Curves);
        if (sample >= sweep.SweptValues.size() || !CurvesDiffer(family.Curves, sample)) {
            continue;
        }
        ImPlot::SetAxes(ImAxis_X1, family.Axis);
        // Labels closer than a line of text to one already drawn are skipped, so none is drawn over another
        std::vector<float> drawn;
        for (std::size_t curve = 0; curve < family.Curves.size(); ++curve) {
            if (sample >= family.Curves[curve]->size()) {
                continue;
            }
            const double y = (*family.Curves[curve])[sample];
            if (!std::isfinite(y)) {
                continue;
            }
            const float pixel_y = ImPlot::PlotToPixels(sweep.SweptValues[sample], y).y;
            if (std::ranges::any_of(drawn, [pixel_y](const float other) {
                    return std::abs(other - pixel_y) < ImGui::GetFontSize();
                })) {
                continue;
            }
            drawn.push_back(pixel_y);
            ImPlot::Annotation(sweep.SweptValues[sample],
                               y,
                               color,
                               ImVec2(4.0f, 0.0f),
                               true,
                               "%s",
                               FormatStepLabel(sweep, sweep.Curves[curve]).c_str());
        }
    }
    ImPlot::SetAxes(ImAxis_X1, ImAxis_Y1);
}

void DrawEmptyDCSweepState(std::optional<SinglePlotReference> *reference) {
    ImGui::TextDisabled("No DC sweep for the current circuit; pick it beside Run in the editor");
    if (reference == nullptr || !reference->has_value()) {
        return;
    }
    const ReferenceAction action = DrawReferenceControls(false, true);
    ImGui::SameLine();
    ImGui::TextDisabled("Pinned reference kept; run again to compare");
    if (action == ReferenceAction::CLEAR) {
        reference->reset();
    }
}

struct DCSweepHeaderState {
    bool IsEmpty = false;
    bool CanPin = false;
    bool HasReference = false;
    bool IsXY = false;
};

ReferenceAction DrawDCSweepHeader(XAxisSelection &selection,
                                  const std::vector<XAxisOption> &options,
                                  const DCSweepHeaderState &state,
                                  PlotCursors &cursors) {
    const float right_edge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
    if (state.IsEmpty) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", NOTHING_MEASURED);
        ImGui::SameLine(0.0f, ImGui::GetFontSize());
    }
    DrawXAxisCombo(selection, options);
    const float gap = ImGui::GetFontSize();
    if (ImGui::GetCursorPosX() + gap + GetReferenceControlsWidth() <= right_edge) {
        ImGui::SameLine(0.0f, gap);
    } else {
        ImGui::NewLine();
    }
    const ReferenceAction action = DrawReferenceControls(state.CanPin, state.HasReference);
    if (!state.IsXY) {
        DrawCursorToggle(cursors, right_edge);
    }
    return action;
}

void ApplyDCSweepReferenceAction(const ReferenceAction action,
                                 const bool is_xy,
                                 const Core::DCSweep &dc_sweep,
                                 const std::vector<std::vector<MathTrace>> &math,
                                 Schematic &schematic,
                                 std::optional<SinglePlotReference> *reference) {
    if (reference == nullptr) {
        return;
    }
    if (action == ReferenceAction::CLEAR) {
        reference->reset();
    } else if (!is_xy && action == ReferenceAction::PIN) {
        *reference = CaptureDCSweepReference(dc_sweep, math, schematic);
    }
}

} // namespace

/**
 * @brief   Creates the tab.
 * @param[in] schematic  Schematic that keeps the measurements and the names of nets; it must outlive the tab.
 * @param[in] results    Results whose DC sweep is shown; they must outlive the tab.
 */
DCSweepTab::DCSweepTab(Schematic &schematic, const ResultStore &results) : m_Schematic(schematic), m_Results(results) {
}

/**
 * @brief   Draws the tab: the curves of the sweep and their statistics.
 * @param[in]     frame      The math channels of each curve, and whether any trace is measured.
 * @param[in,out] reference  Pinned DC sweep reference snapshot owned by OutputWindow, or null when unavailable.
 */
void DCSweepTab::Draw(const FrameResults &frame, std::optional<SinglePlotReference> *reference) {
    const auto &dc_sweep = m_Results.GetDCSweep();
    const bool has_reference = reference != nullptr && reference->has_value();
    if (!dc_sweep) {
        DrawEmptyDCSweepState(reference);
        return;
    }
    const std::vector<XYMeasuredNode> xy_nodes = ListXYNodes(*dc_sweep, m_Schematic);
    const std::vector<XYMeasuredCurrent> xy_currents = ListXYCurrents(*dc_sweep, m_Schematic);
    const std::vector<std::vector<XYMathTrace>> xy_math = ToXYMathCurves(frame.DCSweepMath);
    const std::vector<XAxisOption> x_options = ListSweepXAxisOptions(*dc_sweep, xy_nodes, xy_currents, xy_math);
    m_XAxis = ResolveXAxisSelection(m_XAxis, x_options);
    const bool is_xy = !IsDefaultXAxis(m_XAxis);
    const bool is_empty = !frame.AnythingMeasured && (frame.DCSweepMath.empty() || frame.DCSweepMath.front().empty());
    const DCSweepHeaderState header_state{
        .IsEmpty = is_empty,
        .CanPin = reference != nullptr && !is_empty && !is_xy,
        .HasReference = has_reference,
        .IsXY = is_xy,
    };
    const SinglePlotReference *shown_reference = has_reference && !is_xy ? &**reference : nullptr;
    ReferenceAction action = ReferenceAction::NONE;
    DrawWithStatistics(
        [&] {
            action = DrawDCSweepHeader(m_XAxis, x_options, header_state, m_Cursors);
            DrawMathErrors(frame.DCSweepErrors);
            DrawPlot(*dc_sweep, frame.DCSweepMath, shown_reference);
        },
        [&] { DrawStatistics(*dc_sweep, frame.DCSweepMath); });
    ApplyDCSweepReferenceAction(action, is_xy, *dc_sweep, frame.DCSweepMath, m_Schematic, reference);
}

/**
 * @brief   Tells whether the tab has something to export.
 * @param[in] frame  The math channels of each curve, and whether any trace is measured.
 * @return  True with a DC sweep and a measured trace or a math channel.
 */
bool DCSweepTab::CanExport(const FrameResults &frame) const {
    const std::optional<Core::DCSweep> &sweep = m_Results.GetDCSweep();
    if (!sweep || sweep->Curves.empty()) {
        return false;
    }
    if (!IsDefaultXAxis(m_XAxis)) {
        const std::vector<XYMeasuredNode> xy_nodes = ListXYNodes(*sweep, m_Schematic);
        const std::vector<XYMeasuredCurrent> xy_currents = ListXYCurrents(*sweep, m_Schematic);
        const std::vector<std::vector<XYMathTrace>> xy_math = ToXYMathCurves(frame.DCSweepMath);
        const std::vector<XAxisOption> x_options = ListSweepXAxisOptions(*sweep, xy_nodes, xy_currents, xy_math);
        const XAxisSelection resolved = ResolveXAxisSelection(m_XAxis, x_options);
        if (!IsDefaultXAxis(resolved)) {
            return !BuildXYPlotData(*sweep, resolved, xy_nodes, xy_currents, xy_math).Series.empty();
        }
    }
    return frame.AnythingMeasured || (!frame.DCSweepMath.empty() && !frame.DCSweepMath.front().empty());
}

/**
 * @brief   The figure of the sweep for the export, over the visible range of the swept source or XY X axis.
 * @param[in] frame  The math channels of each curve.
 * @return  The figure, or an empty one without a DC sweep.
 */
ExportFigure DCSweepTab::BuildFigure(const FrameResults &frame) const {
    if (const std::optional<Core::DCSweep> &sweep = m_Results.GetDCSweep()) {
        if (!IsDefaultXAxis(m_XAxis) && !sweep->Curves.empty()) {
            const std::vector<XYMeasuredNode> xy_nodes = ListXYNodes(*sweep, m_Schematic);
            const std::vector<XYMeasuredCurrent> xy_currents = ListXYCurrents(*sweep, m_Schematic);
            const std::vector<std::vector<XYMathTrace>> xy_math = ToXYMathCurves(frame.DCSweepMath);
            const std::vector<XAxisOption> x_options = ListSweepXAxisOptions(*sweep, xy_nodes, xy_currents, xy_math);
            const XAxisSelection resolved = ResolveXAxisSelection(m_XAxis, x_options);
            if (!IsDefaultXAxis(resolved)) {
                const std::optional<ExportRange> x_range =
                    m_XYView.To > m_XYView.From ? std::optional(ExportRange{m_XYView.From, m_XYView.To}) : std::nullopt;
                return BuildXYExportFigure(BuildXYPlotData(*sweep, resolved, xy_nodes, xy_currents, xy_math), x_range);
            }
        }
        return BuildDCSweepFigure(*sweep, frame.DCSweepMath, m_Schematic, m_View);
    }
    return {};
}

/**
 * @brief   Every curve of a family plots under the same label, so a trace keeps one color and one legend entry.
 */
void DCSweepTab::DrawPlot(const Core::DCSweep &sweep,
                          const std::vector<std::vector<MathTrace>> &math,
                          const SinglePlotReference *reference) {
    if (sweep.Curves.empty()) {
        return;
    }
    static const std::vector<MathTrace> no_math;
    const std::vector<MathTrace> &first_math = math.empty() ? no_math : math.front();
    const bool x_changed = m_DrawnXAxis != m_XAxis;
    m_DrawnXAxis = m_XAxis;

    if (!IsDefaultXAxis(m_XAxis)) {
        const std::vector<XYMeasuredNode> xy_nodes = ListXYNodes(sweep, m_Schematic);
        const std::vector<XYMeasuredCurrent> xy_currents = ListXYCurrents(sweep, m_Schematic);
        const std::vector<std::vector<XYMathTrace>> xy_math = ToXYMathCurves(math);
        const XYPlotData xy_data = BuildXYPlotData(sweep, m_XAxis, xy_nodes, xy_currents, xy_math);
        std::vector<MathTrace> remaining_math;
        ShownTraces shown = BuildXYShownTraces(xy_nodes, xy_currents, first_math, m_XAxis, remaining_math);
        SetNextFits(m_Fit.TakeFits(m_Results.GetDCSweepVersion(), std::move(shown), x_changed), remaining_math);
        DrawSteppedSweepNote(sweep, true);
        if (xy_data.Series.empty()) {
            ImGui::TextDisabled("Measure at least one other trace to plot against %s", xy_data.XAxis.Label.c_str());
        }
        DrawXYPlot(xy_data);
        return;
    }

    const Core::DCSweepCurve &first_curve = sweep.Curves.front();
    ShownTraces shown{.Nodes = ListMeasuredNodes(first_curve.NodeVoltages.size(), m_Schematic),
                      .Currents = ListMeasuredCurrents(first_curve.Currents, m_Schematic),
                      .MathLabels = ListMathLabels(first_math)};
    const bool show_currents = !shown.Currents.empty();
    const bool has_reference = reference != nullptr && !reference->Series.empty();
    SetNextFits(m_Fit.TakeFits(m_Results.GetDCSweepVersion(), std::move(shown), x_changed), first_math);
    DrawSteppedSweepNote(sweep, false);
    if (!BeginTracePlot("##dc", ImVec2(-1.0f, PlotHeight(1)), has_reference)) {
        return;
    }
    SetupDCPlotAxes(sweep, first_math, show_currents, reference, m_Schematic);
    const std::vector<PlottedTrace> plotted = PlotSweepCurves(sweep, math, show_currents, m_Schematic);
    if (!sweep.SteppedSource.empty()) {
        LabelCurves(sweep, m_Schematic, show_currents, math);
    }
    DrawCursors(m_Cursors, false);
    DrawCursorReadout(sweep.SweptValues, sweep.SweptUnit.c_str(), false, plotted);
    const ImPlotRange view = ImPlot::GetPlotLimits().X;
    m_View = {.From = view.Min, .To = view.Max};
    ImPlot::EndPlot();
}

/**
 * @brief   Plots every step's remaining traces against the chosen X trace in XY mode.
 */
void DCSweepTab::DrawXYPlot(const XYPlotData &xy_data) {
    if (!BeginTracePlot("##dc_xy", ImVec2(-1.0f, PlotHeight(1)), false)) {
        return;
    }
    ImPlot::SetupAxes(xy_data.XAxis.Label.c_str(),
                      "Voltage",
                      ImPlotAxisFlags_None,
                      VoltageAxisFlags(xy_data.HasY1, xy_data.HasY2 || xy_data.HasY3));
    ImPlot::SetupAxisFormat(ImAxis_X1, FormatAxisValue, const_cast<char *>(xy_data.XAxis.Unit.c_str()));
    ImPlot::SetupAxisFormat(ImAxis_Y1, FormatAxisValue, const_cast<char *>("V"));
    if (xy_data.HasY2) {
        ImPlot::SetupAxis(ImAxis_Y2, "Current", ImPlotAxisFlags_AuxDefault);
        ImPlot::SetupAxisFormat(ImAxis_Y2, FormatAxisValue, const_cast<char *>("A"));
    }
    if (xy_data.HasY3) {
        ImPlot::SetupAxis(ImAxis_Y3,
                          xy_data.ThirdAxisUnit.empty() ? "Math" : xy_data.ThirdAxisUnit.c_str(),
                          ImPlotAxisFlags_AuxDefault);
        ImPlot::SetupAxisFormat(ImAxis_Y3, FormatAxisValue, const_cast<char *>(xy_data.ThirdAxisUnit.c_str()));
    }
    for (const XYSeries &series : xy_data.Series) {
        const std::size_t count = std::min(series.Xs.size(), series.Values.size());
        if (count == 0) {
            continue;
        }
        ImPlot::SetAxes(ImAxis_X1, ToImAxis(series.Axis));
        const ImU32 color = IM_COL32(series.Color.Red, series.Color.Green, series.Color.Blue, 255);
        if (series.Dashed) {
            PlotDashedLine(series.Label, series.Xs, series.Values, color);
        } else {
            ImPlotSpec spec;
            spec.LineColor = ImGui::ColorConvertU32ToFloat4(color);
            if (series.Heavy) {
                spec.LineWeight = MATH_LINE_WEIGHT;
            }
            spec.Flags = ImPlotLineFlags_SkipNaN;
            ImPlot::PlotLine(series.Label.c_str(),
                             series.Xs.data(),
                             series.Values.data(),
                             static_cast<int>(count),
                             spec);
        }
    }
    ImPlot::SetAxes(ImAxis_X1, ImAxis_Y1);
    const ImPlotRange view = ImPlot::GetPlotLimits().X;
    m_XYView = {.From = view.Min, .To = view.Max};
    ImPlot::EndPlot();
}

/**
 * @brief   Like the measurements of a curve tracer: for every shown trace, its value at each cursor with the change and
 *          slope between them, and its extremes and mean over the span; or min/max bounds in XY mode.
 * @details A stepped sweep lists every curve, named by its step value.
 */
void DCSweepTab::DrawStatistics(const Core::DCSweep &sweep, const std::vector<std::vector<MathTrace>> &math) {
    if (sweep.Curves.empty()) {
        return;
    }
    const std::vector<XYMeasuredNode> xy_nodes = ListXYNodes(sweep, m_Schematic);
    const std::vector<XYMeasuredCurrent> xy_currents = ListXYCurrents(sweep, m_Schematic);
    const std::vector<std::vector<XYMathTrace>> xy_math = ToXYMathCurves(math);
    const std::vector<XAxisOption> x_options = ListSweepXAxisOptions(sweep, xy_nodes, xy_currents, xy_math);
    const XAxisSelection resolved = ResolveXAxisSelection(m_XAxis, x_options);
    if (!IsDefaultXAxis(resolved)) {
        DrawXYStatistics(BuildXYPlotData(sweep, resolved, xy_nodes, xy_currents, xy_math));
        return;
    }

    const PlotCursors &cursors = m_Cursors;
    const char *swept_unit = sweep.SweptUnit.c_str();
    const CursorReadings cursor_readings =
        ReadCursors(cursors, swept_unit, {ReadCursorDifference(cursors, swept_unit)});
    DrawStatisticsHeader(cursors.Shown ? "Between the cursors" : "Over the visible sweep");
    const bool show_currents = HasMeasuredCurrent(sweep.Curves.front().Currents, m_Schematic);
    const std::vector<CurveFamily> families = ListCurveFamilies(sweep, m_Schematic, show_currents, math);
    if (families.empty()) {
        ImGui::TextDisabled("Measure a trace to see its statistics");
        return;
    }
    // A column per curve: the curves of a stepped sweep are named by their step
    const bool stepped = !sweep.SteppedSource.empty();
    std::vector<PlottedTrace> columns;
    std::vector<SweptTrace> traces;
    for (const CurveFamily &family : families) {
        for (std::size_t curve = 0; curve < family.Curves.size(); ++curve) {
            const std::string label =
                stepped ? std::format("{} {}", family.Label, FormatStepLabel(sweep, sweep.Curves[curve]))
                        : family.Label;
            columns.push_back({label, family.Curves[curve], family.Unit, family.Color});
            traces.push_back({.Values = *family.Curves[curve], .Unit = family.Unit});
        }
    }
    const std::vector<StatisticsRow> rows = BuildSweepStatistics(sweep.SweptValues,
                                                                 sweep.SweptUnit,
                                                                 traces,
                                                                 MeasuredSpan(cursors, m_View),
                                                                 GetShownCursors(cursors));
    DrawTraceTable("sweep_statistics", columns, rows, cursor_readings);
}

/**
 * @brief   Shows a clean min/max readout for the X trace and every Y trace across steps in XY mode.
 */
void DCSweepTab::DrawXYStatistics(const XYPlotData &xy_data) const {
    const std::string header = std::format("XY range (X: {})", xy_data.XAxis.Label);
    DrawStatisticsHeader(header.c_str());
    const std::vector<XYTraceRange> ranges = ListXYTraceRanges(xy_data);
    std::vector<PlottedTrace> columns;
    StatisticsRow min_row{.Name = "Min", .Cells = {}};
    StatisticsRow max_row{.Name = "Max", .Cells = {}};
    for (const XYTraceRange &range : ranges) {
        const ImU32 color = IM_COL32(range.Color.Red, range.Color.Green, range.Color.Blue, 255);
        columns.push_back({range.Label, nullptr, range.Unit.c_str(), color});
        min_row.Cells.push_back({.Text = FormatXYBound(range.Min, range.Unit), .Tooltip = {}});
        max_row.Cells.push_back({.Text = FormatXYBound(range.Max, range.Unit), .Tooltip = {}});
    }
    DrawTraceTable("xy_sweep_statistics", columns, {std::move(min_row), std::move(max_row)}, {});
}

} // namespace GUI
