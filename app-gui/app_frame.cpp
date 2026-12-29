/**
 * @file    app_frame.cpp
 * @brief   One frame of the application: the schematic, its runs and results, the windows and the menus, drawn with
 *          Dear ImGui alone, without a window or a GPU.
 */

#include "app_frame.h"

#include "backends/nodalys/nodalys_backend.h"
#include "base/theme.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "results/ai_summary.h"
#include "schematic/schematic_file.h"
#include "schematic/shortcuts.h"
#include "simulation/check_transient.h"
#include "simulation/simulation_backend.h"
#include "windows/dock_layout.h"
#include "windows/tool_icons.h"
#include <SDL3/SDL_log.h>
#include <array>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace GUI {

namespace {

/// Wrap width of the example descriptions, in characters of the current font size.
constexpr float EXAMPLE_TOOLTIP_WIDTH = 30.0f;

// Default layout, as shares of the space being split
/// Width of the side column that holds Properties, the analysis settings and the netlist; narrow, since Properties
/// holds one line until a part is selected.
constexpr float SIDE_COLUMN_SHARE = 0.18f;
/// Height of the analysis settings and the netlist under Properties.
constexpr float SIDE_BOTTOM_SHARE = 0.45f;

} // namespace

/**
 * @brief   Builds the windows around a new, untitled schematic, and makes the results hear of every change of the
 *          schematic that drops them, from the start, so no frame shows a result that no longer matches.
 * @param[in] glow_renderer  Draws the glows of the editor; one that was never initialized draws none, as with no GPU.
 *                           It must outlive the frame.
 */
AppFrame::AppFrame(GlowRenderer &glow_renderer)
    : m_EditorWindow{m_Schematic,
                     m_Results,
                     m_AnalysisControls,
                     m_AnalysisSettings,
                     m_PartEditor,
                     glow_renderer,
                     m_Playback,
                     m_Preferences},
      m_EasyControlWindow{m_Schematic, m_AnalysisControls, [this](const std::size_t index) {
                              if (index < m_Schematic.GetElements().size()) {
                                  m_Schematic.SelectElement(index);
                              }
                              m_EditorWindow.Focus();
                          }} {
    m_Schematic.SetListener(&m_Results);
}

/**
 * @brief   Names the schematic for the title of the main window, with an asterisk while it has unsaved changes, as
 *          editors do.
 * @return  Text such as "rc_filter.imcsim * - imcsim", or "Untitled - imcsim" before the schematic is saved.
 */
std::string AppFrame::GetWindowTitle() const {
    const auto &file_path = m_Schematic.GetFilePath();
    return std::format("{}{} - imcsim",
                       file_path ? file_path->filename().string() : "Untitled",
                       m_Schematic.IsModified() ? " *" : "");
}

/**
 * @brief   Tells whether the application may close.
 * @return  True once a request to quit was confirmed, by the user or because there was nothing to lose.
 */
bool AppFrame::IsQuitConfirmed() const {
    return m_EditorWindow.IsQuitConfirmed();
}

/**
 * @brief   Runs one frame, from ImGui::NewFrame() to ImGui::Render(), which leaves the draw data to show.
 * @note    The platform backend, or a test, sets the display size, the time step and the input of the frame before.
 */
void AppFrame::Update() {
    Update({});
}

/**
 * @brief   Runs one frame from ImGui::NewFrame() to ImGui::Render(), invoking an optional overlay callback just before
 *          ImGui::Render() so foreground annotations join the draw data.
 * @param[in] overlay  Optional callback drawn after all application windows and before ImGui::Render().
 */
void AppFrame::Update(const std::function<void()> &overlay) {
    ImGui::NewFrame();
    // The menu bar goes first so the dockspace fills the space left below it
    DrawMainMenuBar();
    FollowRuns();
    DrawCommandBar();
    DrawDockSpace();

    // Runs even while the editor tab is hidden, so quitting, the menus and the shortcuts work from any window
    m_EditorWindow.Update();
    m_EditorWindow.Render();
    m_EasyControlWindow.Render();
    m_PropertiesWindow.Render();
    m_NetlistWindow.Render();
    m_SimulationWindow.Render();
    m_OutputWindow.Render();
    m_PreferencesWindow.Render();
    m_LinkBudgetWindow.Render();
    m_ExplainWindow.Render();
    m_BomWindow.Render();
    ApplyPreferences();
    RerunAfterEdits();
    // A held mouse button or a focused text field is an interaction in progress, which becomes one undo step
    // once it ends
    if (!ImGui::IsAnyItemActive()) {
        m_Schematic.CommitUndoStep();
    }
    if (overlay) {
        overlay();
    }
    ImGui::Render();
}

