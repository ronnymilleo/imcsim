/**
 * @file    output_window.cpp
 * @brief   Window that plots the transient, AC sweep and DC sweep results of the schematic.
 */

#include "windows/output_window.h"

#include "base/node_colors.h"
#include "base/theme.h"
#include "base/trace_swatch.h"
#include "imgui_internal.h"
#include "implot.h"
#include "plots/plot_figures.h"
#include "results/ai_summary.h"
#include "schematic/probing.h"
#include "windows/output_tabs/plot_widgets.h"
#include "windows/output_tabs/result_tables.h"
#include <algorithm>
#include <format>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace GUI {

namespace {

constexpr float TRACE_LIST_WIDTH = 8.0f;
constexpr ImVec2 INITIAL_SIZE = {65.0f, 35.0f};
/// ImPlot adds half of it on each side, so 0.4 leaves 20% of the data range above and below the curves.
constexpr ImVec2 FIT_PADDING = {0.0f, 0.4f};
/// The button that lists the analyses without a result.
constexpr const char *MORE_LABEL = "More analyses";
constexpr const char *COPY_AI_LABEL = "Copy for AI";
constexpr const char *EXPORT_LABEL = "Export...";

/**
 * @brief   Like ImGui::BeginTabBar(), but the bar and the line under it stop short of the right edge by the given
 *          width, leaving room for a button there.
 * @details Mirrors BeginTabBar() in imgui_widgets.cpp, which takes no width.
 */
bool BeginTabBarBefore(const char *id, const float reserved_width) {
    ImGuiContext &context = *ImGui::GetCurrentContext();
    ImGuiWindow *window = context.CurrentWindow;
    if (window->SkipItems) {
        return false;
    }
    const ImGuiID tab_bar_id = window->GetID(id);
    ImGuiTabBar *tab_bar = context.TabBars.GetOrAddByKey(tab_bar_id);
    const ImVec2 start = window->DC.CursorPos;
    const ImRect bounds(start.x,
                        start.y,
                        window->WorkRect.Max.x - reserved_width,
                        start.y + context.FontSize + context.Style.FramePadding.y * 2.0f);
    tab_bar->ID = tab_bar_id;
    tab_bar->SeparatorMinX = bounds.Min.x - IM_TRUNC(window->WindowPadding.x * 0.5f);
    tab_bar->SeparatorMaxX = bounds.Max.x;
    return ImGui::BeginTabBarEx(tab_bar, bounds, ImGuiTabBarFlags_IsFocused);
}

} // namespace

/**
 * @brief   Creates the window for a schematic.
 * @param[in] schematic  Schematic that keeps the measurements, whose circuit the traces belong to; it must outlive the
 *                       window.
 * @param[in] results    Results that are plotted; they must outlive the window.
 * @param[in] controls   Runs of the analyses, to stop one from here while its plot grows; they must outlive the window.
 * @param[in] playback   Instant of the transient shown on the schematic, drawn as a line in the transient plot that
 *                       can be dragged; it must outlive the window.
 * @param[in] preferences  Whether a new result brings the window to the front, and the wire coloring the Sensitivity
 * tab sets; they must outlive the window.
 */
OutputWindow::OutputWindow(Schematic &schematic,
                           ResultStore &results,
                           AnalysisControls &controls,
                           TransientPlayback &playback,
                           Preferences &preferences)
    : AppWindow("Output", true), m_Schematic(schematic), m_Results(results), m_Controls(controls), m_Playback(playback),
      m_Preferences(preferences), m_MathChannels(schematic), m_Buses(schematic),
      m_OperatingPointTab(schematic, results), m_TransientTab(schematic, results, controls, playback),
      m_SpectrumTab(schematic, results), m_ACSweepTab(schematic, results), m_DCSweepTab(schematic, results),
      m_NoiseTab(schematic, results), m_ACSensitivityTab(schematic, results, preferences),
      m_PoleZeroTab(schematic, results), m_SParameterTab(schematic, results),
      m_HarmonicBalanceTab(schematic, results, preferences), m_PowerSweepTab(schematic, results),
      m_LoadPullTab(results), m_LoopStabilityTab(results), m_MeasurementsTab(schematic, results),
      m_MonteCarloTab(schematic, results), m_ReferenceDocumentVersion(schematic.GetDocumentVersion()) {
    SetInitialSize(INITIAL_SIZE);
}

/**
 * @brief   Tells which tab the window drew last.
 * @return  The tab in front in the last frame the window was drawn, or the transient before any result.
 */
