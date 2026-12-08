/**
 * @file    app_frame_tests.cpp
 * @brief   Tests for the frame of the application run with no window: circuits opened, analyses run with the run key
 *          and their results read back, edits that drop them, and live runs with parts set by hand, as tools/gui_check
 *          does on the real program.
 */

#include "app_frame.h"

#include "circuit/components/potentiometer.h"
#include "circuit/components/switch.h"
#include "digital_models.h"
#include "headless_imgui.h"
#include "imgui_internal.h"
#include "overlays/glow_renderer.h"
#include "schematic/examples.h"
#include "schematic/live_input.h"
#include "schematic/simulation_settings.h"
#include "simulation/simulation_backend.h"
#include "test_printers.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace {

using Catch::Matchers::ContainsSubstring;
using namespace std::chrono_literals;

/// The longest a test waits for a run; a Monte Carlo analysis on a debug build takes the longest.
constexpr auto WAIT_LIMIT = 120s;
/// The pause between two frames while a run goes on, so the frames leave the worker the processor, as vsync does.
constexpr auto FRAME_PAUSE = 2ms;
/// Frames drawn after a run ends: the one that asks the Output window for the tab of the result, and the one that
/// brings it in front.
constexpr int SETTLING_FRAMES = 3;
/// The title of the editor window, which takes the keys of the selection while it has the focus.
constexpr const char *EDITOR_WINDOW_TITLE = "Schematic";
/// Notches of the mouse wheel that turn the potentiometer of the live run, as tools/gui_check turns it.
constexpr float WIPER_NOTCHES = 3.0f;

/**
 * @struct  CircuitRun
 * @brief   A circuit run with the analysis it was saved with, and how its result shows.
 */
struct CircuitRun {
    std::string_view Circuit; ///< An example, or else a circuit of tools/gui_check/fixtures, without its extension.
    GUI::Analysis Analysis;   ///< What the circuit was saved to run, which the run key starts.
    GUI::PlotTab Tab;         ///< The tab of the Output window that shows the result.
    /// What ngspice says when it refuses the run, which Nodalys makes; empty when both engines run it.
    std::string_view NgspiceRefusal = {};
    bool HasLogicParts = false; ///< Whether ngspice needs its digital code models, which a build may lack.
    /// A shorter transient than the circuit was saved with, for a circuit whose whole run is too slow under the
    /// sanitizers; no value runs it as saved.
    std::optional<double> ShorterStopTime = {};
};

/// A stretch of the decade counter that still takes the first two edges of its 1 kHz clock, which starts at 0.5 ms;
/// the 12 ms it was saved with take over two minutes on Nodalys under ThreadSanitizer.
constexpr double DECADE_COUNTER_STOP_TIME = 3e-3;

