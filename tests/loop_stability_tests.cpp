/**
 * @file    loop_stability_tests.cpp
 * @brief   Tests for the Core LoopProbe component, CheckLoopStabilitySettings, RunLoopStability on Nodalys and
 *          ngspice, schematic JSON round-tripping, stability verdicts, and Bode/Nyquist SVG/CSV exports.
 */

#include "analysis/analysis_controls.h"
#include "backends/ngspice/ngspice_backend.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/circuit_netlist.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/ground.h"
#include "circuit/components/loop_probe.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/resistor.h"
#include "circuit/components/vcc.h"
#include "circuit/components/voltage_source.h"
#include "implot.h"
#include "nodalys_in_use.h"
#include "plots/loop_stability_view.h"
#include "plots/plot_export.h"
#include "results/result_store.h"
#include "schematic/element_factory.h"
#include "schematic/schematic_file.h"
#include "simulation/analysis_sources.h"
#include "simulation/check_loop_stability.h"
#include "simulation/simulation_backend.h"
#include "simulation/simulator.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <chrono>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

/**
 * @struct  ScopedImPlotContext
 * @brief   Owns temporary ImGui and ImPlot contexts so trace colors and plot exports run headlessly.
 */
struct ScopedImPlotContext {
    ImGuiContext *Gui = ImGui::CreateContext();
    ImPlotContext *Plot = ImPlot::CreateContext();

    ScopedImPlotContext() = default;
    ScopedImPlotContext(const ScopedImPlotContext &) = delete;
    ScopedImPlotContext &operator=(const ScopedImPlotContext &) = delete;

    ~ScopedImPlotContext() noexcept {
        ImPlot::DestroyContext(Plot);
        ImGui::DestroyContext(Gui);
    }
};

/**
 * @struct  OpAmpLoopFixture
 * @brief   Non-inverting gain-of-2 op-amp amplifier (GBW = 1 MHz) with series output resistance and capacitive load,
 *          and a LoopProbe in series with the feedback loop.
 */
struct OpAmpLoopFixture {
    Core::Ground Gnd;
    Core::VCC Vpos;
    Core::VCC Vneg;
    Core::VoltageSource Vin;
    Core::OpAmp Amp;
    Core::Resistor Rout;
    Core::LoopProbe Probe;
    Core::Capacitor Cload;
    Core::Resistor Rfb;
    Core::Resistor Rg;
    Core::Circuit Circuit;

    explicit OpAmpLoopFixture(const double load_capacitance_farads = 1e-9) {
        Vpos.SetName("V1");
        Vpos.SetValue(15.0);
        Vneg.SetName("V2");
        Vneg.SetValue(-15.0);
        Vin.SetName("Vin1");
        Vin.SetValue(1.0);
        Amp.SetName("U1");
        Rout.SetName("R1");
        Rout.SetValue(100.0);
        Probe.SetName("LP1");
        Cload.SetName("C1");
        Cload.SetValue(load_capacitance_farads);
        Rfb.SetName("R2");
        Rfb.SetValue(10e3);
        Rg.SetName("R3");
        Rg.SetValue(10e3);

        // Nodes: 1 = Vin(+), 2 = V-, 3 = U1_out, 4 = Rout_out, 5 = Vout (after LP1), 6 = V+, 7 = V-
        // OpAmp terminal order: {out, non_inverting, inverting, positive_supply, negative_supply}
        Circuit.Add(Gnd, {0});
        Circuit.Add(Vpos, {6});
        Circuit.Add(Vneg, {7});
        Circuit.Add(Vin, {1, 0});
        Circuit.Add(Amp, {3, 1, 2, 6, 7});
        Circuit.Add(Rout, {3, 4});
        Circuit.Add(Probe, {4, 5});
        Circuit.Add(Cload, {5, 0});
        Circuit.Add(Rfb, {5, 2});
        Circuit.Add(Rg, {2, 0});
    }
};

} // namespace

