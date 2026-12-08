/**
 * @file    analysis_settings_panel_tests.cpp
 * @brief   Headless UI tests for AnalysisSettingsPanel and RunModeSettingsPanel across every analysis and run mode.
 */

#include "analysis/analysis_settings_panel.h"

#include "circuit/components/subcircuit.h"
#include "circuit/components/subcircuit_pin.h"
#include "headless_imgui.h"
#include "imgui.h"
#include "nodalys_in_use.h"
#include "schematic/element_factory.h"
#include "schematic/examples.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include "schematic/simulation_settings.h"
#include "simulation/monte_carlo.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <string_view>

namespace {

template <typename DrawFn>
void RunFrame(TestSupport::HeadlessImGui &gui, DrawFn &&draw) {
    ImGui::NewFrame();
    ImGui::SetNextWindowSize({900.0f, 700.0f}, ImGuiCond_Always);
    if (ImGui::Begin("AnalysisSettingsTestWindow")) {
        draw();
    }
    ImGui::End();
    ImGui::Render();
    gui.FinishFrame();
}

void LoadExampleByName(GUI::Schematic &schematic, const std::string_view file_name) {
    for (const GUI::Example &example : GUI::GetExamples()) {
        if (example.FileName == file_name) {
            auto loaded = GUI::LoadExample(example);
            REQUIRE(loaded.has_value());
            schematic.Replace(std::move(loaded->Elements),
                              std::move(loaded->Wires),
                              loaded->Settings,
                              std::move(loaded->Subcircuits),
                              std::move(loaded->Models));
            schematic.RestoreMeasurements(loaded->Measurements);
            return;
        }
    }
    FAIL("Requested example not found");
}

void BuildRcLoopProbeCircuit(GUI::Schematic &schematic) {
    schematic.Clear();
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {0, 0}, GUI::Rotation::R0));
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::RESISTOR, {6, 0}, GUI::Rotation::R0));
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::LOOP_PROBE, {12, 0}, GUI::Rotation::R0));
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::CAPACITOR, {18, 0}, GUI::Rotation::R0));
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::GROUND, {0, 6}, GUI::Rotation::R0));
    schematic.AddWire({0, -2}, {4, 0});
    schematic.AddWire({8, 0}, {10, 0});
    schematic.AddWire({14, 0}, {16, 0});
    schematic.AddWire({0, 2}, {0, 6});
    schematic.AddWire({20, 0}, {20, 6});
    schematic.AddWire({0, 6}, {20, 6});
}

} // namespace

TEST_CASE("AnalysisSettingsPanel draws empty-circuit hints and reloads when settings version changes",
          "[analysis_settings_panel]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::AnalysisSettingsPanel panel(schematic);

    for (const GUI::Analysis analysis : GUI::ALL_ANALYSES) {
        GUI::SimulationSettings settings = schematic.GetSimulationSettings();
        settings.Selected = analysis;
        if (analysis == GUI::Analysis::SENSITIVITY) {
            settings.SensitivityType = GUI::SensitivityKind::AC;
        } else if (analysis == GUI::Analysis::S_PARAMETERS) {
            settings.SParameters.IsLogarithmic = false;
        } else if (analysis == GUI::Analysis::HARMONIC_BALANCE) {
            settings.HarmonicBalance.SecondTone.IsEnabled = true;
            settings.HarmonicBalance.SecondTone.Truncation = Core::MixingTruncation::BOX;
            settings.HarmonicBalance.PowerSweep.IsEnabled = true;
        }
        schematic.SetSimulationSettings(settings);

        RunFrame(gui, [&] {
            panel.DrawAnalysisPicker();
            panel.DrawSettings();
        });
    }

    // Operating point has no collapsing header before Solver, so NextItemOpen opens the Solver section directly.
    GUI::SimulationSettings solver_view = schematic.GetSimulationSettings();
    solver_view.Selected = GUI::Analysis::OPERATING_POINT;
    solver_view.Solver.Method = Core::IntegrationMethod::GEAR;
    schematic.SetSimulationSettings(solver_view);
    RunFrame(gui, [&] {
        ImGui::SetNextItemOpen(true, ImGuiCond_Always);
        panel.DrawSettings();
    });

    CHECK(schematic.GetSimulationSettings().Selected == GUI::Analysis::OPERATING_POINT);
}