/// The analyses section of tools/gui_check: every analysis on a circuit made for it.
constexpr std::array ANALYSIS_RUNS = {
    CircuitRun{"voltage_divider", GUI::Analysis::OPERATING_POINT, GUI::PlotTab::OPERATING_POINT},
    CircuitRun{"led_driver", GUI::Analysis::TRANSIENT, GUI::PlotTab::TRANSIENT},
    CircuitRun{"rc_low_pass_filter", GUI::Analysis::AC_SWEEP, GUI::PlotTab::AC_SWEEP},
    CircuitRun{"zener_regulator", GUI::Analysis::DC_SWEEP, GUI::PlotTab::DC_SWEEP},
    CircuitRun{"noise_analysis_rc_low_pass", GUI::Analysis::NOISE, GUI::PlotTab::NOISE},
    CircuitRun{"transfer_function_attenuator", GUI::Analysis::TRANSFER_FUNCTION, GUI::PlotTab::TRANSFER_FUNCTION},
    CircuitRun{"bias_sensitivity", GUI::Analysis::SENSITIVITY, GUI::PlotTab::SENSITIVITY},
    CircuitRun{"ac_sensitivity_sallen_key", GUI::Analysis::SENSITIVITY, GUI::PlotTab::SENSITIVITY, "does not run"},
    CircuitRun{"rlc_low_pass_poles_and_zeros", GUI::Analysis::POLE_ZERO, GUI::PlotTab::POLE_ZERO},
    CircuitRun{"s_parameters_lc_low_pass", GUI::Analysis::S_PARAMETERS, GUI::PlotTab::S_PARAMETERS},
    CircuitRun{"s_parameters_one_port", GUI::Analysis::S_PARAMETERS, GUI::PlotTab::S_PARAMETERS, "two"},
    CircuitRun{"stability_common_emitter", GUI::Analysis::S_PARAMETERS, GUI::PlotTab::S_PARAMETERS},
    CircuitRun{"logic_truth_table", GUI::Analysis::TRUTH_TABLE, GUI::PlotTab::TRUTH_TABLE, {}, true},
    CircuitRun{"harmonic_balance_rectifier",
               GUI::Analysis::HARMONIC_BALANCE,
               GUI::PlotTab::HARMONIC_BALANCE,
               "does not run"},
    // Logic parts, a random source and a node started at a voltage, which the engines treat differently
    CircuitRun{"decade_counter", GUI::Analysis::TRANSIENT, GUI::PlotTab::TRANSIENT, {}, true, DECADE_COUNTER_STOP_TIME},
    CircuitRun{"noise_through_rc_low_pass", GUI::Analysis::TRANSIENT, GUI::PlotTab::TRANSIENT},
    CircuitRun{"astable_multivibrator", GUI::Analysis::TRANSIENT, GUI::PlotTab::TRANSIENT},
};

/**
 * @brief   Finds a circuit of tools/gui_check/fixtures.
 * @param[in] circuit  The name of the file, without its extension.
 * @return  The path of the file, which may not exist.
 */
std::filesystem::path GetFixturePath(const std::string_view circuit) {
    return std::filesystem::path(IMCSIM_GUI_CHECK_FIXTURES) / std::format("{}.imcsim", circuit);
}

/**
 * @class   BackendRestorer
 * @brief   Puts the default backend of the tests back when it goes, since the frame switches the backend to the one
 *          its preferences name.
 */
class BackendRestorer {
public:
    BackendRestorer() = default;

    ~BackendRestorer() { Core::SetBackend(nullptr); }

    BackendRestorer(const BackendRestorer &) = delete;
    BackendRestorer &operator=(const BackendRestorer &) = delete;
};

/**
 * @class   HeadlessApp
 * @brief   The frame of the application on a headless ImGui, driven one frame at a time as the main loop drives it.
 */
class HeadlessApp {
public:
    /**
     * @brief   Builds the frame with an engine in its preferences, which the first frame puts in use.
     * @param[in] engine  The engine that runs the analyses.
     */
    explicit HeadlessApp(const GUI::SimulationEngine engine) { m_Frame.GetPreferences().Engine = engine; }

    GUI::AppFrame &GetFrame() { return m_Frame; }

    /**
     * @brief   Runs one frame, as one pass of the main loop does.
     */
    void Step() {
        m_Frame.Update();
        m_Gui.FinishFrame();
    }

    /**
     * @brief   Presses a key and lets it go, a frame each, as the platform backend reports a key.
     * @param[in] key  The key.
     */
    void PressKey(const ImGuiKey key) {
        ImGui::GetIO().AddKeyEvent(key, true);
        Step();
        ImGui::GetIO().AddKeyEvent(key, false);
        Step();
    }

    /**
     * @brief   Presses a key with the modifier of the shortcuts and lets both go, as the platform backend reports them.
     * @param[in] key  The key, such as Z for Undo.
     * @details The shortcuts are read with Ctrl, which on macOS ImGui takes from the Cmd key, so the modifier sent is
     * the one a user presses on this system.
     */
    void PressShortcut(const ImGuiKey key) {
        ImGuiIO &io = ImGui::GetIO();
        const ImGuiKey modifier = io.ConfigMacOSXBehaviors ? ImGuiMod_Super : ImGuiMod_Ctrl;
        io.AddKeyEvent(modifier, true);
        io.AddKeyEvent(key, true);
        Step();
        io.AddKeyEvent(key, false);
        io.AddKeyEvent(modifier, false);
        Step();
    }