PlotTab OutputWindow::GetShownTab() const {
    return m_ShownTab;
}

/**
 * @brief   Opens the window, if closed, on one of its tabs, and brings it to the front on the next frame.
 * @param[in] tab                Tab of the analysis whose result just arrived.
 * @param[in] may_come_to_front  False to leave the window behind whatever the preference, as for a live run, which
 *                               the user follows on the schematic.
 * @note    When the user turned off bringing it to the front, or the caller did, the window marks its title or tab
 *          with a dot instead, until it is shown.
 */
void OutputWindow::ShowTab(const PlotTab tab, const bool may_come_to_front) {
    SyncReferenceDocument();
    m_TabToShow = tab;
    if (m_Preferences.BringOutputToFront && may_come_to_front) {
        SetOpen(true);
        Focus();
    } else {
        OpenBehind();
        SetNewContentMarker(true);
    }
}

/**
 * @brief   Advances active transient audio playback even when the Transient tab or Output window is hidden.
 */
void OutputWindow::UpdateAudio() {
    m_TransientTab.UpdateAudio();
}

/**
 * @brief   Stops active transient audio playback before SDL shuts down.
 */
void OutputWindow::StopAudio() {
    m_TransientTab.StopAudio();
}

/**
 * @brief   Returns the pinned reference snapshots owned by the Output window.
 * @return  Const reference to the current PinnedReferenceTraces.
 */
const PinnedReferenceTraces &OutputWindow::GetReferences() const {
    return m_References;
}

/**
 * @brief   Opens the Export popup on the next frame, as clicking Export... in the tab bar does.
 */
void OutputWindow::OpenExportPopup() {
    m_IsExportPopupRequested = true;
}

/**
 * @brief   Places and shows the two vertical measurement cursors of the Transient tab at the given times.
 * @param[in] cursor_a  Time of cursor A in seconds.
 * @param[in] cursor_b  Time of cursor B in seconds.
 */
void OutputWindow::SetTransientCursors(const double cursor_a, const double cursor_b) {
    m_TransientTab.SetCursors(cursor_a, cursor_b);
}

/**
 * @brief   Selects the Transient tab X axis (Time or a trace for XY / Lissajous plotting).
 * @param[in] selection  Target XAxisSelection.
 */
void OutputWindow::SetTransientXAxis(XAxisSelection selection) {
    m_TransientTab.SetXAxis(std::move(selection));
}

void OutputWindow::Draw() {
    SyncReferenceDocument();
    // Drawn means shown, so the new result is seen; a window that just appeared behind another tab may be drawn
    // once before it is hidden
    if (!ImGui::IsWindowAppearing()) {
        SetNewContentMarker(false);
    }
    m_Exporter.Update();
    m_Exporter.DrawError();
    m_OperatingPointTab.Update();
    const std::size_t node_count = GetListedNodeCount();
    const std::vector<Core::ComponentTrace> &currents = GetListedCurrents();
    if (node_count > 1 || !currents.empty()) {
        DrawTraceList(node_count, currents);
        ImGui::SameLine();
    }

    if (!ImGui::BeginChild("plots")) {
        ImGui::EndChild();
        return;
    }
    // The Export and Copy for AI buttons go on the right of the tab row, drawn once the tabs are done
    const ImVec2 tab_row = ImGui::GetCursorScreenPos();
    const float tab_row_width = ImGui::GetContentRegionAvail().x;
    const float export_width = ImGui::CalcTextSize(EXPORT_LABEL).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    const float copy_ai_width = ImGui::CalcTextSize(COPY_AI_LABEL).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    const float more_width = ImGui::CalcTextSize(MORE_LABEL).x + ImGui::GetStyle().FramePadding.x * 2.0f;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    // More, Copy for AI and Export sit after the tabs, outside the bar, so the tabs with results keep the rest of
    // the row
    if (!BeginTabBarBefore("plots", more_width + copy_ai_width + export_width + spacing * 3.0f)) {
        ImGui::EndChild();
        return;
    }
    UpdateFullMath();
    const FrameResults frame = EvaluateFrame(node_count, currents);
    // Applies to the automatic fit of every new result and to the user's double-click fit
    ImPlot::PushStyleVar(ImPlotStyleVar_FitPadding, FIT_PADDING);
    const bool has_tabs = DrawTabs(frame);
    ImPlot::PopStyleVar();
    ImGui::EndTabBar();
    if (!has_tabs) {
        ImGui::TextDisabled("Run an analysis (F5) to see its results here; pick it beside Run in the editor");
    }
    ImGui::SetCursorScreenPos(
        {tab_row.x + tab_row_width - export_width - copy_ai_width - more_width - spacing * 2.0f, tab_row.y});
    DrawOtherAnalyses(more_width);
    DrawCopyForAiButton(tab_row, tab_row_width, export_width, copy_ai_width, spacing);
    DrawExportButton(tab_row, tab_row_width, export_width, frame);
    ImGui::EndChild();
}

