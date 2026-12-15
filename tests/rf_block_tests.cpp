/**
 * @file    rf_block_tests.cpp
 * @brief   Tests for the Core::RfBlock component, cascade import, schematic persistence, Nodalys/ngspice backends,
 *          and headless Part Editor / Link Budget UI flows.
 */

#include "circuit/components/rf_block.h"

#include "backends/ngspice/ngspice_backend.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/circuit_netlist.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/subcircuit_pin.h"
#include "circuit/rf_cascade.h"
#include "headless_imgui.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "nodalys_in_use.h"
#include "schematic/element_factory.h"
#include "schematic/preferences.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include "simulation/simulation_backend.h"
#include "simulation/simulator.h"
#include "ui_elements/ui_rf_block.h"
#include "windows/link_budget_window.h"
#include "windows/part_editor.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr int UI_FRAMES = 3;

void DrawEditorFrames(TestSupport::HeadlessImGui &gui, GUI::PartEditor &editor) {
    for (int frame = 0; frame < UI_FRAMES; ++frame) {
        ImGui::NewFrame();
        ImGui::Begin("Editor");
        editor.Draw();
        ImGui::End();
        ImGui::Render();
        gui.FinishFrame();
    }
}

void DrawLinkBudgetFrames(TestSupport::HeadlessImGui &gui, GUI::LinkBudgetWindow &window) {
    for (int frame = 0; frame < UI_FRAMES; ++frame) {
        ImGui::NewFrame();
        window.Render();
        ImGui::Render();
        gui.FinishFrame();
    }
}

} // namespace

TEST_CASE("Core::RfBlock validates datasheet parameters and offers RF presets", "[rf_block]") {
    Core::RfBlock block;
    CHECK(block.GetType() == Core::ComponentType::RF_BLOCK);
    CHECK(std::string(block.GetNamePrefix()) == "RF");
    CHECK(std::string(block.GetTypeName()) == "RfBlock");
    CHECK_FALSE(block.HasValue());
    CHECK(Core::RfBlock::IsValidParameters(block.GetParameters()));

    const Core::RfBlockPreset *mixer = Core::FindRfBlockPreset("Mixer");
    REQUIRE(mixer != nullptr);
    block.SetParameters(mixer->Parameters);
    CHECK(Core::MatchRfBlockPreset(block.GetParameters()) == mixer);

    Core::RfBlockParameters invalid = mixer->Parameters;
    invalid.NoiseFigureDecibels = -1.0;
    CHECK_FALSE(Core::RfBlock::IsValidParameters(invalid));
    block.SetParameters(invalid);
    CHECK(block.GetParameters() == mixer->Parameters);

    invalid = mixer->Parameters;
    invalid.InputImpedanceOhms = 0.0;
    CHECK_FALSE(Core::RfBlock::IsValidParameters(invalid));
    invalid = mixer->Parameters;
    invalid.OutputImpedanceOhms = -50.0;
    CHECK_FALSE(Core::RfBlock::IsValidParameters(invalid));
    invalid = mixer->Parameters;
    invalid.LoPhaseNoiseOffsetHz = 0.0;
    CHECK_FALSE(Core::RfBlock::IsValidParameters(invalid));
    invalid = mixer->Parameters;
    invalid.SupplyCurrentAmps = -0.001;
    CHECK_FALSE(Core::RfBlock::IsValidParameters(invalid));
}

