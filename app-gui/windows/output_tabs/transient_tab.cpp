/**
 * @file    transient_tab.cpp
 * @brief   The Transient tab of the Output window: the traces over time, logic lanes and their statistics.
 */

#include "windows/output_tabs/transient_tab.h"

#include "analysis/run_status.h"
#include "base/export_color.h"
#include "base/node_colors.h"
#include "base/theme.h"
#include "imgui_internal.h"
#include "implot.h"
#include "plots/plot_figures.h"
#include "plots/statistics_table.h"
#include "results/trace_statistics.h"
#include "schematic/probing.h"
#include "spice/spice_value.h"
#include "windows/output_tabs/cursor_widgets.h"
#include "windows/output_tabs/logic_lane_plot.h"
#include "windows/output_tabs/plot_widgets.h"
#include "windows/output_tabs/statistics_widgets.h"
#include "windows/output_tabs/step_widgets.h"
#include "windows/speed_selector.h"
#include <algorithm>
#include <array>
#include <expected>
#include <format>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>

namespace GUI {

namespace {

/// Width of the field for the size of the window, in font sizes.
constexpr float WINDOW_SIZE_WIDTH = 6.0f;
/// The label of that field: points of the plot, not the time steps of the run, which the status bar counts.
constexpr const char *WINDOW_SIZE_LABEL = "Plot points";

/**
 * @brief   The width of the labeled field for the size of the window, at the right end of the plot header.
 */
float GetWindowSizeWidth() {
    return ImGui::CalcTextSize(WINDOW_SIZE_LABEL).x + ImGui::GetStyle().ItemSpacing.x
         + ImGui::GetFontSize() * WINDOW_SIZE_WIDTH;
}

/// How many points a pixel of dragging adds to the size of the window.
constexpr float WINDOW_SIZE_DRAG_SPEED = 20.0f;
/// Width of the X-axis selector combo box, in font sizes.
constexpr float X_AXIS_COMBO_WIDTH = 10.0f;
/// The instant of the transient shown on the schematic.
constexpr ImU32 PLAYHEAD_COLOR = IM_COL32(255, 96, 96, 255);

/**
 * @brief   The instant of the transient shown on the schematic, as a line along the plot.
 * @details Dragging it moves the instant and stops the playback, so the line stays where it was dropped.
 */
void DrawPlayhead(TransientPlayback &playback, const double from, const double to) {
    const ImVec4 color = ImGui::ColorConvertU32ToFloat4(AdaptToBackground(PLAYHEAD_COLOR));
    double time = playback.Time;
    if (ImPlot::DragLineX(2, &time, color, 1.5f, ImPlotDragToolFlags_NoFit)) {
        playback.Time = std::clamp(time, from, to);
        playback.Playing = false;
    }
}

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

std::vector<XYMeasuredNode> ListXYNodes(const std::size_t node_count, Schematic &schematic) {
    std::vector<XYMeasuredNode> nodes;
    for (const int node : ListMeasuredNodes(node_count, schematic)) {
        nodes.push_back({.Node = node,
                         .Label = GetVoltageLabel(schematic.GetConnectivity(), node),
                         .Color = ToExportColor(GetNodeColor(node))});
    }
    return nodes;
}

std::vector<XYMeasuredCurrent> ListXYCurrents(const std::vector<Core::ComponentTrace> &currents,
                                              const Schematic &schematic) {
    std::vector<XYMeasuredCurrent> measured;
    for (std::size_t index = 0; index < currents.size(); ++index) {
        const std::string &name = currents[index].Name;
        if (schematic.GetMeasurements().IsCurrentMeasured(name)) {
            measured.push_back(
                {.Name = name, .Label = std::format("I({})", name), .Color = ToExportColor(GetCurrentColor(index))});
        }
    }
    return measured;
}

std::vector<XYMathTrace> ToXYMathTraces(const std::vector<MathTrace> &math) {
    std::vector<XYMathTrace> traces;
    traces.reserve(math.size());
    for (const MathTrace &trace : math) {
        traces.push_back({.Label = trace.Label,
                          .Unit = trace.Unit,
                          .Axis = ToXYValueAxis(trace.Axis),
                          .Color = ToExportColor(trace.Color),
                          .Values = trace.Values});
    }
    return traces;
}

ShownTraces BuildXYShownTraces(const std::vector<XYMeasuredNode> &nodes,
                               const std::vector<XYMeasuredCurrent> &currents,
                               const std::vector<MathTrace> &math,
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
    for (const MathTrace &trace : math) {
        if (x_math == nullptr || x_math->Label != trace.Label) {
            remaining_math.push_back(trace);
            shown.MathLabels.push_back(trace.Label + trace.Unit);
        }
    }
    return shown;
}

float GetXAxisComboTotalWidth() {
    return ImGui::CalcTextSize("X axis").x + ImGui::GetStyle().ItemSpacing.x
         + ImGui::GetFontSize() * X_AXIS_COMBO_WIDTH;
}

void PlaceInlineOrWrap(const float next_width, const float gap, const float right_edge) {
    const float prev_end_x = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + ImGui::GetScrollX();
    if (prev_end_x + gap + next_width <= right_edge) {
        ImGui::SameLine(0.0f, gap);
    } else {
        ImGui::NewLine();
    }
}

void DrawXAxisCombo(XAxisSelection &selection, const std::vector<XAxisOption> &options) {
    const XAxisOption current = FindXAxisOption(selection, options);
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("X axis");
    ImGui::SameLine();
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
    ImGui::SetItemTooltip("Choose Time for waveform plots, or a trace to plot XY / Lissajous figures");
}

} // namespace

/**
 * @brief   Creates the tab.
 * @param[in] schematic  Schematic that keeps the measurements and the names of nets; it must outlive the tab.
 * @param[in] results    Results whose transient is shown; they must outlive the tab.
 * @param[in] controls   Runs of the analyses, to stop one from here while its plot grows; they must outlive the tab.
 * @param[in] playback   Instant of the transient shown on the schematic, drawn as a line that can be dragged, and the
 *                       window of points that plays; it must outlive the tab.
 */
TransientTab::TransientTab(Schematic &schematic,
                           ResultStore &results,
                           AnalysisControls &controls,
                           TransientPlayback &playback)
    : m_Schematic(schematic), m_Results(results), m_Controls(controls), m_Playback(playback) {
}

/**
 * @brief   Draws the tab: the step picker of a stepped run, the plots and the statistics.
 * @param[in]     frame      The window of the transient and its math channels, worked out for this frame.
 * @param[in,out] exporter   Plot exporter used by the stepped-run CSV export button, or null when unavailable.
 * @param[in,out] reference  Pinned Transient reference snapshot owned by OutputWindow, or null when unavailable.
 */
void TransientTab::Draw(const FrameResults &frame,
                        PlotExporter *exporter,
                        std::optional<SinglePlotReference> *reference) {
    const bool has_reference = reference != nullptr && reference->has_value();
    if (!frame.TransientWindow) {
        ImGui::TextDisabled("No transient for the current circuit; pick it beside Run in the editor");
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
    // One build of the circuit serves the plots and the statistics of the frame
    const LaneLayout layout = FindLaneLayout(m_Schematic, frame.TransientWindow->NodeVoltages.size(), m_ShowLogicLanes);
    const auto &full_transient = m_Results.GetTransient();
    const bool can_pin = reference != nullptr && full_transient && !full_transient->Times.empty()
                      && (frame.AnythingMeasured || !frame.TransientMath.empty());
    ReferenceAction action = ReferenceAction::NONE;
    DrawWithStatistics(
        [&] {
            DrawStepSelectors();
            if (!frame.AnythingMeasured && frame.TransientMath.empty()) {
                ImGui::TextDisabled("%s", NOTHING_MEASURED);
            }
            DrawMathErrors(frame.TransientErrors);
            // The playback bar and two-row audio audition strip sit under the plot, sharing its width
            const Core::Transient &shown = *frame.TransientWindow;
            const bool has_playback = !shown.Times.empty();
            const float controls_height = has_playback ? ImGui::GetFrameHeightWithSpacing() * 3.0f : 0.0f;
            if (ImGui::BeginChild("transient_plots", ImVec2(0.0f, -controls_height))) {
                const SinglePlotReference *active_ref = has_reference ? &**reference : nullptr;
                action = DrawPlots(shown, frame.TransientMath, frame.StepWindows, layout, can_pin, active_ref);
            }
            ImGui::EndChild();
            if (has_playback) {
                DrawPlaybackAndAudioControls(shown, frame);
            }
        },
        [&] { DrawStatistics(*frame.TransientWindow, frame.TransientMath, layout, exporter); });
    HandleReferenceAction(action, frame, layout, reference);
}

/**
 * @brief   The span the statistics measure, which the spectrum transforms too.
 * @return  The span between the cursors, or what the plot shows, or the whole run before the plot was first drawn,
 *          clipped to the run from the earlier end; an empty span without a transient.
 */
PlotSpan TransientTab::GetClippedMeasuredSpan() const {
    const auto &transient = m_Results.GetTransient();
    if (!transient || transient->Times.empty()) {
        return {};
    }
    return ClipSpanToRun(MeasuredSpan(m_Cursors, m_View),
                         {.From = transient->Times.front(), .To = transient->Times.back()});
}

/**
 * @brief   Places and shows the two vertical measurement cursors at the requested times.
 * @param[in] cursor_a  Time of cursor A in seconds.
 * @param[in] cursor_b  Time of cursor B in seconds.
 */
void TransientTab::SetCursors(const double cursor_a, const double cursor_b) {
    m_Cursors = {.Shown = true, .Placed = true, .A = cursor_a, .B = cursor_b};
}

/**
 * @brief   Selects the Transient plot X axis (Time or a measured/math trace for XY / Lissajous plotting).
 * @param[in] selection  Target XAxisSelection.
 */
void TransientTab::SetXAxis(XAxisSelection selection) {
    m_XAxis = std::move(selection);
}

/**
 * @brief   Advances active transient audio playback and synchronizes the shared playhead.
 */
void TransientTab::UpdateAudio() {
    m_Audio.Update(m_Controls.IsRunning(),
                   m_Results.GetTransientVersion(),
                   m_Results.GetTransientDataVersion(),
                   m_Playback);
}

/**
 * @brief   Stops active transient audio playback and releases its SDL audio stream.
 */
void TransientTab::StopAudio() {
    m_Audio.Stop();
}

/**
 * @brief   Reports whether the Transient tab's audio audition anti-alias filter is enabled.
 * @return  True when 8x oversampled FIR decimation filtering is enabled.
 */
bool TransientTab::IsAntiAliasFilterEnabled() const {
    return m_Audio.IsAntiAliasFilterEnabled();
}

/**
 * @brief   Returns the cabinet IR state owned by the Transient tab's audio audition strip.
 * @return  Const reference to the active CabinetIrState.
 */
const CabinetIrState &TransientTab::GetCabinetIr() const {
    return m_Audio.GetCabinetIr();
}

/**
 * @brief   Tells whether the tab has something to export.
 * @param[in] frame  The window of the transient and its math channels.
 * @return  True with a transient and a measured trace or a math channel.
 */
bool TransientTab::CanExport(const FrameResults &frame) const {
    if (!frame.TransientWindow) {
        return false;
    }
    if (!IsDefaultXAxis(m_XAxis)) {
        const std::vector<XYMeasuredNode> nodes = ListXYNodes(frame.TransientWindow->NodeVoltages.size(), m_Schematic);
        const std::vector<XYMeasuredCurrent> currents = ListXYCurrents(frame.TransientWindow->Currents, m_Schematic);
        const std::vector<XYMathTrace> math = ToXYMathTraces(frame.TransientMath);
        const std::vector<XAxisOption> options = ListXAxisOptions("Time", "s", nodes, currents, math);
        const XAxisSelection resolved = ResolveXAxisSelection(m_XAxis, options);
        if (!IsDefaultXAxis(resolved)) {
            return !BuildXYPlotData(*frame.TransientWindow, resolved, nodes, currents, math).Series.empty();
        }
    }
    return frame.AnythingMeasured || !frame.TransientMath.empty();
}

/**
 * @brief   The figure of the transient for the export.
 * @param[in] frame         The window of the transient and its math channels.
 * @param[in] is_whole_run  True for a CSV table of every point of the transient and its math channels, whatever the
 *                          window shows; false for the window as plotted.
 * @return  The figure, or an empty one without a transient.
 */
ExportFigure TransientTab::BuildFigure(const FrameResults &frame, const bool is_whole_run) const {
    static const std::vector<MathTrace> no_math;
    if (const auto &transient = m_Results.GetTransient(); is_whole_run && transient) {
        const std::vector<MathTrace> &math_traces =
            frame.WholeRunMath != nullptr ? frame.WholeRunMath->Traces : no_math;
        if (!IsDefaultXAxis(m_XAxis)) {
            const std::vector<XYMeasuredNode> nodes = ListXYNodes(transient->NodeVoltages.size(), m_Schematic);
            const std::vector<XYMeasuredCurrent> currents = ListXYCurrents(transient->Currents, m_Schematic);
            const std::vector<XYMathTrace> xy_math = ToXYMathTraces(math_traces);
            const std::vector<XAxisOption> options = ListXAxisOptions("Time", "s", nodes, currents, xy_math);
            const XAxisSelection resolved = ResolveXAxisSelection(m_XAxis, options);
            if (!IsDefaultXAxis(resolved)) {
                return BuildXYExportFigure(BuildXYPlotData(*transient, resolved, nodes, currents, xy_math));
            }
        }
        const LaneLayout layout = FindLaneLayout(m_Schematic, transient->NodeVoltages.size(), m_ShowLogicLanes);
        return BuildTransientFigure(*transient,
                                    math_traces,
                                    layout.Signals,
                                    layout.Buses,
                                    m_Schematic,
                                    m_ShowBitValues,
                                    {.From = transient->Times.front(), .To = transient->Times.back()});
    }
    if (frame.TransientWindow) {
        if (!IsDefaultXAxis(m_XAxis)) {
            const std::vector<XYMeasuredNode> nodes =
                ListXYNodes(frame.TransientWindow->NodeVoltages.size(), m_Schematic);
            const std::vector<XYMeasuredCurrent> currents =
                ListXYCurrents(frame.TransientWindow->Currents, m_Schematic);
            const std::vector<XYMathTrace> xy_math = ToXYMathTraces(frame.TransientMath);
            const std::vector<XAxisOption> options = ListXAxisOptions("Time", "s", nodes, currents, xy_math);
            const XAxisSelection resolved = ResolveXAxisSelection(m_XAxis, options);
            if (!IsDefaultXAxis(resolved)) {
                const std::optional<ExportRange> x_range =
                    m_XYView.To > m_XYView.From ? std::optional(ExportRange{m_XYView.From, m_XYView.To}) : std::nullopt;
                return BuildXYExportFigure(BuildXYPlotData(*frame.TransientWindow, resolved, nodes, currents, xy_math),
                                           x_range);
            }
        }
        const LaneLayout layout =
            FindLaneLayout(m_Schematic, frame.TransientWindow->NodeVoltages.size(), m_ShowLogicLanes);
        return BuildTransientFigure(*frame.TransientWindow,
                                    frame.TransientMath,
                                    layout.Signals,
                                    layout.Buses,
                                    m_Schematic,
                                    m_ShowBitValues,
                                    m_View);
    }
    return {};
}

/**
 * @brief   A transient that has not reached its stop time is either still running and can be stopped from here, since
 *          the Output window takes the front as its first chunk arrives, or was stopped and keeps the points it made.
 * @details A live run has no stop time to reach: stopped, it is paused, and goes on or is dropped from here.
 */
void TransientTab::DrawStepSelectors() {
    const auto &grid = m_Results.GetTransientGrid();
    if (grid) {
        ImGui::PushID("outer_step");
        if (const std::optional<std::size_t> picked =
                DrawStepSelector(grid->Parameter, grid->Unit, grid->Values, grid->Selected, "Outer step")) {
            m_Results.SelectTransientOuterStep(*picked);
        }
        ImGui::PopID();
    }
    if (const auto &steps = m_Results.GetTransientSteps()) {
        if (const std::optional<std::size_t> picked = DrawStepSelector(steps->Parameter,
                                                                       steps->Unit,
                                                                       steps->Values,
                                                                       steps->Selected,
                                                                       grid ? "Inner step" : "Shown step")) {
            m_Results.SelectTransientStep(*picked);
        }
    }
}

void TransientTab::DrawPlaybackAndAudioControls(const Core::Transient &shown, const FrameResults &frame) {
    if (DrawPlaybackBar(m_Playback, shown.Times.front(), shown.Times.back())) {
        m_Controls.SetSpeedMultiplier(m_Playback.Speed);
    }
    if (m_Playback.Playing) {
        m_Audio.Stop();
    }
    const auto &full_transient = m_Results.GetTransient();
    if (!full_transient || full_transient->Times.empty()) {
        return;
    }
    static const std::vector<MathTrace> no_math;
    const std::span<const MathTrace> math_traces =
        frame.WholeRunMath != nullptr ? std::span<const MathTrace>(frame.WholeRunMath->Traces) : no_math;
    m_Audio.Draw(*full_transient,
                 m_Results.GetTransientVersion(),
                 m_Results.GetTransientDataVersion(),
                 math_traces,
                 GetClippedMeasuredSpan(),
                 m_Controls.IsRunning(),
                 m_Schematic,
                 m_Playback);
}

void TransientTab::DrawRunControls(const Core::Transient &transient) {
    if (m_Controls.IsLive()) {
        DrawLiveRunControls(transient);
        return;
    }
    const std::string reached = std::format("simulated up to {}s of {}s",
                                            Core::FormatValue(transient.Times.back()),
                                            Core::FormatValue(m_Schematic.GetSimulationSettings().Transient.StopTime));
    if (!m_Controls.IsRunning()) {
        ImGui::TextDisabled("%s", std::format("Stopped, {}", reached).c_str());
        return;
    }
    ImGui::BeginDisabled(m_Controls.IsStopping());
    if (ImGui::Button("Stop")) {
        m_Controls.StopRun();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("%s", std::format("{}, {}", m_Controls.IsStopping() ? "Stopping" : "Running", reached).c_str());
}

/**
 * @brief   Stop pauses a live run, which then goes on with Continue or ends with Discard.
 */
void TransientTab::DrawLiveRunControls(const Core::Transient &transient) {
    const bool is_paused = m_Controls.IsLivePaused();
    ImGui::BeginDisabled(m_Controls.IsStopping());
    if (ImGui::Button(is_paused ? "Continue" : "Stop")) {
        if (is_paused) {
            m_Controls.ContinueLive();
        } else {
            m_Controls.StopRun();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Discard")) {
        m_Controls.DiscardLive();
    }
    ImGui::SameLine();
    if (DrawSpeedSelector("##live_tab_speed", m_Playback.Speed, "Live simulation speed")) {
        m_Controls.SetSpeedMultiplier(m_Playback.Speed);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextDisabled("%s", is_paused ? "Live, paused, simulated up to " : "Live, simulated up to ");
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::PushFont(GetMonospaceFont(), 0.0f);
    ImGui::TextDisabled("%s", FormatLiveTime(transient.Times.back()).c_str());
    ImGui::PopFont();
}

/**
 * @brief   A run longer than the plot shows is seen through a window of a size the user picks, which a scroll bar the
 *          width of the plot moves along the run, with a handle as large as the share of the run in view.
 * @details While the run goes on, the window can follow its newest points. The schematic plays the same window.
 */
ReferenceAction TransientTab::DrawWindowControls(const Core::Transient &shown,
                                                 const std::vector<XAxisOption> &x_options,
                                                 const bool is_xy,
                                                 const bool can_pin,
                                                 const bool has_reference) {
    if (shown.Times.empty()) {
        return ReferenceAction::NONE;
    }
    const TransientWindow &window = m_Playback.Window;
    const WindowAvailability availability =
        GetWindowAvailability(window.GetTotalPoints(), window.GetSpan().has_value(), window.GetWindow().Count);
    const float width = ImGui::GetContentRegionAvail().x;
    const ReferenceAction action =
        DrawWindowHeaderRow(shown, x_options, is_xy, availability.HasSize, can_pin, has_reference, width);
    if (availability.HasScrollbar) {
        DrawWindowScrollbar(width);
    }
    return action;
}

/**
 * @brief   The row over the plot: Follow while the run goes on, the range shown, X-axis picker, Pin/Clear ref
 *          controls, and at the right end the cursor toggle (in Time mode) and the size of the window; in a narrow
 *          window those go one after the other on rows of their own rather than over the range.
 */
ReferenceAction TransientTab::DrawWindowHeaderRow(const Core::Transient &shown,
                                                  const std::vector<XAxisOption> &x_options,
                                                  const bool is_xy,
                                                  const bool has_size,
                                                  const bool can_pin,
                                                  const bool has_reference,
                                                  const float width) {
    const ImVec2 row_start = ImGui::GetCursorPos();
    if (m_Controls.IsRunning()) {
        TransientWindow &window = m_Playback.Window;
        bool follows = window.DoesFollow();
        if (ImGui::Checkbox("Follow", &follows)) {
            window.SetFollow(follows);
        }
        ImGui::SetItemTooltip("Keep the window on the newest points of the run");
        ImGui::SameLine(0.0f, ImGui::GetFontSize());
    } else {
        ImGui::SetCursorPos(row_start);
    }
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Range");
    ImGui::SameLine();
    ImGui::TextUnformatted(
        std::format("{}s to {}s", Core::FormatValue(shown.Times.front()), Core::FormatValue(shown.Times.back()))
            .c_str());
    const float gap = ImGui::GetFontSize();
    const float right_edge = row_start.x + width;
    PlaceInlineOrWrap(GetXAxisComboTotalWidth(), gap, right_edge);
    DrawXAxisCombo(m_XAxis, x_options);
    PlaceInlineOrWrap(GetReferenceControlsWidth(), gap, right_edge);
    const ReferenceAction action = DrawReferenceControls(can_pin, has_reference);
    const float size_width = has_size ? GetWindowSizeWidth() + gap : 0.0f;
    if (is_xy) {
        if (has_size) {
            ImGui::SameLine();
            if (ImGui::GetCursorPosX() + gap + GetWindowSizeWidth() <= right_edge) {
                ImGui::SetCursorPosX(right_edge - GetWindowSizeWidth());
                DrawWindowSize();
            } else {
                ImGui::NewLine();
                DrawWindowSize();
            }
        }
        return action;
    }
    ImGui::SameLine();
    if (ImGui::GetCursorPosX() + gap + GetCursorToggleWidth() + size_width <= right_edge) {
        DrawCursorToggle(m_Cursors, right_edge - size_width);
        if (has_size) {
            ImGui::SameLine();
            ImGui::SetCursorPosX(right_edge - GetWindowSizeWidth());
            DrawWindowSize();
        }
        return action;
    }
    ImGui::NewLine();
    DrawCursorCheckbox(m_Cursors);
    if (has_size) {
        ImGui::SameLine(0.0f, gap);
        if (ImGui::GetCursorPosX() + GetWindowSizeWidth() > right_edge) {
            ImGui::NewLine();
        }
        DrawWindowSize();
    }
    return action;
}

/**
 * @brief   The scroll bar that moves the window along the run, as wide as the plot.
 */
void TransientTab::DrawWindowScrollbar(const float width) {
    TransientWindow &window = m_Playback.Window;
    const ImRect bar(ImGui::GetCursorScreenPos(),
                     ImGui::GetCursorScreenPos() + ImVec2(width, ImGui::GetStyle().ScrollbarSize));
    ImGui::ItemSize(bar);
    ImS64 first = static_cast<ImS64>(window.GetWindow().First);
    if (ImGui::ScrollbarEx(bar,
                           ImGui::GetID("##window"),
                           ImGuiAxis_X,
                           &first,
                           static_cast<ImS64>(window.GetWindow().Count),
                           static_cast<ImS64>(window.GetTotalPoints()))) {
        window.SetFirst(static_cast<std::size_t>(first));
    }
    ImGui::SetItemTooltip("Drag to move the window along the run");
}

/**
 * @brief   The size of the window, labeled, at the cursor, which the header row places.
 */
void TransientTab::DrawWindowSize() {
    TransientWindow &window = m_Playback.Window;
    const float size_width = ImGui::GetFontSize() * WINDOW_SIZE_WIDTH;
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", WINDOW_SIZE_LABEL);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(size_width);
    int points = window.GetPoints();
    if (ImGui::DragInt("##window_points",
                       &points,
                       WINDOW_SIZE_DRAG_SPEED,
                       MIN_WINDOW_POINTS,
                       MAX_WINDOW_POINTS,
                       "%d",
                       ImGuiSliderFlags_AlwaysClamp)) {
        window.SetPoints(points);
    }
    ImGui::SetItemTooltip("%s",
                          std::format("How many points the plot and the schematic show at a time, from {} to "
                                      "{}; drag, or double-click to type. The run has {} time steps",
                                      MIN_WINDOW_POINTS,
                                      MAX_WINDOW_POINTS,
                                      window.GetTotalPoints())
                              .c_str());
}

/**
 * @brief   The signals of logic parts are drawn as lanes in a plot under the analog traces, which share its time axis.
 * @details The analog plot is left out when it would be empty, so a circuit measured only at logic nodes shows the
 *          lanes alone.
 */
ReferenceAction TransientTab::DrawPlots(const Core::Transient &transient,
                                        const std::vector<MathTrace> &math,
                                        const std::optional<StepFamily<Core::Transient>> &steps,
                                        const LaneLayout &layout,
                                        const bool can_pin,
                                        const SinglePlotReference *reference) {
    if (!transient.IsComplete) {
        DrawRunControls(transient);
    }
    const std::vector<XYMeasuredNode> xy_nodes = ListXYNodes(transient.NodeVoltages.size(), m_Schematic);
    const std::vector<XYMeasuredCurrent> xy_currents = ListXYCurrents(transient.Currents, m_Schematic);
    const std::vector<XYMathTrace> xy_math = ToXYMathTraces(math);
    const std::vector<XAxisOption> x_options = ListXAxisOptions("Time", "s", xy_nodes, xy_currents, xy_math);
    m_XAxis = ResolveXAxisSelection(m_XAxis, x_options);
    const bool is_xy = !IsDefaultXAxis(m_XAxis);
    const ReferenceAction action =
        DrawWindowControls(transient, x_options, is_xy, can_pin && !is_xy, reference != nullptr);
    const bool x_changed = m_DrawnXAxis != m_XAxis;
    m_DrawnXAxis = m_XAxis;

    if (is_xy) {
        const XYPlotData xy_data = BuildXYPlotData(transient, m_XAxis, xy_nodes, xy_currents, xy_math);
        std::vector<MathTrace> remaining_math;
        ShownTraces shown = BuildXYShownTraces(xy_nodes, xy_currents, math, m_XAxis, remaining_math);
        const TraceFits fits = TakeAnalogFits(transient, std::move(shown), x_changed);
        SetNextFits(fits, remaining_math);
        if (xy_data.Series.empty()) {
            ImGui::TextDisabled("Measure at least one other trace to plot against %s", xy_data.XAxis.Label.c_str());
        }
        DrawXYPlot(xy_data, PlotHeight(1));
        return action;
    }

    const std::size_t lane_count = layout.GetCount();
    std::vector<int> lane_nodes = ListNodes(layout.Signals);
    ShownTraces shown{.Nodes = ListMeasuredNodes(transient.NodeVoltages.size(), m_Schematic, lane_nodes),
                      .Currents = ListMeasuredCurrents(transient.Currents, m_Schematic),
                      .MathLabels = ListMathLabels(math)};
    AnalogPlan plan = PlanAnalog(shown, math, std::move(lane_nodes), lane_count > 0);
    if (reference != nullptr && !reference->Series.empty()) {
        plan.IsShown = true;
    }
    const TraceFits fits = TakeAnalogFits(transient, std::move(shown), x_changed);
    // The fits go to the next plot, which is the plot of lanes when the analog one is left out
    SetNextFits(fits, math);
    const PlotHeights heights = GetPlotHeights(lane_count, plan.IsShown);
    if (plan.IsShown) {
        DrawAnalog(transient, math, steps, plan, reference, heights.Analog);
    }
    if (lane_count > 0) {
        if (fits.IsNewResult) {
            ImPlot::SetNextAxisToFit(ImAxis_X1);
        }
        DrawLogicLanes(transient, layout, heights.Lanes);
    }
    return action;
}

/**
 * @brief   Tells which axes of the analog plot fit this frame, and keeps what it drew for the next one.
 * @details Every axis fits for a new result, for a run that is still being made and has grown, for a window that
 *          moved or changed size, and when switching between Time and XY modes.
 * @param[in] transient     The window of the transient shown.
 * @param[in] shown         The traces the plot shows this frame.
 * @param[in] must_fit_all  True when the X-axis mode or selection changed this frame.
 * @return  The axes that fit.
 */
TraceFits TransientTab::TakeAnalogFits(const Core::Transient &transient, ShownTraces shown, const bool must_fit_all) {
    // A transient that is still being made fits its axes as the chunks arrive, so the plot follows the run; once the
    // run ends, whether whole or stopped, the axes are the user's again
    const std::size_t data_version = m_Results.GetTransientDataVersion();
    const bool has_grown = std::exchange(m_DrawnDataVersion, data_version) != data_version && !transient.IsComplete;
    // The window that moved is the one this frame's points come from, so the fit sees the points it moved to
    const PointWindow window = m_Playback.Window.GetWindow();
    const PointWindow previous = std::exchange(m_DrawnWindow, window);
    const bool has_moved = previous.First != window.First || previous.Count != window.Count;
    return m_Fit.TakeFits(m_Results.GetTransientVersion(), std::move(shown), has_grown || has_moved || must_fit_all);
}

/**
 * @brief   The analog plot: the other steps faint, the measured traces and the math channels, with the cursors and the
 *          playhead.
 */
void TransientTab::DrawAnalog(const Core::Transient &transient,
                              const std::vector<MathTrace> &math,
                              const std::optional<StepFamily<Core::Transient>> &steps,
                              const AnalogPlan &plan,
                              const SinglePlotReference *reference,
                              const float height) {
    const bool has_reference = reference != nullptr && !reference->Series.empty();
    if (!BeginTracePlot("##transient", ImVec2(-1.0f, height), has_reference)) {
        return;
    }
    const std::string third_unit = ThirdAxisUnit(math);
    SetupAnalogAxes(math, plan, reference, third_unit);
    const std::vector<PlottedTrace> plotted = PlotAnalogTraces(transient, math, steps, plan, reference);
    DrawTimeMarkers(transient, plotted);
    KeepVisibleTime();
    ImPlot::EndPlot();
}

/**
 * @brief   Time, voltage, the current axis when a current is shown, and the axes of the math channels and pinned
 *          reference traces.
 * @param[in] math        The math channels of the plot.
 * @param[in] plan        What the plot shows.
 * @param[in] reference   Pinned reference snapshot, or null when none is pinned.
 * @param[in] third_unit  Unit of the third axis, which must outlive the plot because ImPlot formats the ticks when it
 *                        ends.
 */
void TransientTab::SetupAnalogAxes(const std::vector<MathTrace> &math,
                                   const AnalogPlan &plan,
                                   const SinglePlotReference *reference,
                                   const std::string &third_unit) {
    const bool has_ref_y1 = reference != nullptr && HasReferenceOnAxis(reference->Series, ImAxis_Y1);
    const bool has_ref_y2 = reference != nullptr && HasReferenceOnAxis(reference->Series, ImAxis_Y2);
    const bool has_ref_y3 = reference != nullptr && HasReferenceOnAxis(reference->Series, ImAxis_Y3);
    ImPlot::SetupAxes("Time",
                      "Voltage",
                      ImPlotAxisFlags_None,
                      VoltageAxisFlags(plan.HasVoltages || has_ref_y1,
                                       plan.ShowsCurrents || !math.empty() || has_ref_y2 || has_ref_y3));
    // The plot of the lanes below shares the time axis
    if (plan.HasLanes) {
        ImPlot::SetupAxisLinks(ImAxis_X1, &m_View.From, &m_View.To);
    }
    ImPlot::SetupAxisFormat(ImAxis_X1, FormatAxisValue, const_cast<char *>("s"));
    ImPlot::SetupAxisFormat(ImAxis_Y1, FormatAxisValue, const_cast<char *>("V"));
    if (plan.ShowsCurrents) {
        ImPlot::SetupAxis(ImAxis_Y2, "Current", ImPlotAxisFlags_AuxDefault);
        ImPlot::SetupAxisFormat(ImAxis_Y2, FormatAxisValue, const_cast<char *>("A"));
    }
    SetupMathAxes(math, plan.ShowsCurrents, third_unit);
    if (reference != nullptr) {
        SetupReferenceAxes(reference->Series,
                           plan.ShowsCurrents || UsesAxis(math, ImAxis_Y2),
                           UsesAxis(math, ImAxis_Y3),
                           reference->ThirdAxisUnit);
    }
}

/**
 * @brief   Plots the pinned reference and other steps faint under the measured traces and the math channels, and labels
 *          the steps.
 * @return  The traces drawn, for the cursor readout.
 */
std::vector<PlottedTrace> TransientTab::PlotAnalogTraces(const Core::Transient &transient,
                                                         const std::vector<MathTrace> &math,
                                                         const std::optional<StepFamily<Core::Transient>> &steps,
                                                         const AnalogPlan &plan,
                                                         const SinglePlotReference *reference) {
    if (reference != nullptr) {
        PlotReferenceSeries(reference->Xs, reference->Series);
    }
    std::vector<StepTraces> step_traces;
    if (steps) {
        step_traces = MakeStepTraces(steps->Results,
                                     &Core::Transient::Times,
                                     &Core::Transient::NodeVoltages,
                                     &Core::Transient::Currents);
        PlotOtherSteps(step_traces, steps->Selected, m_Schematic, plan.ShowsCurrents, plan.LaneNodes);
    }
    std::vector<PlottedTrace> plotted;
    PlotNodes(transient.Times, transient.NodeVoltages, m_Schematic, "V", "", plotted, plan.LaneNodes);
    if (plan.ShowsCurrents) {
        PlotCurrents(transient.Times, transient.Currents, m_Schematic, "A", "", plotted);
    }
    PlotMath(transient.Times, math, "", plotted);
    if (steps) {
        LabelSteps(step_traces,
                   steps->Selected,
                   ListStepLabels(steps->Parameter, steps->Unit, steps->Values),
                   m_Schematic,
                   plan.ShowsCurrents,
                   plan.LaneNodes);
    }
    return plotted;
}

/**
 * @brief   Plots the transient in XY / Lissajous mode with the selected trace on X and all other traces on Y axes.
 */
void TransientTab::DrawXYPlot(const XYPlotData &xy_data, const float height) {
    if (!BeginTracePlot("##transient_xy", ImVec2(-1.0f, height), false)) {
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

void TransientTab::HandleReferenceAction(const ReferenceAction action,
                                         const FrameResults &frame,
                                         const LaneLayout &layout,
                                         std::optional<SinglePlotReference> *reference) {
    if (reference == nullptr) {
        return;
    }
    if (action == ReferenceAction::CLEAR) {
        reference->reset();
    } else if (action == ReferenceAction::PIN) {
        if (const auto &full_transient = m_Results.GetTransient()) {
            static const std::vector<MathTrace> no_math;
            const std::vector<MathTrace> &math = frame.WholeRunMath != nullptr ? frame.WholeRunMath->Traces : no_math;
            *reference = CaptureTransientReference(*full_transient, math, m_Schematic, ListNodes(layout.Signals));
        }
    }
}

/**
 * @brief   The plot of logic lanes: the buses on top, the signals under them, the bit values when asked, and the
 * cursors and the playhead over them.
 */
void TransientTab::DrawLogicLanes(const Core::Transient &transient, const LaneLayout &layout, const float height) {
    if (!ImPlot::BeginPlot("##transient_logic",
                           ImVec2(-1.0f, height),
                           ImPlotFlags_NoLegend | ImPlotFlags_NoMouseText)) {
        return;
    }
    const std::vector<std::string> names = ListLaneNames(layout, m_Schematic.GetConnectivity());
    SetupLaneAxes(names, m_View);
    DrawBusLanes(transient, layout);
    const std::vector<PlottedTrace> plotted = PlotSignalLanes(transient, layout, names);
    if (m_ShowBitValues) {
        DrawBitValueLabels(transient, layout);
    }
    DrawTimeMarkers(transient, plotted);
    KeepVisibleTime();
    ImPlot::EndPlot();
}

/**
 * @brief   The cursors, which the user drags, the playhead of the schematic and the readout of the traces under the
 *          pointer, over a plot against time.
 * @param[in] transient  The window of the transient shown.
 * @param[in] plotted    The traces drawn, for the readout.
 * @note    Call it inside a plot.
 */
void TransientTab::DrawTimeMarkers(const Core::Transient &transient, const std::vector<PlottedTrace> &plotted) {
    DrawCursors(m_Cursors, false);
    if (!transient.Times.empty()) {
        DrawPlayhead(m_Playback, transient.Times.front(), transient.Times.back());
    }
    DrawCursorReadout(transient.Times, "s", false, plotted);
}

/**
 * @brief   Keeps the time range the plot shows, which the other plot and the statistics follow.
 * @note    Call it inside a plot.
 */
void TransientTab::KeepVisibleTime() {
    const ImPlotRange view = ImPlot::GetPlotLimits().X;
    m_View = {.From = view.Min, .To = view.Max};
}

/**
 * @brief   Like the measurements of an oscilloscope, for every shown trace; with the cursors, also the value of each
 *          trace at both and their difference, and the time between them with its frequency.
 */
void TransientTab::DrawStatistics(const Core::Transient &transient,
                                  const std::vector<MathTrace> &math,
                                  const LaneLayout &layout,
                                  PlotExporter *exporter) {
    const std::vector<XYMeasuredNode> xy_nodes = ListXYNodes(transient.NodeVoltages.size(), m_Schematic);
    const std::vector<XYMeasuredCurrent> xy_currents = ListXYCurrents(transient.Currents, m_Schematic);
    const std::vector<XYMathTrace> xy_math = ToXYMathTraces(math);
    const std::vector<XAxisOption> x_options = ListXAxisOptions("Time", "s", xy_nodes, xy_currents, xy_math);
    const XAxisSelection resolved = ResolveXAxisSelection(m_XAxis, x_options);
    if (!IsDefaultXAxis(resolved)) {
        DrawXYStatistics(BuildXYPlotData(transient, resolved, xy_nodes, xy_currents, xy_math));
        if (const auto &steps = m_Results.GetTransientSteps()) {
            if (const std::optional<std::size_t> picked =
                    m_StepMeasures.DrawTransient(*steps, m_Results.GetTransientVersion(), m_Schematic, exporter)) {
                m_Results.SelectTransientStep(*picked);
            }
        }
        return;
    }

    const PlotCursors &cursors = m_Cursors;
    const CursorReadings cursor_readings =
        ReadCursors(cursors, "s", {ReadCursorDifference(cursors, "s"), ReadCursorFrequency(cursors)});
    DrawStatisticsHeader(cursors.Shown ? "Between the cursors" : "Over the visible time");
    if (layout.HasLogicParts) {
        ImGui::SameLine(0.0f, ImGui::GetFontSize());
        ImGui::Checkbox("Logic lanes", &m_ShowLogicLanes);
        ImGui::SetItemTooltip("Plot the signals of gates and flip-flops as lanes under the analog traces");
        if (m_ShowLogicLanes) {
            ImGui::SameLine();
            ImGui::Checkbox("Bit values", &m_ShowBitValues);
            ImGui::SetItemTooltip("Write 0, 1 or X in every cell of a lane, a cell being as wide as the shortest "
                                  "steady stretch, such as half a clock period");
        }
    }
    std::vector<PlottedTrace> traces = ListTraces(transient.NodeVoltages, transient.Currents, m_Schematic, "V", "A");
    std::ranges::transform(math, std::back_inserter(traces), [](const MathTrace &trace) {
        return ToPlottedTrace(trace);
    });
    if (traces.empty()) {
        ImGui::TextDisabled("Measure a trace to see its statistics");
    } else {
        std::vector<MeasuredTrace> measured;
        for (const PlottedTrace &trace : traces) {
            measured.push_back({.Values = *trace.Values, .Unit = trace.Unit});
        }
        const std::vector<StatisticsRow> rows = BuildTransientStatistics(transient.Times,
                                                                         measured,
                                                                         MeasuredSpan(cursors, m_View),
                                                                         GetShownCursors(cursors));
        DrawTraceTable("trace_statistics", traces, rows, cursor_readings);
    }
    if (const auto &steps = m_Results.GetTransientSteps()) {
        if (const std::optional<std::size_t> picked =
                m_StepMeasures.DrawTransient(*steps, m_Results.GetTransientVersion(), m_Schematic, exporter)) {
            m_Results.SelectTransientStep(*picked);
        }
    }
}

/**
 * @brief   Shows a clean min/max readout for the X trace and every Y trace in XY mode.
 */
void TransientTab::DrawXYStatistics(const XYPlotData &xy_data) const {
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
    DrawTraceTable("xy_statistics", columns, {std::move(min_row), std::move(max_row)}, {});
}

/**
 * @brief   Works out what the analog plot of a transient shows in a frame.
 * @param[in] shown       The traces it shows, logic lanes left out.
 * @param[in] math        The math channels of the plot.
 * @param[in] lane_nodes  Nodes drawn as logic lanes.
 * @param[in] has_lanes   Whether the plot of logic lanes is drawn, for signals or buses.
 * @return  The plan; the plot is left out when it would show nothing beside the lanes.
 */
AnalogPlan PlanAnalog(const ShownTraces &shown,
                      const std::vector<MathTrace> &math,
                      std::vector<int> lane_nodes,
                      const bool has_lanes) {
    const bool shows_currents = !shown.Currents.empty();
    const bool has_voltages = !shown.Nodes.empty() || UsesAxis(math, ImAxis_Y1);
    return {.LaneNodes = std::move(lane_nodes),
            .ShowsCurrents = shows_currents,
            .HasVoltages = has_voltages,
            .HasLanes = has_lanes,
            .IsShown = has_voltages || shows_currents || !math.empty() || !has_lanes};
}

/**
 * @brief   Tells what the window controls offer for a run of some points.
 * @param[in] total_points  Points of the whole run.
 * @param[in] has_span      Whether the window is a span of time, as a live run has, rather than a count of points.
 * @param[in] window_count  Points in the window now.
 * @return  No size or scroll bar for a run too short to cut into windows, or whose window holds it all; a live run has
 *          no size to pick, since it is seen a stop time at a time, and a scroll bar only while it is longer than that.
 */
WindowAvailability
GetWindowAvailability(const std::size_t total_points, const bool has_span, const std::size_t window_count) {
    const bool is_too_short =
        has_span ? window_count >= total_points : total_points <= static_cast<std::size_t>(MIN_WINDOW_POINTS);
    if (is_too_short) {
        return {.HasScrollbar = false, .HasSize = false};
    }
    return {.HasScrollbar = window_count < total_points, .HasSize = !has_span};
}

} // namespace GUI