/**
 * @brief   Clears pinned references whenever a new document or example replaces the schematic.
 */
void OutputWindow::SyncReferenceDocument() {
    const std::size_t document_version = m_Schematic.GetDocumentVersion();
    if (document_version != m_ReferenceDocumentVersion) {
        m_ReferenceDocumentVersion = document_version;
        ClearAllReferences(m_References);
    }
}

/**
 * @brief   Every result comes from the same circuit, so they have the same components; the first result there is lists
 *          them.
 */
const std::vector<Core::ComponentTrace> &OutputWindow::GetListedCurrents() const {
    static const std::vector<Core::ComponentTrace> no_currents;
    if (const auto &transient = m_Results.GetTransient()) {
        return transient->Currents;
    }
    if (const auto &sweep = m_Results.GetACSweep()) {
        return sweep->CurrentMagnitudesDecibels;
    }
    if (const auto &dc_sweep = m_Results.GetDCSweep()) {
        return dc_sweep->Curves.front().Currents;
    }
    if (const Core::DCSweep *steps = m_OperatingPointTab.GetStepSweep()) {
        return steps->Curves.front().Currents;
    }
    if (const auto &hb = m_Results.GetHarmonicBalance()) {
        return hb->CurrentWaveforms;
    }
    return no_currents;
}

/**
 * @brief   The nodes of the results, which share them as they share the components.
 */
std::size_t OutputWindow::GetListedNodeCount() const {
    const auto &transient = m_Results.GetTransient();
    const auto &sweep = m_Results.GetACSweep();
    const auto &dc_sweep = m_Results.GetDCSweep();
    const Core::DCSweep *point_steps = m_OperatingPointTab.GetStepSweep();
    const auto &hb = m_Results.GetHarmonicBalance();
    return std::max({transient ? transient->NodeVoltages.size() : 0,
                     sweep ? sweep->NodeMagnitudesDecibels.size() : 0,
                     dc_sweep ? dc_sweep->Curves.front().NodeVoltages.size() : 0,
                     point_steps ? point_steps->Curves.front().NodeVoltages.size() : 0,
                     hb ? hb->NodeWaveforms.size() : 0});
}

/**
 * @brief   The math channels go over the whole run, so a derivative or an integral starts at the start of the
 *          simulation and not at the edge of the window.
 * @details It is done again only when the run or the channels change, and not at all while a run grows, which waits for
 *          the end of the run.
 */
void OutputWindow::UpdateFullMath() {
    const auto &transient = m_Results.GetTransient();
    if (!transient || (m_Controls.IsRunning() && !transient->IsComplete)) {
        m_FullMath.reset();
        return;
    }
    const std::string signature = m_MathChannels.GetSignature();
    if (m_FullMath && m_FullMath->DataVersion == m_Results.GetTransientDataVersion()
        && m_FullMath->Signature == signature) {
        return;
    }
    FullMath math{.DataVersion = m_Results.GetTransientDataVersion(),
                  .Signature = signature,
                  .Traces = {},
                  .Errors = {}};
    math.Traces = m_MathChannels.Evaluate(transient->Times,
                                          {.Seconds = 1},
                                          transient->NodeVoltages,
                                          transient->Currents,
                                          math.Errors);
    m_FullMath = std::move(math);
}

/**
 * @brief   The math channels of the plot are cut from those over the whole run, so a run of any length costs the same,
 *          and there are none while a run grows.
 * @details Every curve of a DC sweep has the same nodes and currents, so the first one reports the errors of all.
 */