TEST_CASE("RF IC blocks round-trip through schematic JSON and report invalid fields", "[rf_block][schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::RF_BLOCK, {4, 6}, GUI::Rotation::R0));
    elements.push_back(GUI::CreateElement(Core::ComponentType::RF_BLOCK, {12, 6}, GUI::Rotation::R0));
    CHECK(elements[0]->GetTerminals() == std::vector<GUI::GridPoint>{{2, 6}, {6, 6}, {4, 8}});

    auto &first = static_cast<Core::RfBlock &>(elements[0]->GetComponent());
    first.SetName("RF1");
    first.SetParameters(Core::FindRfBlockPreset("Mixer")->Parameters);

    auto &second = static_cast<Core::RfBlock &>(elements[1]->GetComponent());
    second.SetName("RF2");
    second.SetParameters({
        .GainDecibels = 12.0,
        .NoiseFigureDecibels = 2.0,
        .InputP1dBDbm = std::nullopt,
        .InputIip3Dbm = std::nullopt,
        .InputImpedanceOhms = 75.0,
        .OutputImpedanceOhms = 50.0,
        .LoPhaseNoiseDbcHz = std::nullopt,
        .LoPhaseNoiseOffsetHz = 1e6,
        .SupplyCurrentAmps = 0.01,
    });

    const auto loaded = GUI::LoadSchematic(GUI::SaveSchematic(elements, {}, {}, {}));
    REQUIRE(loaded.has_value());
    CHECK(loaded->Warnings.empty());
    REQUIRE(loaded->Elements.size() == 2);
    CHECK(static_cast<const Core::RfBlock &>(loaded->Elements[0]->GetComponent()).GetParameters()
          == first.GetParameters());
    CHECK(static_cast<const Core::RfBlock &>(loaded->Elements[1]->GetComponent()).GetParameters()
          == second.GetParameters());

    const auto invalid = GUI::LoadSchematic(
        R"({"format": "imcsim-schematic", "version": 1, "elements": [)"
        R"({"type": "RfBlock", "name": "RF1", "x": 0, "y": 0, "rotation": 0, "rf_block": {"nf_db": -2.0}}], )"
        R"("wires": []})");
    REQUIRE(invalid.has_value());
    CHECK(invalid->Elements.empty());
    REQUIRE(invalid->Warnings.size() == 1);
    CHECK_THAT(invalid->Warnings[0], ContainsSubstring("RF block"));
}

TEST_CASE("CollectRfChain orders RF blocks in signal order and aggregates supply current and LO noise",
          "[rf_block][rf_cascade]") {
    Core::RfBlock lna;
    lna.SetName("RF1");
    lna.SetParameters(Core::FindRfBlockPreset("LNA")->Parameters);

    Core::RfBlock mixer;
    mixer.SetName("RF2");
    mixer.SetParameters(Core::FindRfBlockPreset("Mixer")->Parameters);

    Core::Capacitor coupling;
    coupling.SetName("C1");
    coupling.SetValue(100e-9);

    // Add RF2 before RF1 in the circuit list; signal flows 1 -> RF1 -> 2 -> C1 -> 3 -> RF2 -> 4
    Core::Circuit circuit;
    circuit.Add(mixer, {3, 4, 0});
    circuit.Add(coupling, {2, 3});
    circuit.Add(lna, {1, 2, 0});

    const Core::SchematicRfChain collected = Core::CollectRfChain(circuit);
    REQUIRE(collected.Stages.size() == 2);
    CHECK(collected.Stages[0].Name == "RF1");
    CHECK(collected.Stages[1].Name == "RF2");
    CHECK_THAT(collected.TotalSupplyCurrentAmps, WithinRel(0.015 + 0.045, 1e-12));
    REQUIRE(collected.WorstLoPhaseNoiseDbcHz.has_value());
    CHECK_THAT(*collected.WorstLoPhaseNoiseDbcHz, WithinAbs(-115.0, 1e-12));

    const auto cascade = Core::ComputeCascade(collected.Stages);
    REQUIRE(cascade.has_value());
    CHECK_THAT(cascade->Total.GainDecibels, WithinAbs(18.0 + 8.0, 1e-9));
}

