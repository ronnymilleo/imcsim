/**
 * @file    run_status.cpp
 * @brief   The text of the run status in the status bar of the editor, what the last run reported, or how far a run in
 *          progress is, the label of the Run button, and the full report of the last run of an analysis.
 */

#include "analysis/run_status.h"

#include "base/text_fitting.h"
#include "base/theme.h"
#include "imgui.h"
#include "schematic/shortcuts.h"
#include "spice/spice_value.h"
#include <format>
#include <string>

namespace GUI {

namespace {

bool HasFocusTarget(const std::optional<int> node, const std::vector<std::string> &component_names) {
    return node.has_value() || !component_names.empty();
}

std::optional<DiagnosticFocusTarget> FindErrorFocusTarget(const RunStatus &status) {
    for (const Core::SimulatorMessage &message : status.Messages) {
        if (message.FromErrorStream && HasFocusTarget(message.Node, message.ComponentNames)) {
            return DiagnosticFocusTarget{.Node = message.Node, .ComponentNames = message.ComponentNames};
        }
    }
    return std::nullopt;
}

bool DrawClickableDiagnostic(const std::string_view id,
                             const std::string &text,
                             const ImVec4 &color,
                             const bool is_clickable) {
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    bool is_clicked = false;
    if (is_clickable) {
        ImGui::PushID(id.data(), id.data() + id.size());
        is_clicked = ImGui::Selectable(text.c_str(), false, ImGuiSelectableFlags_DontClosePopups);
        ImGui::SetItemTooltip("Click to focus on the schematic");
        ImGui::PopID();
    } else {
        ImGui::TextUnformatted(text.c_str());
    }
    ImGui::PopStyleColor();
    return is_clicked;
}

} // namespace

/**
 * @brief   "Transient running", with the share done when the run reports one.
 * @param[in] analysis_name  Display name of the running analysis.
 * @param[in] is_stopping    Whether cancellation has been requested for the run.
 * @param[in] progress       Fraction completed from 0 to 1, or 0 when unreported.
 * @return  Status text such as "Transient running, 45%" or "Stopping Transient".
 */
std::string FormatRunProgress(const std::string_view analysis_name, const bool is_stopping, const double progress) {
    if (is_stopping) {
        return std::format("Stopping {}", analysis_name);
    }
    if (progress > 0.0) {
        return std::format("{} running, {:.0f}%", analysis_name, progress * 100.0);
    }
    return std::format("{} running", analysis_name);
}

/**
 * @brief   Formats a simulated instant with fixed decimals per engineering decade so live readouts do not jitter.
 * @param[in] seconds  Simulated time in seconds.
 * @return  Formatted time with unit, such as "12.34ms".
 */
std::string FormatLiveTime(const double seconds) {
    return std::format("{}s", Core::FormatMeasurement(seconds));
}

/**
 * @brief   "Transient live at 12.50ms", or paused: a live run has no end to count toward, so it tells how far it has
 *          got.
 * @param[in] is_paused  Whether the live transient is paused.
 * @param[in] transient  Transient result accumulated so far, or none before the first chunk arrives.
 * @return  Status text naming the live or paused state and the latest simulated time when points exist.
 */
std::string FormatLiveProgress(const bool is_paused, const std::optional<Core::Transient> &transient) {
    const char *state = is_paused ? "paused" : "live";
    if (!transient || transient->Times.empty()) {
        return std::format("Transient {}", state);
    }
    return std::format("Transient {} at {}", state, FormatLiveTime(transient->Times.back()));
}

/**
 * @brief   "2000 time steps in 41ms" for a transient, "41ms" for another analysis: how much the last run made and how
 *          long it took, or empty when the run was live and kept pace with the clock.
 * @param[in] seconds    Wall time of the run in seconds, or none for a live run.
 * @param[in] analysis   Analysis that produced the run.
 * @param[in] transient  Transient result, used to report the number of time steps when analysis is TRANSIENT.
 * @return  Summary of the run duration (with step count for a transient), or empty when seconds is unset.
 */
std::string DescribeRunCost(const std::optional<double> seconds,
                            const Analysis analysis,
                            const std::optional<Core::Transient> &transient) {
    if (!seconds) {
        return {};
    }
    const std::string time = std::format("{}s", Core::FormatValue(*seconds));
    if (analysis == Analysis::TRANSIENT && transient) {
        return std::format("{} time steps in {}", transient->Times.size(), time);
    }
    return time;
}

/**
 * @brief   The label of the Run button at the foot of the analysis settings, with the key that presses it.
 * @param[in] action  What the button does now.
 * @return  "Run" or "Continue" with the key of the Run command, such as "Run (F5)"; "Stop" alone, since the key never
 *          stops a run.
 */
std::string GetRunButtonLabel(const RunAction action) {
    switch (action) {
    case RunAction::STOP:
        return "Stop";
    case RunAction::CONTINUE:
        return NameWithShortcut("Continue", EditorCommand::RUN);
    case RunAction::RUN:
    default:
        return NameWithShortcut("Run", EditorCommand::RUN);
    }
}

/**
 * @brief   What the last run reported, in the tone its outcome asks for; a run in progress takes the place of that
 *          report.
 * @param[in] controls   Controls holding the active and last-completed run states.
 * @param[in] transient  Current transient result, used for live time and step counts.
 * @return  Status-bar line for the active or last run, or an empty line when nothing has run yet.
 */
RunStatusLine DescribeRunStatus(const AnalysisControls &controls, const std::optional<Core::Transient> &transient) {
    if (controls.IsLive() && !controls.IsStopping()) {
        return {.Text = FormatLiveProgress(controls.IsLivePaused(), transient),
                .IsRunning = true,
                .WidestText = "Transient paused at 888.8ms"};
    }
    if (const std::optional<Analysis> running = controls.GetRunningAnalysis()) {
        return {.Text = FormatRunProgress(GetAnalysisName(*running), controls.IsStopping(), controls.GetRunProgress()),
                .IsRunning = true};
    }
    const std::optional<Analysis> last_run = controls.GetLastRun();
    if (!last_run) {
        return {};
    }
    const std::string_view name = GetAnalysisName(*last_run);
    switch (controls.GetOutcome(*last_run)) {
    case RunOutcome::SUCCEEDED:
        return {.Text = std::format("{} done", name),
                .Detail = DescribeRunCost(controls.GetRunSeconds(*last_run), *last_run, transient)};
    case RunOutcome::SUCCEEDED_WITH_WARNINGS:
        return {.Text = std::format("{} done, with warnings", name),
                .Detail = DescribeRunCost(controls.GetRunSeconds(*last_run), *last_run, transient),
                .Tone = RunStatusTone::WARNING};
    case RunOutcome::STOPPED:
        return {.Text = std::format("{} stopped", name)};
    case RunOutcome::FAILED: {
        const std::optional<std::string> &error = controls.GetError(*last_run);
        return {.Text = std::format("{} failed", name),
                .Detail = error ? std::string(GetFirstLine(*error)) : std::string(),
                .Tone = RunStatusTone::ERROR,
                .TakesWholeLine = true};
    }
    case RunOutcome::NONE:
    default:
        return {};
    }
}

/**
 * @brief   Draws what the last run of an analysis reported: its error or its warnings, structural diagnostics, and the
 *          ngspice output.
 * @param[in] controls  Controls that ran the analysis.
 * @param[in] analysis  Analysis whose last run is shown.
 * @return  The schematic target of a diagnostic clicked by the user, or no value when none was clicked.
 */
std::optional<DiagnosticFocusTarget> DrawRunReport(const AnalysisControls &controls, const Analysis analysis) {
    const RunStatus &status = controls.GetRunStatus(analysis);
    std::optional<DiagnosticFocusTarget> clicked;
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ImGui::GetFontSize() * 30.0f);
    if (status.Error) {
        const std::optional<DiagnosticFocusTarget> error_target = FindErrorFocusTarget(status);
        if (DrawClickableDiagnostic("error", *status.Error, GetErrorTextColor(), error_target.has_value())) {
            clicked = error_target;
        }
    } else if (controls.GetOutcome(analysis) != RunOutcome::NONE) {
        // Without an error, the outcome is None exactly when the analysis has no result
        ImGui::Text("%s done", GetAnalysisName(analysis));
        for (const std::string &warning : controls.GetResultWarnings(analysis)) {
            ImGui::TextColored(GetWarningTextColor(), "%s", warning.c_str());
        }
        if (status.HasNgspiceWarnings()) {
            ImGui::TextColored(GetWarningTextColor(),
                               "ngspice reported warnings; check its output before trusting "
                               "the results");
        }
    } else {
        ImGui::TextDisabled("No results for the current circuit");
    }
    for (std::size_t index = 0; index < status.Diagnostics.size(); ++index) {
        const Core::StructuralDiagnostic &diagnostic = status.Diagnostics[index];
        const bool is_clickable = HasFocusTarget(diagnostic.Node, diagnostic.ComponentNames);
        const std::string id = std::format("diag_{}", index);
        if (DrawClickableDiagnostic(id, diagnostic.Message, GetWarningTextColor(), is_clickable)) {
            clicked = DiagnosticFocusTarget{.Node = diagnostic.Node, .ComponentNames = diagnostic.ComponentNames};
        }
    }
    ImGui::PopTextWrapPos();
    if (status.Messages.empty() || !ImGui::CollapsingHeader("ngspice output")) {
        return clicked;
    }
    for (std::size_t index = 0; index < status.Messages.size(); ++index) {
        const Core::SimulatorMessage &message = status.Messages[index];
        const bool is_clickable = HasFocusTarget(message.Node, message.ComponentNames);
        const ImVec4 color = message.FromErrorStream ? GetWarningTextColor() : ImGui::GetStyleColorVec4(ImGuiCol_Text);
        const std::string id = std::format("msg_{}", index);
        if (DrawClickableDiagnostic(id, message.Text, color, is_clickable)) {
            clicked = DiagnosticFocusTarget{.Node = message.Node, .ComponentNames = message.ComponentNames};
        }
    }
    return clicked;
}

} // namespace GUI