    /**
     * @brief   Gives the editor window the focus, as a click on the canvas does, so it takes the keys of the selection.
     */
    void FocusEditor() {
        ImGui::SetWindowFocus(EDITOR_WINDOW_TITLE);
        Step();
    }

    /**
     * @brief   Opens an example as File > Examples does, or else a circuit of tools/gui_check/fixtures as File > Open
     *          does once its dialog answers, then runs a frame so the request is handled and the preferences applied.
     * @param[in] circuit  The name of the file, without its extension.
     */
    void Open(const std::string_view circuit) {
        const std::string file_name = std::format("{}.imcsim", circuit);
        const auto example = std::ranges::find(GUI::GetExamples(), file_name, &GUI::Example::FileName);
        if (example != GUI::GetExamples().end()) {
            m_Frame.RequestExample(*example);
        } else {
            m_Frame.RequestOpenFile(GetFixturePath(circuit));
        }
        Step();
        REQUIRE_FALSE(m_Frame.GetSchematic().GetElements().empty());
    }

    /**
     * @brief   Runs the selected analysis with the run key and draws frames until it ends, then until its tab is in
     *          front, as the user waits for the status line to say it is done.
     */
    void RunAndWait() {
        PressKey(ImGuiKey_F5);
        StepUntil([this] { return !m_Frame.GetAnalysisControls().GetRunningAnalysis(); });
        for (int frame = 0; frame < SETTLING_FRAMES; ++frame) {
            Step();
        }
    }

    /**
     * @brief   Draws frames until a condition holds, pausing between them as vsync does, so a run on the worker gets
     *          on; fails the test once WAIT_LIMIT goes by.
     * @param[in] is_done  Tells whether to stop, read before each frame.
     */
    template <typename Condition>
    void StepUntil(const Condition &is_done) {
        const auto deadline = std::chrono::steady_clock::now() + WAIT_LIMIT;
        while (!is_done()) {
            REQUIRE(std::chrono::steady_clock::now() < deadline);
            std::this_thread::sleep_for(FRAME_PAUSE);
            Step();
        }
    }

private:
    BackendRestorer m_Backend; ///< Declared first, so the backend goes back after the frame and its runs are gone.
    TestSupport::HeadlessImGui m_Gui;
    GUI::GlowRenderer m_Glow; ///< Never initialized, so it draws no glow, as on a machine without a GPU.
    GUI::AppFrame m_Frame{m_Glow};
};

/**
 * @brief   Names the modal popup in front, such as the one that asks to discard changes.
 * @return  The name of the popup, or an empty text when none is open.
 */
std::string GetOpenModalName() {
    const ImGuiWindow *modal = ImGui::GetTopMostPopupModal();
    return modal != nullptr ? std::string(modal->Name) : std::string();
}

/**
 * @brief   Finds a part of the schematic by its name.
 * @return  Its index among the elements, or no value when no part has the name.
 */
std::optional<std::size_t> FindElement(const GUI::Schematic &schematic, const std::string_view name) {
    const auto &elements = schematic.GetElements();
    const auto found = std::ranges::find_if(elements, [name](const auto &element) {
        return element->GetComponent().GetName() == name;
    });
    if (found == elements.end()) {
        return std::nullopt;
    }
    return static_cast<std::size_t>(std::distance(elements.begin(), found));
}

/**
 * @brief   Selects an analysis, as a pick in the analysis list does.
 */
void Select(GUI::Schematic &schematic, const GUI::Analysis analysis) {
    GUI::SimulationSettings settings = schematic.GetSimulationSettings();
    settings.Selected = analysis;
    schematic.SetSimulationSettings(settings);
}

/**
 * @brief   Ends the transient sooner, as an edit of the stop time in the analysis settings does.
 */