/**
 * @brief   Stops active audio playback and destroys its SDL stream before SDL_Quit().
 */
void AppFrame::StopAudio() {
    m_OutputWindow.StopAudio();
}

/**
 * @brief   Gives the choices of the user, which the next frame applies.
 * @return  The preferences, which the frame writes to their file when they change.
 */
Preferences &AppFrame::GetPreferences() {
    return m_Preferences;
}

/**
 * @brief   Reads the preferences from their file and applies them.
 * @param[in] path  The preferences file, where changes are written too; empty to keep them in memory only.
 * @details A missing file is a first start and keeps the defaults; a file that cannot be read keeps them too, with a
 *          line on the log, since the program works the same without it.
 */
void AppFrame::LoadPreferencesFile(std::string path) {
    m_PreferencesPath = std::move(path);
    if (!m_PreferencesPath.empty() && std::filesystem::exists(m_PreferencesPath)) {
        const std::expected<std::string, std::string> text = ReadTextFile(m_PreferencesPath);
        if (text) {
            LoadedPreferences loaded = LoadPreferences(*text);
            for (const std::string &warning : loaded.Warnings) {
                SDL_Log("%s", warning.c_str());
            }
            m_Preferences = std::move(loaded.Choices);
        } else {
            SDL_Log("%s", text.error().c_str());
        }
    }
    m_SavedPreferences = m_Preferences;
    ApplyPreferences();
}

/**
 * @brief   Asks to open an example in place of the schematic, as File > Examples does.
 * @param[in] example  One of GetExamples().
 * @note    The next frame opens it, after asking the user to discard unsaved changes if there are any.
 */
void AppFrame::RequestExample(const Example &example) {
    m_EditorWindow.RequestExample(example);
}

/**
 * @brief   Asks to import a schematic file into the schematic, as when the user drops it on the window.
 * @param[in] path  A schematic file.
 * @note    The next frame starts placing it.
 */
void AppFrame::RequestImport(std::filesystem::path path) {
    m_EditorWindow.RequestImport(std::move(path));
}

/**
 * @brief   Asks to open a schematic file in place of the schematic, as File > Open does once its dialog answers.
 * @param[in] path  A schematic file.
 * @note    The next frame opens it, after asking the user to discard unsaved changes if there are any; the file names
 *          the schematic and the results of the one it replaces are dropped. A file that cannot be read or loaded
 *          leaves the schematic as it was and says why in a popup.
 */
void AppFrame::RequestOpenFile(std::filesystem::path path) {
    m_EditorWindow.RequestOpenFile(std::move(path));
}

/**
 * @brief   Asks to quit, as when the user closes the main window.
 * @note    The next frame confirms it, after asking the user to discard unsaved changes if there are any; check
 *          IsQuitConfirmed() after it.
 */
void AppFrame::RequestQuit() {
    m_EditorWindow.RequestQuit();
}

/**
 * @brief   Gives the runs of the analyses, to press what the command bar offers, such as the Live toggle or the Run
 *          button that stops a run, which no key reaches.
 * @return  The controls the command bar and the analysis settings use; a change made between frames is seen by the
 *          next one, like a press of the command bar.
 */
AnalysisControls &AppFrame::GetAnalysisControls() {
    return m_AnalysisControls;
}

/**
 * @brief   Gives the runs of the analyses, to read how they went.
 * @return  The controls the command bar and the analysis settings use.
 */
const AnalysisControls &AppFrame::GetAnalysisControls() const {
    return m_AnalysisControls;
}

/**
 * @brief   Gives the schematic editor window.
 * @return  Mutable reference to the EditorWindow.
 */
EditorWindow &AppFrame::GetEditorWindow() {
    return m_EditorWindow;
}