FrameResults OutputWindow::EvaluateFrame(const std::size_t node_count,
                                         const std::vector<Core::ComponentTrace> &currents) const {
    FrameResults frame;
    if (const auto &transient = m_Results.GetTransient()) {
        const PointWindow window = m_Playback.Window.GetWindow();
        frame.TransientWindow = SliceTransient(*transient, window);
        const Core::Transient &shown = *frame.TransientWindow;
        if (const auto &steps = m_Results.GetTransientSteps(); steps && !shown.Times.empty()) {
            StepFamily<Core::Transient> windows{.Parameter = steps->Parameter,
                                                .Unit = steps->Unit,
                                                .Values = steps->Values,
                                                .Results = {},
                                                .Selected = steps->Selected};
            for (const Core::Transient &step : steps->Results) {
                windows.Results.push_back(SliceTransientByTime(step, shown.Times.front(), shown.Times.back()));
            }
            frame.StepWindows = std::move(windows);
        }
        // None while a run grows: the channels wait for its end, and the panel says so
        if (m_FullMath) {
            frame.TransientMath = SliceMathTraces(m_FullMath->Traces, window);
            frame.TransientErrors = m_FullMath->Errors;
            frame.WholeRunMath = &*m_FullMath;
        }
    }
    if (const auto &dc_sweep = m_Results.GetDCSweep()) {
        const Dimension swept_unit = dc_sweep->SweptUnit == "A" ? Dimension{.Amperes = 1} : Dimension{.Volts = 1};
        for (const Core::DCSweepCurve &curve : dc_sweep->Curves) {
            std::vector<std::string> curve_errors;
            frame.DCSweepMath.push_back(m_MathChannels.Evaluate(dc_sweep->SweptValues,
                                                                swept_unit,
                                                                curve.NodeVoltages,
                                                                curve.Currents,
                                                                curve_errors));
            if (frame.DCSweepMath.size() == 1) {
                frame.DCSweepErrors = std::move(curve_errors);
            }
        }
    }
    if (const auto &sweep = m_Results.GetACSweep()) {
        frame.ACSweepMath = m_MathChannels.EvaluateAC(*sweep, frame.ACSweepErrors);
    }
    frame.AnythingMeasured = HasMeasuredVoltage(node_count, m_Schematic) || HasMeasuredCurrent(currents, m_Schematic);
    return frame;
}

/**
 * @brief   Each row shows the color and line style of its curve, which match the probes in the editor, so the list is
 * the legend of the plots.
 */
void OutputWindow::DrawTraceList(const std::size_t node_count, const std::vector<Core::ComponentTrace> &currents) {
    ImGui::BeginChild("traces", ImVec2(ImGui::GetFontSize() * TRACE_LIST_WIDTH, 0.0f), ImGuiChildFlags_Borders);
    if (node_count > 1) {
        ImGui::TextDisabled("Voltages");
        const std::optional<bool> measure_all = DrawAllNoneButtons("voltages");
        for (int node = 1; node < static_cast<int>(node_count); ++node) {
            if (measure_all) {
                m_Schematic.SetVoltageMeasured(node, *measure_all);
            }
            bool measured = m_Schematic.GetMeasurements().IsVoltageMeasured(node);
            if (DrawTraceCheckbox(GetVoltageLabel(m_Schematic.GetConnectivity(), node).c_str(),
                                  &measured,
                                  GetNodeColor(node),
                                  TraceStyle::SOLID)) {
                m_Schematic.SetVoltageMeasured(node, measured);
            }
        }
    }

    if (!currents.empty()) {
        ImGui::TextDisabled("Currents");
        const std::optional<bool> measure_all = DrawAllNoneButtons("currents");
        for (std::size_t index = 0; index < currents.size(); ++index) {
            const std::string &name = currents[index].Name;
            if (measure_all) {
                m_Schematic.GetMeasurements().SetCurrentMeasured(name, *measure_all);
            }
            bool measured = m_Schematic.GetMeasurements().IsCurrentMeasured(name);
            if (DrawTraceCheckbox(std::format("I({})", name).c_str(),
                                  &measured,
                                  GetCurrentColor(index),
                                  TraceStyle::DASHED)) {
                m_Schematic.GetMeasurements().SetCurrentMeasured(name, measured);
            }
        }
    }

    DrawMathPanel(node_count, currents);
    DrawBusPanel(node_count);
    ImGui::EndChild();
}

/**
 * @brief   The math channels, which take any voltage or current of the list as an operand.
 */