void ShortenTransient(GUI::Schematic &schematic, const double stop_time) {
    GUI::SimulationSettings settings = schematic.GetSimulationSettings();
    REQUIRE(stop_time < settings.Transient.StopTime);
    settings.Transient.StopTime = stop_time;
    schematic.SetSimulationSettings(settings);
}

/**
 * @brief   Arms Live mode on the transient of the circuit open, as the Live toggle of the command bar does, and starts
 *          the run with the run key, then draws frames until its first points are in, as the user waits for the
 *          schematic to light up.
 */
void StartLiveRun(HeadlessApp &app) {
    GUI::AppFrame &frame = app.GetFrame();
    GUI::AnalysisControls &controls = frame.GetAnalysisControls();
    Select(frame.GetSchematic(), GUI::Analysis::TRANSIENT);
    REQUIRE_FALSE(controls.FindLiveObstacle().has_value());
    controls.SetLiveMode(true);
    app.PressKey(ImGuiKey_F5);
    REQUIRE(controls.IsLive());
    app.StepUntil([&frame] { return frame.GetResults().HasResult(GUI::Analysis::TRANSIENT); });
}

/**
 * @brief   Counts the points of the transient shown.
 * @return  The number of time points, or 0 without a transient.
 */
std::size_t CountTransientPoints(const GUI::AppFrame &frame) {
    const std::optional<Core::Transient> &transient = frame.GetResults().GetTransient();
    return transient ? transient->Times.size() : 0;
}

} // namespace

TEST_CASE("A frame runs with no window, names the untitled schematic and quits at once when nothing would be lost",
          "[app_frame]") {
    HeadlessApp app(GUI::SimulationEngine::NGSPICE);
    app.Step();
    app.Step();
    GUI::AppFrame &frame = app.GetFrame();
    CHECK(frame.GetWindowTitle() == "Untitled - imcsim");
    CHECK_FALSE(frame.IsQuitConfirmed());
    frame.RequestQuit();
    app.Step();
    CHECK(frame.IsQuitConfirmed());
}

TEST_CASE("A schematic opened by path takes the place of the one shown, names the window and drops the old results",
          "[app_frame]") {
    HeadlessApp app(GUI::SimulationEngine::NODALYS);
    GUI::AppFrame &frame = app.GetFrame();
    app.Open("voltage_divider");
    app.RunAndWait();
    REQUIRE(frame.GetResults().HasResult(GUI::Analysis::OPERATING_POINT));

    const std::filesystem::path path = GetFixturePath("parameter_step_rc_low_pass");
    frame.RequestOpenFile(path);
    app.Step();
    const GUI::Schematic &schematic = frame.GetSchematic();
    CHECK_FALSE(schematic.GetElements().empty());
    REQUIRE(schematic.GetFilePath().has_value());
    CHECK(*schematic.GetFilePath() == path);
    CHECK_FALSE(schematic.IsModified());
    CHECK(frame.GetWindowTitle() == "parameter_step_rc_low_pass.imcsim - imcsim");
    // The fixture was saved to step an AC sweep, unlike the operating point of the example it replaced
    CHECK(schematic.GetSimulationSettings().Selected == GUI::Analysis::AC_SWEEP);
    CHECK_FALSE(frame.GetResults().HasResult(GUI::Analysis::OPERATING_POINT));
    CHECK(GetOpenModalName().empty());
}

TEST_CASE("A path that is missing or holds no schematic leaves the schematic as it was and says why", "[app_frame]") {
    // A CSV of the fixtures can be read, but it is not a schematic
    const std::filesystem::path path =
        GENERATE(GetFixturePath("no_such_circuit"),
                 std::filesystem::path(IMCSIM_GUI_CHECK_FIXTURES) / "pwl_sine_100_points.csv");
    INFO(path.string());
    HeadlessApp app(GUI::SimulationEngine::NODALYS);
    GUI::AppFrame &frame = app.GetFrame();
    app.Open("voltage_divider");
    const std::size_t element_count = frame.GetSchematic().GetElements().size();

    frame.RequestOpenFile(path);
    app.Step();
    CHECK(frame.GetSchematic().GetElements().size() == element_count);
    CHECK_FALSE(frame.GetSchematic().GetFilePath().has_value());
    CHECK(frame.GetWindowTitle() == "Untitled - imcsim");
    CHECK(GetOpenModalName() == "File messages");
}

