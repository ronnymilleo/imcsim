/**
 * @file    app_frame.h
 * @brief   One frame of the application: the schematic, its runs and results, the windows and the menus, drawn with
 *          Dear ImGui alone, without a window or a GPU.
 */

#ifndef IMCSIM_APP_FRAME_H
#define IMCSIM_APP_FRAME_H

#include "analysis/analysis_controls.h"
#include "analysis/analysis_settings_panel.h"
#include "analysis/auto_rerun.h"
#include "overlays/glow_renderer.h"
#include "results/playback.h"
#include "results/result_store.h"
#include "schematic/examples.h"
#include "schematic/preferences.h"
#include "schematic/schematic.h"
#include "windows/bom_window.h"
#include "windows/easy_control_window.h"
#include "windows/editor_window.h"
#include "windows/explain_window.h"
#include "windows/link_budget_window.h"
#include "windows/netlist_window.h"
#include "windows/output_window.h"
#include "windows/part_editor.h"
#include "windows/preferences_window.h"
#include "windows/properties_window.h"
#include "windows/simulation_window.h"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>

namespace GUI {

/**
 * @class   AppFrame
 * @brief   Owns the schematic, its results, the preferences and the windows, and runs one frame of them at a time.
 * @details A frame goes from ImGui::NewFrame() to ImGui::Render(): it takes in the runs that ended, draws the menus,
 *          the command bar and the windows, applies the preferences and starts the run that follows an edit. It needs
 *          an ImGui and an ImPlot context and nothing else: the Application feeds it the events of its window and
 *          draws what it leaves, and a test can run it with no window at all. Requests from outside a frame, such as a
 *          dropped file or quitting, wait for the next Update().
 */
class AppFrame {
public:
    explicit AppFrame(GlowRenderer &glow_renderer);
    ~AppFrame() = default;
    AppFrame(const AppFrame &) = delete;
    AppFrame &operator=(const AppFrame &) = delete;

    // Frame
    std::string GetWindowTitle() const;
    bool IsQuitConfirmed() const;
    void Update();
    void Update(const std::function<void()> &overlay);
    void StopAudio();

    // Preferences
    Preferences &GetPreferences();
    void LoadPreferencesFile(std::string path);

    // Requests that wait for the next frame
    void RequestExample(const Example &example);
    void RequestImport(std::filesystem::path path);
    void RequestOpenFile(std::filesystem::path path);
    void RequestQuit();

    // State
    AnalysisControls &GetAnalysisControls();
    const AnalysisControls &GetAnalysisControls() const;
    EditorWindow &GetEditorWindow();
    const EditorWindow &GetEditorWindow() const;
    EasyControlWindow &GetEasyControlWindow();
    const EasyControlWindow &GetEasyControlWindow() const;
    OutputWindow &GetOutputWindow();
    const OutputWindow &GetOutputWindow() const;
    TransientPlayback &GetPlayback();
    const ResultStore &GetResults() const;
    Schematic &GetSchematic();
    void SetToolWindowOpen(std::string_view title, bool is_open);

private:
    // Frame state
    bool m_ResetLayout{false};
    /// Size of the main window the dock layout was last laid out for, none before the first frame.
    ImVec2 m_LayoutSize{0.0f, 0.0f};
    /// The user's choices, in a file of their own beside imgui.ini; empty when the data folder is not known.
    std::string m_PreferencesPath;
    Preferences m_SavedPreferences; ///< What the file holds, so the preferences are written only when they change.
    /// Result versions already shown, one per analysis, so each new result opens the Output window once.
    std::size_t m_ShownOperatingPointVersion = 0;
    std::size_t m_ShownTransientVersion = 0;
    std::size_t m_ShownACSweepVersion = 0;
    std::size_t m_ShownDCSweepVersion = 0;
    std::size_t m_ShownNoiseVersion = 0;
    std::size_t m_ShownTransferFunctionVersion = 0;
    std::size_t m_ShownSensitivityVersion = 0;
    std::size_t m_ShownPoleZeroVersion = 0;
    std::size_t m_ShownSParametersVersion = 0;
    std::size_t m_ShownTruthTableVersion = 0;
    std::size_t m_ShownHarmonicBalanceVersion = 0;
    std::size_t m_ShownLoopStabilityVersion = 0;
    std::size_t m_ShownMonteCarloVersion = 0;
    std::size_t m_ShownRunCount = 0; ///< Finished runs seen, so a new failure opens the tab that tells why once.
    AutoRerun m_AutoRerun;           ///< Runs the selected analysis again after edits, when the preference asks for it.

    Schematic m_Schematic; ///< Declared before the windows that refer to it, so it exists when they are built.
    /// The results of the analyses of the schematic, which tells it of every change that drops them.
    ResultStore m_Results;
    Preferences m_Preferences; ///< Declared before the windows that refer to them, so they exist when they are built.
    AnalysisControls m_AnalysisControls{m_Schematic, m_Results};
    AnalysisSettingsPanel m_AnalysisSettings{m_Schematic};
    PartEditor m_PartEditor{m_Schematic, m_Preferences};
    TransientPlayback m_Playback;
    EditorWindow m_EditorWindow;
    EasyControlWindow m_EasyControlWindow;
    PropertiesWindow m_PropertiesWindow{m_PartEditor};
    NetlistWindow m_NetlistWindow{m_Schematic};
    SimulationWindow m_SimulationWindow{m_Schematic, m_AnalysisControls, m_AnalysisSettings};
    OutputWindow m_OutputWindow{m_Schematic, m_Results, m_AnalysisControls, m_Playback, m_Preferences};
    PreferencesWindow m_PreferencesWindow{m_Preferences};
    LinkBudgetWindow m_LinkBudgetWindow{&m_Schematic};
    ExplainWindow m_ExplainWindow{m_Schematic, m_Results};
    BomWindow m_BomWindow{m_Schematic};

    // Preferences
    void ApplyPreferences();

    // Runs
    void FollowRuns();
    void RerunAfterEdits();
    void ShowNewResults();

    // Menus
    void DrawEditMenu();
    void DrawExampleMenu(bool is_inserting);
    void DrawFileMenu();
    void DrawMainMenuBar();
    void DrawToolsMenu();
    void DrawVersion();
    void DrawViewMenu();
    void OpenPreferences();

    // Layout
    void DrawCommandBar();
    void DrawDockSpace();
    void FollowWindowSize(ImGuiID dockspace_id);
    void SetupDefaultLayout(ImGuiID dockspace_id);
};

} // namespace GUI

#endif // IMCSIM_APP_FRAME_H