void OutputWindow::DrawMathPanel(const std::size_t node_count, const std::vector<Core::ComponentTrace> &currents) {
    // A node a label names is offered by its name, so a channel saved with the file still finds it after edits that
    // number the nodes again
    std::vector<std::string> operands;
    for (std::size_t node = 1; node < node_count; ++node) {
        operands.push_back(GetVoltageLabel(m_Schematic.GetConnectivity(), static_cast<int>(node)));
    }
    for (const Core::ComponentTrace &current : currents) {
        operands.push_back(std::format("I({})", current.Name));
    }
    // The channels go over the whole run, so they wait for a run that is still going on
    const auto &growing = m_Results.GetTransient();
    const bool is_growing = growing && !growing->IsComplete && m_Controls.IsRunning();
    ImGui::BeginDisabled(is_growing);
    m_MathChannels.Draw(operands);
    ImGui::EndDisabled();
    if (is_growing) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("Math waits for the end of the run");
        ImGui::PopTextWrapPos();
    }
}

/**
 * @brief   The logic buses, whose bits are the voltages of the nodes of logic parts.
 */
void OutputWindow::DrawBusPanel(const std::size_t node_count) {
    // Buses read the signals of logic parts, so a circuit without any has none to offer
    std::vector<std::string> signals;
    for (const LogicNode &logic_node : FindLogicNodes(m_Schematic.GetCircuit())) {
        if (static_cast<std::size_t>(logic_node.Node) < node_count) {
            signals.push_back(GetVoltageLabel(m_Schematic.GetConnectivity(), logic_node.Node));
        }
    }
    if (!signals.empty() || !m_Schematic.GetMeasurements().GetBuses().empty()) {
        m_Buses.Draw(signals);
    }
}

/**
 * @brief   Draws a tab for every analysis with a result and the one the user is on, then a menu of the others.
 * @param[in] frame  The results worked out for this frame.
 * @return  True when the bar shows a tab; false before any result, when the window shows how to get one instead.
 */
bool OutputWindow::DrawTabs(const FrameResults &frame) {
    const std::optional<PlotTab> tab_to_show = std::exchange(m_TabToShow, std::nullopt);
    if (tab_to_show) {
        m_KeptTab = tab_to_show;
    }
    const TabResults has_result = FindTabResults();
    // A failed run gets its tab too, so the reason shows where its result would have been
    TabResults has_content = has_result;
    for (const PlotTab tab : PLOT_TABS) {
        has_content[ToIndex(tab)] = has_content[ToIndex(tab)] || FindFailedAnalysis(tab).has_value();
    }
    const TabListing listing = ListTabs(has_content, m_KeptTab);
    for (const PlotTab tab : listing.Shown) {
        if (!ImGui::BeginTabItem(GetTabLabel(tab),
                                 nullptr,
                                 tab_to_show == tab ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None)) {
            continue;
        }
        m_ShownTab = tab;
        // The tab selected before still draws in the frame that asks for another, which must stay the kept one
        if (!tab_to_show) {
            m_KeptTab = tab;
        }
        if (const std::optional<Analysis> failed = FindFailedAnalysis(tab); failed && !has_result[ToIndex(tab)]) {
            DrawRunFailure(*failed);
        } else {
            DrawTab(tab, frame);
        }
        ImGui::EndTabItem();
    }
    m_OtherTabs = listing.Others;
    return !listing.Shown.empty();
}

/**
 * @brief   Tells which tabs have a result to show; the spectrum is that of the transient.
 */
TabResults OutputWindow::FindTabResults() const {
    TabResults has_result{};
    const auto set = [&has_result](const PlotTab tab, const bool value) { has_result[ToIndex(tab)] = value; };
    set(PlotTab::OPERATING_POINT,
        m_Results.GetOperatingPoint().has_value() || m_Results.GetOperatingPointSteps().has_value());
    set(PlotTab::TRANSIENT, m_Results.GetTransient().has_value());
    set(PlotTab::SPECTRUM, m_Results.GetTransient().has_value());
    set(PlotTab::AC_SWEEP, m_Results.GetACSweep().has_value());
    set(PlotTab::DC_SWEEP, m_Results.GetDCSweep().has_value());
    set(PlotTab::NOISE, m_Results.GetNoise().has_value());
    set(PlotTab::TRANSFER_FUNCTION, m_Results.GetTransferFunction().has_value());
    set(PlotTab::SENSITIVITY, m_Results.GetSensitivity().has_value() || m_Results.GetACSensitivity().has_value());
    set(PlotTab::POLE_ZERO, m_Results.GetPoleZero().has_value());
    set(PlotTab::S_PARAMETERS, m_Results.GetSParameters().has_value());
    set(PlotTab::TRUTH_TABLE, m_Results.GetTruthTable().has_value());
    set(PlotTab::HARMONIC_BALANCE, m_Results.HasResult(Analysis::HARMONIC_BALANCE));
    set(PlotTab::LOOP_STABILITY, m_Results.GetLoopStability().has_value());
    set(PlotTab::MEASUREMENTS, m_MeasurementsTab.HasResult());
    set(PlotTab::MONTE_CARLO, m_Results.GetMonteCarlo().has_value());
    return has_result;
}

