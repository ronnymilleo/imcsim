/**
 * @file    dc_sweep_tab.cpp
 * @brief   The DC sweep tab of the Output window: the measured traces against the swept source, and their statistics.
 */

#include "windows/output_tabs/dc_sweep_tab.h"

#include "implot.h"
#include "plots/plot_figures.h"
#include "plots/plot_helpers.h"
#include "plots/statistics_table.h"
#include "results/parameter_step.h"
#include "results/trace_statistics.h"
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
 */
void DrawSteppedSweepNote(const Core::DCSweep &sweep) {
    if (sweep.SteppedSource.empty()) {
        return;
    }
    const std::string note =
        sweep.SteppedSource == MONTE_CARLO_PARAMETER
            ? std::string("One curve per Monte Carlo run, the nominal one first, labeled where "
                          "the curves part most")
            : std::format("One curve per value of {}, labeled where the curves part most", sweep.SteppedSource);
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
        ImGui::TextDisabled("No DC sweep for the current circuit; pick it beside Run in the editor");
        if (has_reference) {
            const ReferenceAction action = DrawReferenceControls(false, true);
            ImGui::SameLine();
            ImGui::TextDisabled("Pinned reference kept; run again to compare");
            if (action == ReferenceAction::CLEAR) {
                reference->reset();
            }
        }
        return;
    }
    const bool is_empty = !frame.AnythingMeasured && (frame.DCSweepMath.empty() || frame.DCSweepMath.front().empty());
    const bool can_pin = reference != nullptr && !is_empty;
    ReferenceAction action = ReferenceAction::NONE;
    DrawWithStatistics(
        [&] {
            const float right_edge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
            if (is_empty) {
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("%s", NOTHING_MEASURED);
                ImGui::SameLine(0.0f, ImGui::GetFontSize());
            }
            action = DrawReferenceControls(can_pin, has_reference);
            DrawCursorToggle(m_Cursors, right_edge);
            DrawMathErrors(frame.DCSweepErrors);
            DrawPlot(*dc_sweep, frame.DCSweepMath, has_reference ? &**reference : nullptr);
        },
        [&] { DrawStatistics(*dc_sweep, frame.DCSweepMath); });
    if (reference != nullptr) {
        if (action == ReferenceAction::CLEAR) {
            reference->reset();
        } else if (action == ReferenceAction::PIN) {
            *reference = CaptureDCSweepReference(*dc_sweep, frame.DCSweepMath, m_Schematic);
        }
    }
}

/**
 * @brief   Tells whether the tab has something to export.
 * @param[in] frame  The math channels of each curve, and whether any trace is measured.
 * @return  True with a DC sweep and a measured trace or a math channel.
 */
bool DCSweepTab::CanExport(const FrameResults &frame) const {
    return m_Results.GetDCSweep()
        && (frame.AnythingMeasured || (!frame.DCSweepMath.empty() && !frame.DCSweepMath.front().empty()));
}

/**
 * @brief   The figure of the sweep for the export, over the visible range of the swept source.
 * @param[in] frame  The math channels of each curve.
 * @return  The figure, or an empty one without a DC sweep.
 */
ExportFigure DCSweepTab::BuildFigure(const FrameResults &frame) const {
    if (const std::optional<Core::DCSweep> &sweep = m_Results.GetDCSweep()) {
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
    static const std::vector<MathTrace> no_math;
    const std::vector<MathTrace> &first_math = math.empty() ? no_math : math.front();
    const Core::DCSweepCurve &first_curve = sweep.Curves.front();
    ShownTraces shown{.Nodes = ListMeasuredNodes(first_curve.NodeVoltages.size(), m_Schematic),
                      .Currents = ListMeasuredCurrents(first_curve.Currents, m_Schematic),
                      .MathLabels = ListMathLabels(first_math)};
    const bool show_currents = !shown.Currents.empty();
    const bool has_reference = reference != nullptr && !reference->Series.empty();
    SetNextFits(m_Fit.TakeFits(m_Results.GetDCSweepVersion(), std::move(shown)), first_math);
    DrawSteppedSweepNote(sweep);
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
 * @brief   Like the measurements of a curve tracer: for every shown trace, its value at each cursor with the change and
 *          slope between them, and its extremes and mean over the span.
 * @details A stepped sweep lists every curve, named by its step value.
 */
void DCSweepTab::DrawStatistics(const Core::DCSweep &sweep, const std::vector<std::vector<MathTrace>> &math) {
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

} // namespace GUI