TEST_CASE("Opening a schematic by path over unsaved changes asks to discard them first", "[app_frame]") {
    HeadlessApp app(GUI::SimulationEngine::NODALYS);
    GUI::AppFrame &frame = app.GetFrame();
    app.Open("voltage_divider");
    frame.GetSchematic().MarkModified();
    const std::size_t element_count = frame.GetSchematic().GetElements().size();

    frame.RequestOpenFile(GetFixturePath("parameter_step_rc_low_pass"));
    app.Step();
    CHECK(GetOpenModalName() == "Discard changes?");
    CHECK(frame.GetSchematic().GetElements().size() == element_count);
    CHECK_FALSE(frame.GetSchematic().GetFilePath().has_value());
}

TEST_CASE("Every analysis runs from its circuit to a clean result shown in front, or is refused with the reason",
          "[app_frame]") {
    const GUI::SimulationEngine engine = GENERATE(GUI::SimulationEngine::NGSPICE, GUI::SimulationEngine::NODALYS);
    const CircuitRun run = GENERATE(from_range(ANALYSIS_RUNS));
    INFO(std::format("{} on {}", run.Circuit, GUI::GetSimulationEngineName(engine)));
    if (engine == GUI::SimulationEngine::NGSPICE && run.HasLogicParts) {
        SKIP_WITHOUT_DIGITAL_MODELS();
    }
    HeadlessApp app(engine);
    app.Open(run.Circuit);
    GUI::AppFrame &frame = app.GetFrame();
    REQUIRE(frame.GetSchematic().GetSimulationSettings().Selected == run.Analysis);
    if (run.ShorterStopTime) {
        ShortenTransient(frame.GetSchematic(), *run.ShorterStopTime);
    }

    app.RunAndWait();
    const GUI::AnalysisControls &controls = frame.GetAnalysisControls();
    const bool is_refused = engine == GUI::SimulationEngine::NGSPICE && !run.NgspiceRefusal.empty();
    if (is_refused) {
        CHECK(controls.GetOutcome(run.Analysis) == GUI::RunOutcome::FAILED);
        REQUIRE(controls.GetError(run.Analysis).has_value());
        CHECK_THAT(*controls.GetError(run.Analysis),
                   ContainsSubstring(std::string(run.NgspiceRefusal), Catch::CaseSensitive::No));
        CHECK_FALSE(frame.GetResults().HasResult(run.Analysis));
    } else {
        INFO(controls.GetError(run.Analysis).value_or("no error"));
        CHECK(controls.GetOutcome(run.Analysis) == GUI::RunOutcome::SUCCEEDED);
        CHECK(frame.GetResults().HasResult(run.Analysis));
    }
    // A failed run gets the tab of its analysis too, where it tells why
    CHECK(frame.GetOutputWindow().GetShownTab() == run.Tab);
}