/**
 * @brief   Gives the schematic editor window.
 * @return  Const reference to the EditorWindow.
 */
const EditorWindow &AppFrame::GetEditorWindow() const {
    return m_EditorWindow;
}

/**
 * @brief   Gives the Easy Control window.
 * @return  Mutable reference to the EasyControlWindow.
 */
EasyControlWindow &AppFrame::GetEasyControlWindow() {
    return m_EasyControlWindow;
}

/**
 * @brief   Gives the Easy Control window.
 * @return  Const reference to the EasyControlWindow.
 */
const EasyControlWindow &AppFrame::GetEasyControlWindow() const {
    return m_EasyControlWindow;
}

/**
 * @brief   Gives the Output window.
 * @return  Mutable reference to the OutputWindow.
 */
OutputWindow &AppFrame::GetOutputWindow() {
    return m_OutputWindow;
}

/**
 * @brief   Gives the Output window, to read which result it shows.
 * @return  The window of the results.
 */
const OutputWindow &AppFrame::GetOutputWindow() const {
    return m_OutputWindow;
}

/**
 * @brief   Gives the transient playback state shared by the editor and the Output window.
 * @return  Mutable reference to the TransientPlayback.
 */
TransientPlayback &AppFrame::GetPlayback() {
    return m_Playback;
}

/**
 * @brief   Gives the results of the analyses of the schematic.
 * @return  The results, as the windows read them.
 */
const ResultStore &AppFrame::GetResults() const {
    return m_Results;
}

/**
 * @brief   Gives the schematic being edited.
 * @return  The schematic; a change made between frames is seen by the next one, like an edit in the editor.
 */
Schematic &AppFrame::GetSchematic() {
    return m_Schematic;
}

/**
 * @brief   Opens or closes one of the auxiliary windows by its window title (such as "Bill of Materials" or "Link
 *          Budget").
 * @param[in] title    Window title matching AppWindow::GetWindowTitle().
 * @param[in] is_open  Whether the window should be open and focused.
 */
void AppFrame::SetToolWindowOpen(const std::string_view title, const bool is_open) {
    for (AppWindow *window : {static_cast<AppWindow *>(&m_EasyControlWindow),
                              static_cast<AppWindow *>(&m_PropertiesWindow),
                              static_cast<AppWindow *>(&m_NetlistWindow),
                              static_cast<AppWindow *>(&m_SimulationWindow),
                              static_cast<AppWindow *>(&m_OutputWindow),
                              static_cast<AppWindow *>(&m_PreferencesWindow),
                              static_cast<AppWindow *>(&m_LinkBudgetWindow),
                              static_cast<AppWindow *>(&m_ExplainWindow),
                              static_cast<AppWindow *>(&m_BomWindow)}) {
        if (window->GetWindowTitle() == title) {
            window->SetOpen(is_open);
            if (is_open) {
                window->Focus();
            }
        }
    }
}

/**
 * @brief   The theme is global to ImGui, so it follows the preferences here; the windows read the other choices
 *          themselves; the simulation backend follows here too, switched once no run holds it.
 * @details Writing only when something changed keeps the file untouched frame after frame, and a failed write is logged
 *          once.
 */
void AppFrame::ApplyPreferences() {
    if (const std::optional<std::size_t> theme = FindTheme(m_Preferences.Theme); theme && *theme != GetThemeIndex()) {
        SetTheme(*theme);
    }
    const SimulationEngine engine = m_Preferences.Engine;
    // The worker of a run, a paused live one too, uses the backend it started on, so the switch waits for its end
    if (GetSimulationEngineName(engine) != Core::GetBackend().GetName() && !m_AnalysisControls.IsBackendInUse()) {
        Core::SetBackend(engine == SimulationEngine::NODALYS ? std::make_unique<Core::NodalysBackend>() : nullptr);
    }
    Core::SetTransientMemoryBudgetBytes(static_cast<std::size_t>(m_Preferences.TransientMemoryBudgetGb)
                                        * Core::TRANSIENT_GIBIBYTE);
    if (m_Preferences == m_SavedPreferences) {
        return;
    }
    m_SavedPreferences = m_Preferences;
    if (m_PreferencesPath.empty()) {
        return;
    }
    if (const auto written = WriteTextFile(m_PreferencesPath, SavePreferences(m_Preferences)); !written) {
        SDL_Log("%s", written.error().c_str());
    }
}

