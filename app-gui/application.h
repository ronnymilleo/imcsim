/**
 * @file    application.h
 * @brief   Top-level application: owns the window, the GPU device, Dear ImGui and the main loop.
 */

#ifndef IMCSIM_APPLICATION_H
#define IMCSIM_APPLICATION_H

#include "analysis/analysis_controls.h"
#include "analysis/analysis_settings_panel.h"
#include "analysis/auto_rerun.h"
#include "overlays/glow_renderer.h"
#include "results/playback.h"
#include "results/result_store.h"
#include "schematic/preferences.h"
#include "schematic/schematic.h"
#include "windows/editor_window.h"
#include "windows/netlist_window.h"
#include "windows/output_window.h"
#include "windows/part_editor.h"
#include "windows/preferences_window.h"
#include "windows/properties_window.h"
#include "windows/simulation_window.h"

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_video.h>
#include <string>
#include <vector>

namespace GUI {

/**
 * @class   Application
 * @brief   Owns the SDL window, the SDL GPU device and Dear ImGui, and runs the main loop.
 * @details Call Init() once, then Run() if it succeeded, and always finish with Shutdown().
 *          Errors collected during the session are printed to stderr by Shutdown().
 */
class Application {
public:
    Application();
    ~Application() = default;

    int Init();
    int Run();
    void Shutdown();

private:
    // Platform and rendering
    float m_SDLWindowScale{};
    SDL_WindowFlags m_SDLWindowFlags{};
    SDL_Window *m_SDLWindow = nullptr;
    SDL_GPUDevice *m_GPUDevice = nullptr;
    GlowRenderer m_GlowRenderer; ///< Declared before the editor, which draws with it.

    // Application state
    std::vector<std::string> m_Errors;
    bool m_IsOpen{true};
    bool m_ResetLayout{false};
    /// Size of the main window the dock layout was last laid out for, none before the first frame.
    ImVec2 m_LayoutSize{0.0f, 0.0f};
    /// imgui.ini in the user's data folder; ImGui keeps only the pointer, so the path lives here.
    std::string m_SettingsPath;
    /// The user's choices, in a file of their own beside imgui.ini; empty when the data folder is not known.
    std::string m_PreferencesPath;
    Preferences m_SavedPreferences; ///< What the file holds, so the preferences are written only when they change.
    /// Last title given to the window, so it is only set again when the file or its state changes.
    std::string m_WindowTitle;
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
    EditorWindow m_EditorWindow{m_Schematic,
                                m_Results,
                                m_AnalysisControls,
                                m_AnalysisSettings,
                                m_PartEditor,
                                m_GlowRenderer,
                                m_Playback,
                                m_Preferences};
    PropertiesWindow m_PropertiesWindow{m_PartEditor};
    NetlistWindow m_NetlistWindow{m_Schematic};
    SimulationWindow m_SimulationWindow{m_Schematic, m_AnalysisControls, m_AnalysisSettings};
    OutputWindow m_OutputWindow{m_Schematic, m_Results, m_AnalysisControls, m_Playback, m_Preferences};
    PreferencesWindow m_PreferencesWindow{m_Preferences};

    // Errors
    void AddError(const std::string &message);
    void DumpErrors();

    // Initialization
    int InitSDL();
    int InitGPU();
    int InitImGui();

    // Preferences
    void LoadPreferencesFile();
    void ApplyPreferences();

    // Frame
    void PollEvents();
    void NewFrame();
    void Render();
    void DrawMainMenuBar();
    void DrawFileMenu();
    void DrawExampleMenu(bool is_inserting);
    void DrawEditMenu();
    void DrawViewMenu();
    void DrawVersion();
    void OpenPreferences();
    void UpdateWindowTitle();
    void ShowNewResults();
    void RerunAfterEdits();
    void DrawCommandBar();
    void SetupDefaultLayout(ImGuiID dockspace_id);
    void FollowWindowSize(ImGuiID dockspace_id);
    void EndFrame();
};

} // namespace GUI

#endif // IMCSIM_APPLICATION_H