TEST_CASE("LoopProbe acts as a transparent 0 V source in Nodalys and ngspice while ngspice refuses .stb",
          "[loop_stability][component][simulation_backend]") {
    Core::LoopProbe probe;
    probe.SetName("LP1");
    CHECK(probe.GetType() == Core::ComponentType::LOOP_PROBE);
    CHECK(std::string_view(probe.GetTypeName()) == "LoopProbe");
    CHECK(std::string_view(probe.GetNamePrefix()) == "LP");
    CHECK_FALSE(probe.HasValue());
    CHECK(Core::ParseComponentType("LoopProbe") == Core::ComponentType::LOOP_PROBE);
    CHECK(Core::GetElementNames(probe) == std::vector<std::string>{"V-LP1"});
    CHECK(Core::GetCurrentNames(probe) == std::vector<std::string>{"LP1"});

    const std::unique_ptr<Core::Component> copy = probe.Clone();
    CHECK(copy->GetType() == Core::ComponentType::LOOP_PROBE);
    CHECK(copy->GetName() == "LP1");

    OpAmpLoopFixture fixture;
    const std::string netlist = Core::WriteSpiceNetlist(fixture.Circuit, ".op", false);
    CHECK(netlist.contains("V-LP1 4 5 DC 0"));

    // Nodalys operating point keeps closed-loop gain of 2.0 V across LP1 with 0 V drop
    Core::OperatingPointRun nodalys_op;
    {
        const TestSupport::NodalysInUse nodalys;
        nodalys_op = Core::RunOperatingPoint(fixture.Circuit);
    }
    REQUIRE(nodalys_op.Result.has_value());
    CHECK_THAT(nodalys_op.Result->NodeVoltages[4], WithinAbs(2.0, 1e-3));
    CHECK_THAT(nodalys_op.Result->NodeVoltages[5], WithinAbs(2.0, 1e-3));

    // ngspice runs .op seamlessly with LP1 in the circuit, and refuses .stb with a clear explanation
    Core::SetBackend(std::make_unique<Core::NgspiceBackend>());
    const Core::OperatingPointRun ngspice_op = Core::RunOperatingPoint(fixture.Circuit);
    const std::optional<std::string> unsupported = Core::FindUnsupported(Core::GetBackend(),
                                                                         {Core::ComponentType::LOOP_PROBE},
                                                                         Core::AnalysisKind::LOOP_STABILITY);
    const Core::LoopStabilityRun ngspice_stb =
        Core::RunLoopStability(fixture.Circuit, {.Probe = "LP1", .StartFrequency = 10.0, .StopFrequency = 10e6});
    Core::SetBackend(nullptr);

    REQUIRE(ngspice_op.Result.has_value());
    CHECK_THAT(ngspice_op.Result->NodeVoltages[5], WithinAbs(2.0, 1e-3));
    const auto lp_current = std::ranges::find(ngspice_op.Result->Currents, "LP1", &Core::ComponentCurrent::Name);
    REQUIRE(lp_current != ngspice_op.Result->Currents.end());
    CHECK_THAT(lp_current->Current, WithinAbs(2.0 / 20e3, 1e-6));

    REQUIRE(unsupported.has_value());
    CHECK(unsupported->contains("ngspice"));
    CHECK(unsupported->contains("loop stability"));
    REQUIRE_FALSE(ngspice_stb.Result.has_value());
    CHECK(ngspice_stb.Result.error().contains("ngspice"));
}