/**
 * @brief   Takes in the result of a run that ended, moves the points the plot and the schematic show along it, and
 *          opens the Output window on a new result.
 */
void AppFrame::FollowRuns() {
    // Takes in the result of a run that ended, so ShowNewResults() sees it in the same frame
    m_AnalysisControls.Update();
    // The window of points that the plot shows and the schematic plays follows a run whichever window is in front. A
    // live run is seen a stop time at a time, however many points that is
    const std::optional<Core::Transient> &transient = m_Results.GetTransient();
    m_Playback.Window.SetSpan(m_AnalysisControls.IsLiveResult()
                                  ? std::optional(m_Schematic.GetSimulationSettings().Transient.StopTime)
                                  : std::nullopt);
    m_Playback.Window.Update(transient ? &*transient : nullptr,
                             m_Results.GetTransientVersion(),
                             m_AnalysisControls.IsRunning());
    ShowNewResults();
    m_OutputWindow.UpdateAudio();
}

/**
 * @brief   Seen after the windows drew, so a field still being typed in or a drag still going on holds the run.
 * @details A live run takes part changes by itself, so a run that would be live is never started from here.
 */
void AppFrame::RerunAfterEdits() {
    const Analysis selected = m_Schematic.GetSimulationSettings().Selected;
    const std::optional<Analysis> running = m_AnalysisControls.GetRunningAnalysis();
    const bool would_run_live = m_AnalysisControls.IsLiveModeOn() && !m_AnalysisControls.FindLiveObstacle();
    const AutoRerunFrame frame{
        .IsEnabled = m_Preferences.RerunOnEdit,
        .SettleSeconds = m_Preferences.RerunDelaySeconds,
        .Time = ImGui::GetTime(),
        .CircuitVersion = m_Schematic.GetCircuitVersion(),
        .DocumentVersion = m_Schematic.GetDocumentVersion(),
        .HasRunToFollow = m_AnalysisControls.GetOutcome(selected) != RunOutcome::NONE || running == selected,
        .IsEditing = ImGui::IsAnyItemActive(),
        .IsMonteCarlo = IsMonteCarloRun(m_Schematic.GetSimulationSettings()),
        .IsRunBlocked = running.has_value() || would_run_live,
    };
    if (m_AutoRerun.Update(frame)) {
        m_AnalysisControls.RunSelected();
    }
}

/**
 * @brief   A new result of any analysis, or a failed run, opens the Output window on its tab, in front unless the user
 *          turned that off; the operating point and the transient also show on the schematic, so running one is enough
 *          to see it, and a new transient plays from its start.
 * @details Versions also change when results are dropped, which opens nothing.
 */