TEST_CASE("Stepped parameters, stepped sources and Monte Carlo runs keep the result of every run", "[app_frame]") {
    const GUI::SimulationEngine engine = GENERATE(GUI::SimulationEngine::NGSPICE, GUI::SimulationEngine::NODALYS);
    INFO(GUI::GetSimulationEngineName(engine));
    HeadlessApp app(engine);
    GUI::AppFrame &frame = app.GetFrame();
    const GUI::AnalysisControls &controls = frame.GetAnalysisControls();
    const GUI::ResultStore &results = frame.GetResults();

    SECTION("An AC sweep stepped over a list of resistances keeps one sweep per value") {
        app.Open("parameter_step_rc_low_pass");
        app.RunAndWait();
        CHECK(controls.GetOutcome(GUI::Analysis::AC_SWEEP) == GUI::RunOutcome::SUCCEEDED);
        REQUIRE(results.GetACSweepSteps().has_value());
        CHECK(results.GetACSweepSteps()->Results.size() > 1);
        CHECK(frame.GetOutputWindow().GetShownTab() == GUI::PlotTab::AC_SWEEP);
    }
    SECTION("A DC sweep with a stepped source draws one curve per value of the source") {
        app.Open("bjt_output_characteristics");
        app.RunAndWait();
        CHECK(controls.GetOutcome(GUI::Analysis::DC_SWEEP) == GUI::RunOutcome::SUCCEEDED);
        REQUIRE(results.GetDCSweep().has_value());
        CHECK_FALSE(results.GetDCSweep()->SteppedSource.empty());
        CHECK(results.GetDCSweep()->Curves.size() > 1);
        CHECK(frame.GetOutputWindow().GetShownTab() == GUI::PlotTab::DC_SWEEP);
    }
    SECTION("A Monte Carlo AC sweep fills its table, which shows in front of the traces") {
        app.Open("monte_carlo_rc_low_pass");
        app.RunAndWait();
        CHECK(controls.GetOutcome(GUI::Analysis::AC_SWEEP) == GUI::RunOutcome::SUCCEEDED);
        REQUIRE(results.GetMonteCarlo().has_value());
        CHECK(results.GetMonteCarlo()->Runs.size() > 1);
        CHECK(frame.GetOutputWindow().GetShownTab() == GUI::PlotTab::MONTE_CARLO);
    }
    SECTION("A Monte Carlo operating point fills its table, which shows in front") {
        app.Open("monte_carlo_bias_point");
        app.RunAndWait();
        CHECK(controls.GetOutcome(GUI::Analysis::OPERATING_POINT) == GUI::RunOutcome::SUCCEEDED);
        REQUIRE(results.GetMonteCarlo().has_value());
        CHECK(results.GetMonteCarlo()->Runs.size() > 1);
        CHECK(frame.GetOutputWindow().GetShownTab() == GUI::PlotTab::MONTE_CARLO);
    }
}

TEST_CASE("What an engine cannot run is disabled with the reason, and refused with it if run anyway", "[app_frame]") {
    // Logic gates have no sensitivity analysis on either engine; the others depend on the engine
    struct Refusal {
        GUI::SimulationEngine Engine;
        std::string_view Circuit;
        GUI::Analysis Analysis;
        std::string_view Reason;
    };

    const Refusal refusal =
        GENERATE(Refusal{GUI::SimulationEngine::NGSPICE,
                         "harmonic_balance_rectifier",
                         GUI::Analysis::HARMONIC_BALANCE,
                         "does not run"},
                 Refusal{GUI::SimulationEngine::NODALYS,
                         "controlled_rectifier_half_wave",
                         GUI::Analysis::HARMONIC_BALANCE,
                         "thyristor"},
                 Refusal{GUI::SimulationEngine::NGSPICE, "logic_truth_table", GUI::Analysis::SENSITIVITY, "logic"},
                 Refusal{GUI::SimulationEngine::NODALYS, "logic_truth_table", GUI::Analysis::SENSITIVITY, "logic"});
    INFO(std::format("{} on {}", refusal.Circuit, GUI::GetSimulationEngineName(refusal.Engine)));
    HeadlessApp app(refusal.Engine);
    app.Open(refusal.Circuit);
    GUI::AppFrame &frame = app.GetFrame();
    const auto has_reason = ContainsSubstring(std::string(refusal.Reason), Catch::CaseSensitive::No);

    // The analysis list disables the entry with this reason as its tooltip
    const std::optional<std::string> unsupported =
        Core::FindUnsupported(Core::GetBackend(), frame.GetSchematic().GetCircuit(), GUI::ToKind(refusal.Analysis));
    REQUIRE(unsupported.has_value());
    CHECK_THAT(*unsupported, has_reason);

    Select(frame.GetSchematic(), refusal.Analysis);
    app.RunAndWait();
    const GUI::AnalysisControls &controls = frame.GetAnalysisControls();
    CHECK(controls.GetOutcome(refusal.Analysis) == GUI::RunOutcome::FAILED);
    REQUIRE(controls.GetError(refusal.Analysis).has_value());
    CHECK_THAT(*controls.GetError(refusal.Analysis), has_reason);
}