TEST_CASE("CheckLoopStabilitySettings validates probe placement and RunLoopStability measures op-amp phase margin",
          "[loop_stability]") {
    const TestSupport::NodalysInUse nodalys;
    OpAmpLoopFixture valid_fixture(1e-9);
    CHECK(Core::GetLoopProbes(valid_fixture.Circuit) == std::vector<std::string>{"LP1"});
    CHECK_FALSE(Core::CheckLoopStabilitySettings(valid_fixture.Circuit, {.Probe = "LP1"}).has_value());
    CHECK(Core::CheckLoopStabilitySettings(valid_fixture.Circuit, {.Probe = ""}).has_value());
    CHECK(Core::CheckLoopStabilitySettings(valid_fixture.Circuit, {.Probe = "LP9"}).has_value());
    CHECK(Core::CheckLoopStabilitySettings(valid_fixture.Circuit,
                                           {.Probe = "LP1", .StartFrequency = 1e6, .StopFrequency = 100.0})
              .has_value());

    // Grounded or shorted probe is rejected before reaching the solver
    Core::Ground gnd;
    Core::Resistor r1;
    r1.SetName("R1");
    Core::LoopProbe grounded_probe;
    grounded_probe.SetName("LP1");
    Core::Circuit grounded_circuit;
    grounded_circuit.Add(gnd, {0});
    grounded_circuit.Add(r1, {1, 0});
    grounded_circuit.Add(grounded_probe, {1, 0});
    const std::optional<std::string> grounded_error =
        Core::CheckLoopStabilitySettings(grounded_circuit, {.Probe = "LP1"});
    REQUIRE(grounded_error.has_value());
    CHECK(grounded_error->contains("ground"));

    // RunLoopStability on Nodalys: light capacitive load (1 nF -> second pole at ~1.59 MHz) vs heavy load (50 nF)
    const Core::LoopStabilityRun light_run =
        Core::RunLoopStability(valid_fixture.Circuit,
                               {.Probe = "LP1", .StartFrequency = 10.0, .StopFrequency = 20e6, .PointsPerDecade = 50});
    REQUIRE(light_run.Result.has_value());
    REQUIRE(light_run.Result->UnityGainFrequency.has_value());
    REQUIRE(light_run.Result->PhaseMarginDegrees.has_value());
    CHECK(*light_run.Result->PhaseMarginDegrees > 65.0);

    OpAmpLoopFixture heavy_fixture(50e-9);
    const Core::LoopStabilityRun heavy_run =
        Core::RunLoopStability(heavy_fixture.Circuit,
                               {.Probe = "LP1", .StartFrequency = 10.0, .StopFrequency = 20e6, .PointsPerDecade = 50});
    REQUIRE(heavy_run.Result.has_value());
    REQUIRE(heavy_run.Result->PhaseMarginDegrees.has_value());
    CHECK(*heavy_run.Result->PhaseMarginDegrees < *light_run.Result->PhaseMarginDegrees);
    CHECK(*heavy_run.Result->PhaseMarginDegrees < 25.0);
}