void AppFrame::ShowNewResults() {
    if (m_Results.GetTransientVersion() != m_ShownTransientVersion) {
        m_Playback.Reset();
    }
    // A live run is played on the schematic, so its results never take the front from it
    const auto show_if_new =
        [this](std::size_t &shown, const std::size_t version, const bool has_result, const PlotTab tab) {
            if (std::exchange(shown, version) != version && has_result) {
                m_OutputWindow.ShowTab(tab, !m_AnalysisControls.IsLive());
            }
        };
    show_if_new(m_ShownOperatingPointVersion,
                m_Results.GetOperatingPointVersion(),
                m_Results.GetOperatingPoint().has_value(),
                PlotTab::OPERATING_POINT);
    show_if_new(m_ShownTransientVersion,
                m_Results.GetTransientVersion(),
                m_Results.GetTransient().has_value(),
                PlotTab::TRANSIENT);
    show_if_new(m_ShownACSweepVersion,
                m_Results.GetACSweepVersion(),
                m_Results.GetACSweep().has_value(),
                PlotTab::AC_SWEEP);
    show_if_new(m_ShownDCSweepVersion,
                m_Results.GetDCSweepVersion(),
                m_Results.GetDCSweep().has_value(),
                PlotTab::DC_SWEEP);
    show_if_new(m_ShownNoiseVersion, m_Results.GetNoiseVersion(), m_Results.GetNoise().has_value(), PlotTab::NOISE);
    show_if_new(m_ShownTransferFunctionVersion,
                m_Results.GetTransferFunctionVersion(),
                m_Results.GetTransferFunction().has_value(),
                PlotTab::TRANSFER_FUNCTION);
    show_if_new(m_ShownSensitivityVersion,
                m_Results.GetSensitivityVersion(),
                m_Results.GetSensitivity().has_value() || m_Results.GetACSensitivity().has_value(),
                PlotTab::SENSITIVITY);
    show_if_new(m_ShownPoleZeroVersion,
                m_Results.GetPoleZeroVersion(),
                m_Results.GetPoleZero().has_value(),
                PlotTab::POLE_ZERO);
    show_if_new(m_ShownSParametersVersion,
                m_Results.GetSParametersVersion(),
                m_Results.GetSParameters().has_value(),
                PlotTab::S_PARAMETERS);
    show_if_new(m_ShownTruthTableVersion,
                m_Results.GetTruthTableVersion(),
                m_Results.GetTruthTable().has_value(),
                PlotTab::TRUTH_TABLE);
    show_if_new(m_ShownHarmonicBalanceVersion,
                m_Results.GetHarmonicBalanceVersion(),
                m_Results.GetHarmonicBalance().has_value(),
                PlotTab::HARMONIC_BALANCE);
    show_if_new(m_ShownLoopStabilityVersion,
                m_Results.GetLoopStabilityVersion(),
                m_Results.GetLoopStability().has_value(),
                PlotTab::LOOP_STABILITY);
    // After the analyses, so the table of a Monte Carlo run is what shows in front of the traces it came with
    show_if_new(m_ShownMonteCarloVersion,
                m_Results.GetMonteCarloVersion(),
                m_Results.GetMonteCarlo().has_value(),
                PlotTab::MONTE_CARLO);
    const std::optional<Analysis> last_run = m_AnalysisControls.GetLastRun();
    if (std::exchange(m_ShownRunCount, m_AnalysisControls.GetFinishedRunCount())
            != m_AnalysisControls.GetFinishedRunCount()
        && last_run && m_AnalysisControls.GetOutcome(*last_run) == RunOutcome::FAILED) {
        m_OutputWindow.ShowTab(GetAnalysisTab(*last_run));
    }
}

void AppFrame::DrawEditMenu() {
    if (!ImGui::BeginMenu("Edit")) {
        return;
    }
    m_EditorWindow.DrawEditMenuItems();
    if (ImGui::MenuItem("Copy Circuit & Results for AI")) {
        ImGui::SetClipboardText(BuildAiSummary(m_Schematic, m_Results).c_str());
    }
    ImGui::SetItemTooltip("Copy the netlist, analysis settings, and result summary as Markdown for an AI");
    ImGui::Separator();
    if (ImGui::MenuItem("Preferences...", IMCSIM_SHORTCUT ",")) {
        OpenPreferences();
    }
    ImGui::EndMenu();
}

/**
 * @brief   Lists the examples by group, each with its description as a tooltip.
 * @param[in] is_inserting  Whether a pick adds the example to the schematic, rather than opening it in its place.
 */
void AppFrame::DrawExampleMenu(const bool is_inserting) {
    for (const char *group : GetExampleGroups()) {
        if (!ImGui::BeginMenu(group)) {
            continue;
        }
        for (const Example &example : GetExamples()) {
            if (std::string_view(example.Group) != group) {
                continue;
            }
            if (ImGui::MenuItem(example.Title)) {
                if (is_inserting) {
                    m_EditorWindow.RequestInsertExample(example);
                } else {
                    m_EditorWindow.RequestExample(example);
                }
            }
            if (ImGui::BeginItemTooltip()) {
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * EXAMPLE_TOOLTIP_WIDTH);
                ImGui::TextUnformatted(example.Description);
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        }
        ImGui::EndMenu();
    }
}