TEST_CASE("AnalysisSettingsPanel renders populated circuits across every analysis and run mode",
          "[analysis_settings_panel]") {
    TestSupport::HeadlessImGui gui;
    TestSupport::NodalysInUse nodalys;
    GUI::Schematic schematic;
    GUI::AnalysisSettingsPanel panel(schematic);

    // Circuit with AC source, resistor, capacitor, and loop probe
    BuildRcLoopProbeCircuit(schematic);
    for (const GUI::Analysis analysis : {GUI::Analysis::TRANSIENT,
                                         GUI::Analysis::AC_SWEEP,
                                         GUI::Analysis::DC_SWEEP,
                                         GUI::Analysis::NOISE,
                                         GUI::Analysis::TRANSFER_FUNCTION,
                                         GUI::Analysis::SENSITIVITY,
                                         GUI::Analysis::POLE_ZERO,
                                         GUI::Analysis::LOOP_STABILITY}) {
        GUI::SimulationSettings settings = schematic.GetSimulationSettings();
        settings.Selected = analysis;
        if (analysis == GUI::Analysis::DC_SWEEP) {
            settings.StepSource = true;
            settings.ParameterStep.Enabled = false;
        } else if (analysis == GUI::Analysis::SENSITIVITY) {
            settings.SensitivityType = GUI::SensitivityKind::AC;
        }
        schematic.SetSimulationSettings(settings);

        RunFrame(gui, [&] {
            panel.DrawAnalysisPicker();
            panel.DrawSettings();
        });
    }

    // Repeatable modes: parameter step (range and list) and Monte Carlo
    for (const bool uses_list : {false, true}) {
        GUI::SimulationSettings step_settings = schematic.GetSimulationSettings();
        step_settings.Selected = GUI::Analysis::TRANSIENT;
        step_settings.StepSource = false;
        step_settings.ParameterStep.Enabled = true;
        step_settings.ParameterStep.Part = "R1";
        step_settings.ParameterStep.UsesList = uses_list;
        step_settings.ParameterStep.List = uses_list ? "500, 1k, 2k" : "";
        step_settings.MonteCarlo.Enabled = false;
        schematic.SetSimulationSettings(step_settings);
        RunFrame(gui, [&] { panel.DrawSettings(); });
    }

    // Load real examples for S-parameters, truth table, Monte Carlo, power sweep, load-pull, and two-tone HB
    for (const std::string_view file_name : {"s_parameters_lc_low_pass.imcsim",
                                             "logic_truth_table.imcsim",
                                             "monte_carlo_rc_low_pass.imcsim",
                                             "hb_power_sweep_amplifier.imcsim",
                                             "hb_load_pull_amplifier.imcsim",
                                             "hb_diode_mixer.imcsim"}) {
        LoadExampleByName(schematic, file_name);
        RunFrame(gui, [&] {
            panel.DrawAnalysisPicker();
            panel.DrawSettings();
        });
    }

    // Single-port warning state for S-parameters and Load-Pull / Power-Sweep
    schematic.Clear();
    auto port = GUI::CreateElement(Core::ComponentType::PIN, {0, 0}, GUI::Rotation::R0);
    static_cast<Core::SubcircuitPinMarker &>(port->GetComponent())
        .SetPort({.IsPort = true, .Number = 1, .ReferenceOhms = 50.0});
    schematic.AddElement(std::move(port));

    GUI::SimulationSettings one_port = schematic.GetSimulationSettings();
    one_port.Selected = GUI::Analysis::S_PARAMETERS;
    one_port.SParameters.IsLogarithmic = true;
    schematic.SetSimulationSettings(one_port);
    RunFrame(gui, [&] { panel.DrawSettings(); });

    one_port.Selected = GUI::Analysis::HARMONIC_BALANCE;
    one_port.HarmonicBalance.PowerSweep.IsEnabled = true;
    one_port.HarmonicBalance.LoadPull.IsEnabled = false;
    schematic.SetSimulationSettings(one_port);
    RunFrame(gui, [&] { panel.DrawSettings(); });

    one_port.HarmonicBalance.PowerSweep.IsEnabled = false;
    one_port.HarmonicBalance.LoadPull.IsEnabled = true;
    schematic.SetSimulationSettings(one_port);
    RunFrame(gui, [&] { panel.DrawSettings(); });
}