/**
 * @brief   The analysis a tab shows, when its last run failed.
 * @return  The analysis, or none when its last run did not fail or the tab shows no analysis of its own.
 */
std::optional<Analysis> OutputWindow::FindFailedAnalysis(const PlotTab tab) const {
    const std::optional<Analysis> analysis = GetTabAnalysis(tab);
    if (analysis && m_Controls.GetOutcome(*analysis) == RunOutcome::FAILED) {
        return analysis;
    }
    return std::nullopt;
}

/**
 * @brief   Draws why the last run of an analysis failed, whole and wrapped, in place of its result, so the reason the
 *          status line shortens can be read where the user looks for the result.
 * @param[in] analysis  The analysis, whose last run failed.
 */
void OutputWindow::DrawRunFailure(const Analysis analysis) const {
    ImGui::TextColored(GetErrorTextColor(), "%s failed", GetAnalysisName(analysis));
    if (const std::optional<std::string> &error = m_Controls.GetError(analysis)) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(error->c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Spacing();
    ImGui::TextDisabled("Fix it and press Run (F5) again; a click on the status line shows the ngspice output");
}

/**
 * @brief   Draws the contents of one tab.
 * @param[in] tab    The tab, which is open.
 * @param[in] frame  The results worked out for this frame.
 */
void OutputWindow::DrawTab(const PlotTab tab, const FrameResults &frame) {
    if (IsTableTab(tab)) {
        DrawTableTab(tab);
    } else {
        DrawPlotTab(tab, frame);
    }
}

/**
 * @brief   Draws a tab that plots the traces of the frame.
 * @param[in] tab    The tab, which is open and not a table tab.
 * @param[in] frame  The results worked out for this frame.
 */
void OutputWindow::DrawPlotTab(const PlotTab tab, const FrameResults &frame) {
    switch (tab) {
    case PlotTab::TRANSIENT:
        m_TransientTab.Draw(frame, &m_Exporter, &m_References.Transient);
        break;
    case PlotTab::SPECTRUM:
        // The spectrum goes over the stretch the transient statistics measure
        m_SpectrumTab.Draw(frame, m_TransientTab.GetClippedMeasuredSpan());
        break;
    case PlotTab::AC_SWEEP:
        m_ACSweepTab.Draw(frame, &m_Exporter, &m_References.ACSweep);
        break;
    case PlotTab::DC_SWEEP:
        m_DCSweepTab.Draw(frame, &m_References.DCSweep);
        break;
    case PlotTab::NOISE:
        m_NoiseTab.Draw();
        break;
    case PlotTab::SENSITIVITY:
        DrawSensitivity();
        break;
    case PlotTab::S_PARAMETERS:
        m_SParameterTab.Draw(m_Exporter);
        break;
    case PlotTab::HARMONIC_BALANCE:
        if (m_Results.GetLoadPull()) {
            m_LoadPullTab.Draw();
        } else if (m_Results.GetPowerSweep()) {
            m_PowerSweepTab.Draw(m_Exporter);
        } else {
            m_HarmonicBalanceTab.Draw(m_Exporter);
        }
        break;
    case PlotTab::LOOP_STABILITY:
        m_LoopStabilityTab.Draw();
        break;
    default:
        break;
    }
}

/**
 * @brief   Draws a tab that shows its result as tables, which it copies and exports itself.
 * @param[in] tab  The tab, which is open and a table tab.
 */
void OutputWindow::DrawTableTab(const PlotTab tab) {
    switch (tab) {
    case PlotTab::OPERATING_POINT:
        m_OperatingPointTab.Draw(m_Exporter);
        break;
    case PlotTab::TRANSFER_FUNCTION:
        DrawTransferFunctionTab(m_Results, m_Schematic, m_Exporter);
        break;
    case PlotTab::POLE_ZERO:
        m_PoleZeroTab.Draw(m_Exporter);
        break;
    case PlotTab::TRUTH_TABLE:
        DrawTruthTableTab(m_Results, m_Schematic, m_Exporter);
        break;
    case PlotTab::MEASUREMENTS:
        m_MeasurementsTab.Draw(m_Exporter);
        break;
    case PlotTab::MONTE_CARLO:
        DrawMonteCarlo();
        break;
    default:
        break;
    }
}

/**
 * @brief   Draws the Sensitivity tab with the last sensitivity made, DC or AC.
 */
void OutputWindow::DrawSensitivity() {
    if (m_Results.GetACSensitivity()) {
        m_ACSensitivityTab.Draw();
    } else {
        DrawSensitivityTab(m_Results, m_Schematic, m_Preferences, m_Exporter);
    }
}

/**
 * @brief   Draws the Monte Carlo tab, and starts the export of its table as CSV when the tab asks for it.
 */
void OutputWindow::DrawMonteCarlo() {
    if (m_MonteCarloTab.Draw()) {
        m_Exporter.StartText(m_MonteCarloTab.BuildCsv(),
                             m_Schematic.GetFilePath(),
                             GetTabFileSuffix(PlotTab::MONTE_CARLO));
    }
}

/**
 * @brief   A button between the tabs and Export that lists the analyses without a result; picking one opens its tab,
 *          which tells how to run it.
 * @param[in] width  Width of the button, which the tab bar left free.
 */
void OutputWindow::DrawOtherAnalyses(const float width) {
    ImGui::BeginDisabled(m_OtherTabs.empty());
    const bool is_pressed = ImGui::Button(MORE_LABEL, {width, 0.0f});
    ImGui::EndDisabled();
    ImGui::SetItemTooltip(
        "%s",
        std::format("{} other analyses, without a result yet; pick one to see how to run it", m_OtherTabs.size())
            .c_str());
    if (is_pressed) {
        ImGui::SetNextWindowPos({ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y});
        ImGui::OpenPopup("other_analyses");
    }
    if (ImGui::BeginPopup("other_analyses")) {
        ImGui::TextDisabled("No result yet");
        for (const PlotTab tab : m_OtherTabs) {
            if (ImGui::Selectable(GetTabLabel(tab))) {
                m_TabToShow = tab;
            }
        }
        ImGui::EndPopup();
    }
}

/**
 * @brief   Copies the netlist, analysis settings, and summary of the shown tab's results to the clipboard for an AI.
 */
void OutputWindow::DrawCopyForAiButton(const ImVec2 tab_row,
                                       const float tab_row_width,
                                       const float export_width,
                                       const float copy_ai_width,
                                       const float spacing) const {
    ImGui::SetCursorScreenPos({tab_row.x + tab_row_width - export_width - spacing - copy_ai_width, tab_row.y});
    if (ImGui::Button(COPY_AI_LABEL)) {
        ImGui::SetClipboardText(BuildAiSummary(m_Schematic, m_Results, GetTabAnalysis(m_ShownTab)).c_str());
    }
    ImGui::SetItemTooltip("Copy the netlist, analysis settings, and summary of this tab's results for an AI");
}

/**
 * @brief   A plain button apart from the tabs, so it does not read as another page; its popup hangs below it, aligned
 *          to its right edge, so it stays inside the window.
 */
void OutputWindow::DrawExportButton(const ImVec2 tab_row,
                                    const float tab_row_width,
                                    const float export_width,
                                    const FrameResults &frame) {
    ImGui::SetCursorScreenPos({tab_row.x + tab_row_width - export_width, tab_row.y});
    if (ImGui::Button(EXPORT_LABEL) || std::exchange(m_IsExportPopupRequested, false)) {
        m_Exporter.OpenPopup();
    }
    ImGui::SetItemTooltip("Save the plot of this tab as an SVG image, a CSV table, or WAV audio");
    ImGui::SetNextWindowPos({ImGui::GetItemRectMax().x, ImGui::GetItemRectMax().y},
                            ImGuiCond_Appearing,
                            ImVec2(1.0f, 0.0f));
    const bool offers_wav = m_ShownTab == PlotTab::TRANSIENT;
    if (const std::optional<ExportChoice> choice =
            m_Exporter.DrawPopup(GetTabTitle(m_ShownTab), CanExport(frame), HasLongerRun(), offers_wav)) {
        if (choice->Format == ExportFormat::WAV) {
            m_WavExport.OpenPopup(m_TransientTab.GetCabinetIr().IsEnabled());
        } else {
            const std::string suffix =
                std::format("{}{}", GetTabFileSuffix(m_ShownTab), choice->IsWholeRun ? "-whole-run" : "");
            m_Exporter.Start(BuildShownFigure(frame, choice->IsWholeRun, choice->Format == ExportFormat::CSV),
                             choice->Format,
                             m_Schematic.GetFilePath(),
                             suffix);
        }
    }
    if (const auto &transient = m_Results.GetTransient(); offers_wav && transient) {
        static const std::vector<MathTrace> no_math;
        const std::span<const MathTrace> math_traces =
            frame.WholeRunMath != nullptr ? std::span<const MathTrace>(frame.WholeRunMath->Traces) : no_math;
        const WavRenderContext render_context{
            .CircuitPathOrName = m_Schematic.GetFilePath()
                                   ? std::optional<std::string>(m_Schematic.GetFilePath()->string())
                                   : std::nullopt,
            .BackendName = m_Results.GetTransientBackendName(),
            .Transient = m_Results.GetTransientSettings(),
            .PwlSources = CollectPwlSourceReports(m_Schematic),
        };
        m_WavExport.DrawPopup(*transient,
                              m_Results.GetTransientDataVersion(),
                              math_traces,
                              m_TransientTab.GetClippedMeasuredSpan(),
                              m_Schematic,
                              m_Exporter,
                              m_Schematic.GetFilePath(),
                              m_TransientTab.GetCabinetIr(),
                              &render_context);
    }
}

/**
 * @brief   Whether the shown tab has something to export: a result with a measured trace or a math channel. A table tab
 *          exports its tables itself.
 */
bool OutputWindow::CanExport(const FrameResults &frame) const {
    if (IsTableTab(m_ShownTab)) {
        return false;
    }
    switch (m_ShownTab) {
    case PlotTab::TRANSIENT:
        return m_TransientTab.CanExport(frame);
    case PlotTab::SPECTRUM:
        return m_SpectrumTab.CanExport();
    case PlotTab::AC_SWEEP:
        return m_ACSweepTab.CanExport(frame);
    case PlotTab::DC_SWEEP:
        return m_DCSweepTab.CanExport(frame);
    case PlotTab::NOISE:
        return m_NoiseTab.CanExport();
    case PlotTab::SENSITIVITY:
        return m_ACSensitivityTab.CanExport();
    case PlotTab::S_PARAMETERS:
        return m_SParameterTab.CanExport();
    case PlotTab::HARMONIC_BALANCE:
        if (m_Results.GetLoadPull()) {
            return m_LoadPullTab.CanExport();
        }
        return m_Results.GetPowerSweep() ? m_PowerSweepTab.CanExport() : m_HarmonicBalanceTab.CanExport();
    case PlotTab::LOOP_STABILITY:
        return m_LoopStabilityTab.CanExport();
    default:
        return false;
    }
}

/**
 * @brief   Whether the transient plot shows only a window of a longer run that is over, whose every point a CSV table
 *          can hold.
 */
bool OutputWindow::HasLongerRun() const {
    const auto &transient = m_Results.GetTransient();
    return m_ShownTab == PlotTab::TRANSIENT && transient
        && transient->Times.size() > m_Playback.Window.GetWindow().Count && !m_Controls.IsRunning();
}

/**
 * @brief   The figure of the shown tab, which CanExport() has found something to export in; none for a table tab.
 */
ExportFigure
OutputWindow::BuildShownFigure(const FrameResults &frame, const bool is_whole_run, const bool is_table) const {
    if (IsTableTab(m_ShownTab)) {
        return {};
    }
    switch (m_ShownTab) {
    case PlotTab::TRANSIENT:
        return m_TransientTab.BuildFigure(frame, is_whole_run);
    case PlotTab::SPECTRUM:
        return m_SpectrumTab.BuildFigure();
    case PlotTab::AC_SWEEP:
        return m_ACSweepTab.BuildFigure(frame);
    case PlotTab::DC_SWEEP:
        return m_DCSweepTab.BuildFigure(frame);
    case PlotTab::NOISE:
        return m_NoiseTab.BuildFigure();
    case PlotTab::SENSITIVITY:
        return m_ACSensitivityTab.BuildFigure();
    case PlotTab::S_PARAMETERS:
        return m_SParameterTab.BuildFigure(is_table);
    case PlotTab::HARMONIC_BALANCE:
        if (m_Results.GetLoadPull()) {
            return m_LoadPullTab.BuildFigure();
        }
        return m_Results.GetPowerSweep() ? m_PowerSweepTab.BuildFigure() : m_HarmonicBalanceTab.BuildFigure();
    case PlotTab::LOOP_STABILITY:
        return m_LoopStabilityTab.BuildFigure(is_table);
    default:
        return {};
    }
}

} // namespace GUI