TEST_CASE("An edit drops the results at once, undo and redo are edits too, and a new run brings the results back",
          "[app_frame]") {
    const GUI::SimulationEngine engine = GENERATE(GUI::SimulationEngine::NGSPICE, GUI::SimulationEngine::NODALYS);
    INFO(GUI::GetSimulationEngineName(engine));
    HeadlessApp app(engine);
    GUI::AppFrame &frame = app.GetFrame();
    GUI::Schematic &schematic = frame.GetSchematic();
    const GUI::AnalysisControls &controls = frame.GetAnalysisControls();
    app.Open("rc_low_pass_filter");
    app.RunAndWait();
    REQUIRE(frame.GetResults().HasResult(GUI::Analysis::AC_SWEEP));
    const std::size_t part_count = schematic.GetElements().size();

    // The capacitor is picked on the canvas, which gives the editor the keys, and the Delete key removes it
    const std::optional<std::size_t> capacitor = FindElement(schematic, "C1");
    REQUIRE(capacitor.has_value());
    app.FocusEditor();
    schematic.SelectElement(*capacitor);
    app.PressKey(ImGuiKey_Delete);
    CHECK(schematic.GetElements().size() == part_count - 1);
    CHECK_FALSE(FindElement(schematic, "C1").has_value());
    CHECK_FALSE(frame.GetResults().HasResult(GUI::Analysis::AC_SWEEP));
    CHECK(controls.GetOutcome(GUI::Analysis::AC_SWEEP) == GUI::RunOutcome::NONE);
    CHECK_THAT(frame.GetWindowTitle(), ContainsSubstring(" *"));

    app.PressShortcut(ImGuiKey_Z);
    CHECK(FindElement(schematic, "C1").has_value());
    CHECK_FALSE(frame.GetResults().HasResult(GUI::Analysis::AC_SWEEP));

    app.RunAndWait();
    CHECK(controls.GetOutcome(GUI::Analysis::AC_SWEEP) == GUI::RunOutcome::SUCCEEDED);
    CHECK(frame.GetResults().HasResult(GUI::Analysis::AC_SWEEP));

    app.PressShortcut(ImGuiKey_Y);
    CHECK_FALSE(FindElement(schematic, "C1").has_value());
    CHECK_FALSE(frame.GetResults().HasResult(GUI::Analysis::AC_SWEEP));
}

TEST_CASE("A file opened over a result leaves none of it behind", "[app_frame]") {
    HeadlessApp app(GUI::SimulationEngine::NODALYS);
    GUI::AppFrame &frame = app.GetFrame();
    app.Open("rc_low_pass_filter");
    app.RunAndWait();
    REQUIRE(frame.GetResults().HasResult(GUI::Analysis::AC_SWEEP));

    app.Open("voltage_divider");
    CHECK_FALSE(frame.GetResults().HasResult(GUI::Analysis::AC_SWEEP));
    CHECK(frame.GetAnalysisControls().GetOutcome(GUI::Analysis::AC_SWEEP) == GUI::RunOutcome::NONE);
}