TEST_CASE("LoopProbe, LoopStabilitySettings, verdicts, and Bode/Nyquist exports work end-to-end in GUI",
          "[loop_stability][schematic_file]") {
    const TestSupport::NodalysInUse nodalys;
    const ScopedImPlotContext plot_ctx;

    // Schematic file round-trip of UILoopProbe and LoopStabilitySettings
    GUI::Schematic schematic;
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::GROUND, {0, 4}, GUI::Rotation::R0));
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::RESISTOR, {-4, 0}, GUI::Rotation::R0));
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::LOOP_PROBE, {0, 0}, GUI::Rotation::R0));
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::RESISTOR, {4, 0}, GUI::Rotation::R0));
    schematic.AddWire({-6, 0}, {-6, 4});
    schematic.AddWire({-6, 4}, {0, 4});
    schematic.AddWire({6, 0}, {6, 4});
    schematic.AddWire({0, 4}, {6, 4});

    GUI::SimulationSettings settings = schematic.GetSimulationSettings();
    settings.Selected = GUI::Analysis::LOOP_STABILITY;
    settings.LoopStability = {.Probe = "LP1", .StartFrequency = 5.0, .StopFrequency = 5e6, .PointsPerDecade = 30};
    schematic.SetSimulationSettings(settings);

    const std::string saved_json = GUI::SaveSchematic(schematic.GetElements(), schematic.GetWires(), settings, {});
    const auto loaded = GUI::LoadSchematic(saved_json);
    REQUIRE(loaded.has_value());
    CHECK(loaded->Settings.Selected == GUI::Analysis::LOOP_STABILITY);
    CHECK(loaded->Settings.LoopStability == settings.LoopStability);
    const bool has_loop_probe = std::ranges::any_of(loaded->Elements, [](const std::unique_ptr<GUI::UIElement> &el) {
        return el->GetComponent().GetType() == Core::ComponentType::LOOP_PROBE && el->GetComponent().GetName() == "LP1";
    });
    CHECK(has_loop_probe);

    // AnalysisControls auto-picks LP1 even when LoopStability.Probe was left empty
    settings.LoopStability.Probe.clear();
    schematic.SetSimulationSettings(settings);
    GUI::ResultStore results;
    schematic.SetListener(&results);
    GUI::AnalysisControls controls(schematic, results);
    controls.RunSelected();
    for (int attempt = 0; attempt < 200 && controls.IsRunning(); ++attempt) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        controls.Update();
    }
    controls.Update();
    REQUIRE(results.GetLoopStability().has_value());
    CHECK(results.GetLoopStability()->Probe == "LP1");
    CHECK(GUI::EvaluateLoopStabilityVerdict(*results.GetLoopStability()).State
          == GUI::LoopStabilityState::NO_LOOP_GAIN);

    // Verdicts and Bode + Nyquist SVG/CSV exports on stable and unstable loop results
    Core::LoopStability stable{.Probe = "LP1",
                               .Frequencies = {10.0, 1e3, 1e5},
                               .LoopGain = {{100.0, 0.0}, {0.707, -0.707}, {-0.1, -0.05}},
                               .MagnitudesDecibels = {40.0, 0.0, -19.0},
                               .PhasesDegrees = {0.0, -135.0, -195.0},
                               .UnityGainFrequency = 1e3,
                               .PhaseMarginDegrees = 45.0,
                               .PhaseCrossoverFrequency = 5e4,
                               .GainMarginDecibels = 14.0,
                               .Warnings = {}};
    const GUI::LoopStabilityVerdict stable_verdict = GUI::EvaluateLoopStabilityVerdict(stable);
    CHECK(stable_verdict.State == GUI::LoopStabilityState::STABLE);
    CHECK(stable_verdict.Summary.contains("Stable"));

    Core::LoopStability unstable = stable;
    unstable.PhaseMarginDegrees = -12.0;
    unstable.GainMarginDecibels = -4.0;
    const GUI::LoopStabilityVerdict unstable_verdict = GUI::EvaluateLoopStabilityVerdict(unstable);
    CHECK(unstable_verdict.State == GUI::LoopStabilityState::UNSTABLE);
    CHECK(unstable_verdict.Summary.contains("Unstable"));

    const GUI::ExportFigure bode_figure = GUI::BuildLoopStabilityBodeFigure(stable, {.From = 10.0, .To = 1e5});
    const auto bode_svg = GUI::RenderSvg(bode_figure, {});
    REQUIRE(bode_svg.has_value());
    CHECK(bode_svg->contains("<svg"));
    CHECK(bode_svg->contains("PM = 45.0 deg"));
    const std::string bode_csv = GUI::RenderCsv(bode_figure);
    CHECK(bode_csv.contains("|T(LP1)|"));
    CHECK(bode_csv.contains("Phase(T(LP1))"));

    const GUI::ExportFigure nyquist_figure = GUI::BuildLoopStabilityNyquistFigure(stable, true);
    const auto nyquist_svg = GUI::RenderSvg(nyquist_figure, {});
    REQUIRE(nyquist_svg.has_value());
    CHECK(nyquist_svg->contains("<svg"));
    const std::string nyquist_csv = GUI::RenderCsv(nyquist_figure);
    CHECK(nyquist_csv.contains("T(LP1) real"));
    CHECK(nyquist_csv.contains("T(LP1) imaginary"));
}