void AppFrame::DrawFileMenu() {
    if (!ImGui::BeginMenu("File")) {
        return;
    }
    m_EditorWindow.DrawFileMenuItems();
    ImGui::Separator();
    // The same list twice: Examples opens one in place of the schematic, Insert Example adds one to it
    if (ImGui::BeginMenu("Examples")) {
        DrawExampleMenu(false);
        ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Insert Example")) {
        DrawExampleMenu(true);
        ImGui::EndMenu();
    }
    ImGui::Separator();
    // Quitting asks the editor first, like closing the window
    if (ImGui::MenuItem("Quit", GetShortcutLabel(EditorCommand::QUIT))) {
        m_EditorWindow.RequestQuit();
    }
    ImGui::EndMenu();
}

void AppFrame::DrawMainMenuBar() {
    // Ctrl+comma opens the preferences in most desktop programs
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Comma, ImGuiInputFlags_RouteGlobal)) {
        OpenPreferences();
    }
    if (!ImGui::BeginMainMenuBar()) {
        return;
    }
    DrawFileMenu();
    DrawEditMenu();
    DrawViewMenu();
    DrawToolsMenu();
    DrawVersion();
    ImGui::EndMainMenuBar();
}

/**
 * @brief   The calculators that answer in closed form, apart from the schematic and its runs; each item shows or hides
 *          its window, as the windows of the View menu do.
 */
void AppFrame::DrawToolsMenu() {
    if (!ImGui::BeginMenu("Tools")) {
        return;
    }
    for (AppWindow *window : {static_cast<AppWindow *>(&m_LinkBudgetWindow),
                              static_cast<AppWindow *>(&m_ExplainWindow),
                              static_cast<AppWindow *>(&m_BomWindow)}) {
        bool is_open = window->IsOpen();
        if (ImGui::MenuItem(window->GetWindowTitle().c_str(), nullptr, &is_open)) {
            window->SetOpen(is_open);
            if (is_open) {
                window->Focus();
            }
        }
    }
    ImGui::EndMenu();
}

/**
 * @brief   Shows the version at the right end of the menu bar, out of the way.
 */
void AppFrame::DrawVersion() {
    const std::string version = std::format("imcsim {}", IMCSIM_VERSION);
    ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::CalcTextSize(version.c_str()).x
                    - ImGui::GetStyle().ItemSpacing.x * 2.0f);
    ImGui::TextDisabled("%s", version.c_str());
}

void AppFrame::DrawViewMenu() {
    if (!ImGui::BeginMenu("View")) {
        return;
    }
    m_EditorWindow.DrawViewMenuItems();
    ImGui::Separator();
    m_PreferencesWindow.DrawViewMenuItems();
    ImGui::Separator();
    // The editor cannot be closed, so only the side and companion windows are listed
    const std::array<AppWindow *, 6> closable_windows = {&m_EasyControlWindow,
                                                         &m_PropertiesWindow,
                                                         &m_NetlistWindow,
                                                         &m_SimulationWindow,
                                                         &m_OutputWindow,
                                                         &m_ExplainWindow};
    for (AppWindow *window : closable_windows) {
        bool open = window->IsOpen();
        if (ImGui::MenuItem(window->GetWindowTitle().c_str(), nullptr, &open)) {
            window->SetOpen(open);
        }
    }
    ImGui::Separator();
    // DrawDockSpace() applies it right after the menu; the windows keep their open state and dock back in place
    if (ImGui::MenuItem("Reset Layout")) {
        m_ResetLayout = true;
    }
    ImGui::EndMenu();
}

void AppFrame::OpenPreferences() {
    m_PreferencesWindow.SetOpen(true);
    m_PreferencesWindow.Focus();
}

/**
 * @brief   The command bar of the editor, as one fixed row under the menu bar across the whole window, so Run stays in
 * one place whatever the docking.
 * @note    Call it before the dockspace, which takes the room the bar leaves.
 */
void AppFrame::DrawCommandBar() {
    const ImGuiStyle &style = ImGui::GetStyle();
    const float height = GetToolButtonSide() + style.WindowPadding.y * 2.0f;
    constexpr ImGuiWindowFlags BAR_FLAGS =
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse;
    if (ImGui::BeginViewportSideBar("##command_bar", ImGui::GetMainViewport(), ImGuiDir_Up, height, BAR_FLAGS)) {
        m_EditorWindow.DrawCommandBar();
    }
    ImGui::End();
}