TEST_CASE("A live transient goes on while a switch is flipped, pauses on Stop and goes on with the run key",
          "[app_frame]") {
    const GUI::SimulationEngine engine = GENERATE(GUI::SimulationEngine::NGSPICE, GUI::SimulationEngine::NODALYS);
    INFO(GUI::GetSimulationEngineName(engine));
    HeadlessApp app(engine);
    GUI::AppFrame &frame = app.GetFrame();
    GUI::Schematic &schematic = frame.GetSchematic();
    GUI::AnalysisControls &controls = frame.GetAnalysisControls();
    app.Open("switches_and_or");
    StartLiveRun(app);
    CHECK(schematic.IsLiveRun());
    CHECK(controls.GetRunAction() == GUI::RunAction::STOP);

    // A click on the switch flips it and hands the change to the run, which keeps its points and goes on
    const std::optional<std::size_t> switch_index = FindElement(schematic, "SW2");
    REQUIRE(switch_index.has_value());
    REQUIRE(schematic.GetElement(*switch_index).GetComponent().GetType() == Core::ComponentType::SWITCH);
    auto &contact = static_cast<Core::Switch &>(schematic.GetElement(*switch_index).GetComponent());
    const bool was_closed = contact.IsClosed();
    const std::size_t circuit_version = schematic.GetCircuitVersion();
    GUI::Flip(contact);
    schematic.MarkLiveChanged(contact);
    app.Step();
    CHECK(contact.IsClosed() != was_closed);
    CHECK(schematic.GetCircuitVersion() == circuit_version);
    CHECK(controls.IsLive());
    CHECK_FALSE(controls.IsLivePaused());
    CHECK(frame.GetResults().HasResult(GUI::Analysis::TRANSIENT));

    // The run key never stops a run, so the Run button, which reads Stop meanwhile, pauses it
    controls.PressRun();
    app.Step();
    CHECK(controls.IsLive());
    CHECK(controls.IsLivePaused());
    CHECK(controls.GetRunAction() == GUI::RunAction::CONTINUE);
    CHECK(frame.GetResults().HasResult(GUI::Analysis::TRANSIENT));

    app.PressKey(ImGuiKey_F5);
    CHECK(controls.IsLive());
    CHECK_FALSE(controls.IsLivePaused());
    CHECK(controls.GetRunAction() == GUI::RunAction::STOP);

    // Discard ends the run and drops what it made
    controls.DiscardLive();
    app.Step();
    CHECK_FALSE(controls.IsLive());
    CHECK_FALSE(schematic.IsLiveRun());
    CHECK_FALSE(frame.GetResults().HasResult(GUI::Analysis::TRANSIENT));
}

TEST_CASE("A live transient takes the potentiometer turned by the wheel and goes on with the new value",
          "[app_frame]") {
    const GUI::SimulationEngine engine = GENERATE(GUI::SimulationEngine::NGSPICE, GUI::SimulationEngine::NODALYS);
    INFO(GUI::GetSimulationEngineName(engine));
    HeadlessApp app(engine);
    GUI::AppFrame &frame = app.GetFrame();
    GUI::Schematic &schematic = frame.GetSchematic();
    const GUI::AnalysisControls &controls = frame.GetAnalysisControls();
    app.Open("potentiometer_live");
    StartLiveRun(app);

    // The wheel over the potentiometer moves its wiper, which its label shows, and hands the change to the run
    const std::optional<std::size_t> potentiometer_index = FindElement(schematic, "RV1");
    REQUIRE(potentiometer_index.has_value());
    REQUIRE(schematic.GetElement(*potentiometer_index).GetComponent().GetType() == Core::ComponentType::POTENTIOMETER);
    auto &potentiometer = static_cast<Core::Potentiometer &>(schematic.GetElement(*potentiometer_index).GetComponent());
    const double wiper_before = potentiometer.GetWiper();
    REQUIRE(GUI::Turn(potentiometer, WIPER_NOTCHES));
    schematic.MarkLiveChanged(potentiometer);
    const std::size_t points_at_turn = CountTransientPoints(frame);
    app.Step();
    CHECK(potentiometer.GetWiper() > wiper_before);
    CHECK(controls.IsLive());
    CHECK_FALSE(controls.IsLivePaused());

    // The run goes on past the turn, with the points made before it kept
    app.StepUntil([&frame, points_at_turn] { return CountTransientPoints(frame) > points_at_turn; });
    CHECK(controls.IsLive());
}