TEST_CASE("Nodalys simulates an RF IC block in S-parameters and HB power sweep while ngspice refuses it",
          "[rf_block][nodalys][ngspice]") {
    Core::RfBlock rf;
    rf.SetName("RF1");
    rf.SetParameters({
        .GainDecibels = 15.0,
        .NoiseFigureDecibels = 3.0,
        .InputP1dBDbm = -10.0,
        .InputIip3Dbm = 0.0,
        .InputImpedanceOhms = 50.0,
        .OutputImpedanceOhms = 50.0,
    });

    Core::SubcircuitPinMarker port1;
    port1.SetPort({.IsPort = true, .Number = 1, .ReferenceOhms = 50.0});
    Core::SubcircuitPinMarker port2;
    port2.SetPort({.IsPort = true, .Number = 2, .ReferenceOhms = 50.0});
    Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(ground, {0});
    circuit.Add(port1, {1});
    circuit.Add(port2, {2});
    circuit.Add(rf, {1, 2, 0});
    circuit.AddPort({1, 1, 50.0});
    circuit.AddPort({2, 2, 50.0});

    // The comment carries every figure the native block compiles from, so a parameter edit changes the netlist
    const std::string rf_netlist = circuit.ToSpiceNetlist();
    CHECK_THAT(rf_netlist, ContainsSubstring("RF block"));
    CHECK_THAT(rf_netlist, ContainsSubstring("P1dB=-10dBm"));
    CHECK_THAT(rf_netlist, ContainsSubstring("IIP3=0dBm"));
    CHECK_THAT(rf_netlist, ContainsSubstring("LOPN=none"));
    CHECK_THAT(rf_netlist, ContainsSubstring("IQ=0.02A"));
    CHECK(Core::GetCurrentNames(rf) == std::vector<std::string>{"RF1.IN", "RF1.OUT"});

    const TestSupport::NodalysInUse guard;
    const Core::SParametersRun sp_run = Core::RunSParameters(
        circuit,
        {.StartFrequency = 100e6, .StopFrequency = 200e6, .IsLogarithmic = false, .LinearPoints = 3});
    REQUIRE(sp_run.Result.has_value());
    const Core::SParameters &sp = *sp_run.Result;
    CHECK_THAT(std::abs(sp.Get(0, 2, 1)), WithinRel(std::pow(10.0, 15.0 / 20.0), 1e-9));
    CHECK(std::abs(sp.Get(0, 1, 1)) < 1e-9);
    REQUIRE(sp.NoiseParameters.size() == 3);
    REQUIRE(sp.NoiseParameters[0].has_value());
    CHECK_THAT(sp.NoiseParameters[0]->NoiseFigureDecibels, WithinAbs(3.0, 1e-9));

    const Core::PowerSweepRun sweep_run = Core::RunHarmonicBalancePowerSweep(
        circuit,
        {.FundamentalFrequency = 1e9,
         .Harmonics = 7,
         .PowerSweep = {.IsEnabled = true, .StartPowerDbm = -40.0, .StopPowerDbm = -5.0, .StepPowerDbm = 1.0}});
    REQUIRE(sweep_run.Result.has_value());
    REQUIRE(sweep_run.Result->OneDecibelCompression.has_value());
    CHECK_THAT(sweep_run.Result->OneDecibelCompression->InputPowerDbm, WithinAbs(-10.0, 0.05));

    Core::NgspiceBackend ngspice;
    CHECK(
        Core::FindUnsupported(ngspice, {Core::ComponentType::RF_BLOCK}, Core::AnalysisKind::S_PARAMETERS).has_value());
}

TEST_CASE("PartEditor and LinkBudgetWindow support RF IC blocks in headless UI",
          "[rf_block][part_editor][link_budget_window]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::Preferences preferences;
    GUI::PartEditor editor(schematic, preferences);

    auto rf_element = GUI::CreateElement(Core::ComponentType::RF_BLOCK, {4, 4}, GUI::Rotation::R0);
    rf_element->GetComponent().SetName("RF1");
    auto &rf = static_cast<Core::RfBlock &>(rf_element->GetComponent());
    rf.SetParameters(Core::FindRfBlockPreset("Mixer")->Parameters);
    schematic.AddElement(std::move(rf_element));
    schematic.SelectElement(0);
    DrawEditorFrames(gui, editor);
    CHECK(editor.CanTypeValue() == false);

    GUI::LinkBudgetWindow link_budget(&schematic);
    link_budget.SetOpen(true);
    CHECK(link_budget.ImportFromSchematic());
    REQUIRE(link_budget.GetStages().size() == 1);
    CHECK(link_budget.GetStages().front().Name == "RF1");
    REQUIRE(link_budget.GetImportedSupplyCurrentAmps().has_value());
    CHECK_THAT(*link_budget.GetImportedSupplyCurrentAmps(), WithinRel(0.045, 1e-9));
    REQUIRE(link_budget.GetImportedLoPhaseNoiseDbcHz().has_value());
    CHECK_THAT(*link_budget.GetImportedLoPhaseNoiseDbcHz(), WithinAbs(-115.0, 1e-9));
    DrawLinkBudgetFrames(gui, link_budget);
}