/**
 * @brief   Submits the dockspace that fills the main window under the bars, built anew when the layout was reset or
 *          imgui.ini holds none.
 */
void AppFrame::DrawDockSpace() {
    // A fixed ID lets the layout be rebuilt before the dockspace is submitted this frame
    const ImGuiID dockspace_id = ImGui::GetID("MainDockSpace");
    if (m_ResetLayout) {
        ImGui::DockBuilderRemoveNode(dockspace_id);
        m_ResetLayout = false;
    }
    // No node means imgui.ini has no saved layout, or it was just reset, so the default one is built
    if (ImGui::DockBuilderGetNode(dockspace_id) == nullptr) {
        ImGui::DockBuilderAddNode(dockspace_id, ImGuiDockNodeFlags_DockSpace);
        SetupDefaultLayout(dockspace_id);
    }
    FollowWindowSize(dockspace_id);
    ImGui::DockSpaceOverViewport(dockspace_id, ImGui::GetMainViewport());
}

/**
 * @brief   Scales the dock layout with the main window, so each window keeps its share instead of the schematic taking
 *          the whole change in size.
 * @param[in] dockspace_id  ID of the main dockspace, whose node must exist.
 * @note    A minimized window has no size, so it changes nothing and the layout is scaled from its last real size.
 */
void AppFrame::FollowWindowSize(const ImGuiID dockspace_id) {
    const ImVec2 work_size = ImGui::GetMainViewport()->WorkSize;
    if (work_size.x <= 0.0f || work_size.y <= 0.0f) {
        return;
    }
    ImGuiDockNode *root = ImGui::DockBuilderGetNode(dockspace_id);
    if (root == nullptr) {
        return;
    }
    const ImVec2 laid_out_size = GetLaidOutSize(*root, m_LayoutSize);
    const bool has_size = laid_out_size.x > 0.0f && laid_out_size.y > 0.0f;
    if (has_size && (work_size.x != laid_out_size.x || work_size.y != laid_out_size.y)) {
        ScaleDockLayout(*root, {work_size.x / laid_out_size.x, work_size.y / laid_out_size.y});
    }
    m_LayoutSize = work_size;
}

/**
 * @brief   Schematic, Easy Control and Output share the central dock node as tabs, and a column on the right holds
 *          Properties over Analysis Settings, Netlist and Explain the solve.
 * @details Keeping the three main views tabbed gives plots and schematics full width on smaller screens; users may
 *          still drag Output or Easy Control to split them side by side. Must run before the windows are drawn. A
 *          split returns the new node in the given direction and leaves the rest in its last argument.
 */
void AppFrame::SetupDefaultLayout(ImGuiID dockspace_id) {
    ImGui::DockBuilderSetNodeSize(dockspace_id, ImGui::GetMainViewport()->WorkSize);
    ImGuiID editor_id = dockspace_id;
    ImGuiID properties_id =
        ImGui::DockBuilderSplitNode(editor_id, ImGuiDir_Right, SIDE_COLUMN_SHARE, nullptr, &editor_id);
    const ImGuiID settings_id =
        ImGui::DockBuilderSplitNode(properties_id, ImGuiDir_Down, SIDE_BOTTOM_SHARE, nullptr, &properties_id);
    ImGui::DockBuilderDockWindow(m_EditorWindow.GetWindowTitle().c_str(), editor_id);
    ImGui::DockBuilderDockWindow(m_EasyControlWindow.GetWindowTitle().c_str(), editor_id);
    ImGui::DockBuilderDockWindow(m_OutputWindow.GetWindowTitle().c_str(), editor_id);
    ImGui::DockBuilderDockWindow(m_PropertiesWindow.GetWindowTitle().c_str(), properties_id);
    ImGui::DockBuilderDockWindow(m_SimulationWindow.GetWindowTitle().c_str(), settings_id);
    ImGui::DockBuilderDockWindow(m_NetlistWindow.GetWindowTitle().c_str(), settings_id);
    ImGui::DockBuilderDockWindow(m_ExplainWindow.GetWindowTitle().c_str(), settings_id);
    ImGui::DockBuilderFinish(dockspace_id);
    m_EditorWindow.Focus();
}

} // namespace GUI
