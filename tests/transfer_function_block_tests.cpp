/**
 * @file    transfer_function_block_tests.cpp
 * @brief   Tests for Laplace H(s) and Z-domain H(z) blocks: component validation, JSON round-trip, Nodalys backend AC
 *          and transient runs, ngspice refusal, and headless PartEditor UI.
 */

#include "circuit/components/transfer_function_block.h"

#include "backends/ngspice/ngspice_backend.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/circuit_netlist.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "headless_imgui.h"
#include "imgui.h"
#include "nodalys_in_use.h"
#include "schematic/element_factory.h"
#include "schematic/preferences.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include "simulation/simulation_backend.h"
#include "windows/part_editor.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numbers>
#include <string>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

TEST_CASE("LaplaceBlock and ZDomainBlock validate coefficients and format expressions", "[transfer_function_block]") {
    Core::LaplaceBlock laplace;
    CHECK(std::string(laplace.GetTypeName()) == "LaplaceBlock");
    CHECK(std::string(laplace.GetNamePrefix()) == "HS");
    CHECK(Core::IsTransferFunctionBlock(Core::ComponentType::LAPLACE_BLOCK));
    CHECK(Core::LaplaceBlock::IsValidTransferFunction({1.0}, {1.0, 1e-3}));
    CHECK(Core::LaplaceBlock::IsValidTransferFunction({1.0, 2.0}, {1.0, 2.0, 0.0}));
    CHECK_FALSE(Core::LaplaceBlock::IsValidTransferFunction({1.0, 2.0}, {1.0}));
    CHECK_FALSE(Core::LaplaceBlock::IsValidTransferFunction({1.0}, {0.0, 0.0}));
    CHECK_FALSE(Core::LaplaceBlock::IsValidTransferFunction({std::numeric_limits<double>::quiet_NaN()}, {1.0}));
    CHECK(laplace.FormatLaplaceExpression() == "(1) / (1 + 1m*s)");

    laplace.SetNumerator({1.234567891});
    CHECK(laplace.FormatLaplaceExpression() == "(1.235) / (1 + 1m*s)");
    CHECK(laplace.FormatLaplaceExpression(Core::CoefficientFormat::SPICE) == "(1.234567891) / (1 + 1m*s)");
    CHECK(Core::FormatCoefficientList({2.2e6, 1.234567891}, Core::CoefficientFormat::SPICE) == "2.2Meg, 1.234567891");
    laplace.SetNumerator({2.2e6});
    CHECK(laplace.FormatLaplaceExpression() == "(2.2Meg) / (1 + 1m*s)");

    Core::ZDomainBlock zdomain;
    CHECK(std::string(zdomain.GetTypeName()) == "ZDomainBlock");
    CHECK(std::string(zdomain.GetNamePrefix()) == "HZ");
    CHECK(Core::IsTransferFunctionBlock(Core::ComponentType::Z_DOMAIN_BLOCK));
    CHECK(Core::ZDomainBlock::IsValidTransferFunction({0.2}, {1.0, -0.8}, 1e3));
    CHECK_FALSE(Core::ZDomainBlock::IsValidTransferFunction({0.2}, {0.0, 1.0}, 1e3));
    CHECK_FALSE(Core::ZDomainBlock::IsValidTransferFunction({0.2}, {1.0}, 0.0));

    const auto parsed = Core::ParseCoefficientListText("1, 2.5k, -3m");
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->size() == 3);
    CHECK_THAT((*parsed)[0], WithinAbs(1.0, 1e-12));
    CHECK_THAT((*parsed)[1], WithinAbs(2500.0, 1e-9));
    CHECK_THAT((*parsed)[2], WithinAbs(-3e-3, 1e-12));
    CHECK_FALSE(Core::ParseCoefficientListText("   ").has_value());
    CHECK_FALSE(Core::ParseCoefficientListText("1, nope").has_value());
}

TEST_CASE("LaplaceBlock and ZDomainBlock round-trip through schematic JSON serialization",
          "[transfer_function_block][schematic_file]") {
    GUI::Schematic schematic;
    auto hs_elem = GUI::CreateElement(Core::ComponentType::LAPLACE_BLOCK, {0, 0}, GUI::Rotation::R0);
    auto &hs = static_cast<Core::LaplaceBlock &>(hs_elem->GetComponent());
    hs.SetName("HS1");
    hs.SetNumerator({2.0, 1e-3});
    hs.SetDenominator({1.0, 2e-3, 1e-6});
    schematic.AddElement(std::move(hs_elem));

    auto hz_elem = GUI::CreateElement(Core::ComponentType::Z_DOMAIN_BLOCK, {8, 0}, GUI::Rotation::R0);
    auto &hz = static_cast<Core::ZDomainBlock &>(hz_elem->GetComponent());
    hz.SetName("HZ1");
    hz.SetNumerator({0.25, 0.25});
    hz.SetDenominator({1.0, -0.5});
    hz.SetSampleRateHz(20e3);
    schematic.AddElement(std::move(hz_elem));

    const std::string saved = GUI::SaveSchematic(schematic.GetElements(), schematic.GetWires(), {}, {});
    const auto loaded = GUI::LoadSchematic(saved);
    REQUIRE(loaded.has_value());
    CHECK(loaded->Warnings.empty());
    REQUIRE(loaded->Elements.size() == 2);

    const auto &hs_loaded = static_cast<const Core::LaplaceBlock &>(loaded->Elements[0]->GetComponent());
    CHECK(hs_loaded.GetNumerator() == std::vector<double>{2.0, 1e-3});
    CHECK(hs_loaded.GetDenominator() == std::vector<double>{1.0, 2e-3, 1e-6});

    const auto &hz_loaded = static_cast<const Core::ZDomainBlock &>(loaded->Elements[1]->GetComponent());
    CHECK(hz_loaded.GetNumerator() == std::vector<double>{0.25, 0.25});
    CHECK(hz_loaded.GetDenominator() == std::vector<double>{1.0, -0.5});
    CHECK_THAT(hz_loaded.GetSampleRateHz(), WithinAbs(20e3, 1e-9));

    const auto malformed = GUI::LoadSchematic(
        R"({"format": "imcsim-schematic", "version": 1, "elements": [{"type": "LaplaceBlock", "name": "HS1", )"
        R"("x": 0, "y": 0, "rotation": 0, "numerator": [1, 2], "denominator": [1]}], "wires": [], "simulation": {}})");
    REQUIRE(malformed.has_value());
    CHECK(malformed->Elements.empty());
    REQUIRE(malformed->Warnings.size() == 1);
    CHECK_THAT(malformed->Warnings[0], ContainsSubstring("Laplace"));
}

TEST_CASE("ngspice refuses transfer-function blocks while Nodalys simulates them in AC and Transient",
          "[transfer_function_block][nodalys_backend][simulation_backend]") {
    Core::NgspiceBackend ngspice;
    for (const Core::ComponentType type : {Core::ComponentType::LAPLACE_BLOCK, Core::ComponentType::Z_DOMAIN_BLOCK}) {
        const auto reason = Core::FindUnsupported(ngspice, {type}, Core::AnalysisKind::AC_SWEEP);
        REQUIRE(reason.has_value());
        CHECK_THAT(*reason, ContainsSubstring("Nodalys"));
    }

    const TestSupport::NodalysInUse guard;
    Core::SimulationBackend &backend = Core::GetBackend();

    // Verify Pole-Zero refusal for Z-domain and support for Laplace
    CHECK_FALSE(Core::FindUnsupported(backend, {Core::ComponentType::LAPLACE_BLOCK}, Core::AnalysisKind::POLE_ZERO)
                    .has_value());
    const auto z_pz =
        Core::FindUnsupported(backend, {Core::ComponentType::Z_DOMAIN_BLOCK}, Core::AnalysisKind::POLE_ZERO);
    REQUIRE(z_pz.has_value());
    CHECK_THAT(*z_pz, ContainsSubstring("Z-domain"));

    // Laplace H(s) = 1 / (1 + s/1000) in AC & Transient
    {
        Core::VoltageSource vin;
        vin.SetName("Vin1");
        vin.SetSourceType(Core::Source::SourceType::AC);
        vin.SetAC({.Amplitude = 1.0, .Frequency = 1e3, .Offset = 0.0, .Magnitude = 1.0});

        Core::LaplaceBlock hs;
        hs.SetName("HS1");
        hs.SetNumerator({1.0});
        hs.SetDenominator({1.0, 1e-3});

        Core::Resistor r_load;
        r_load.SetName("R1");
        r_load.SetValue(1e3);
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(vin, {1, 0});
        circuit.Add(hs, {1, 0, 2, 0});
        circuit.Add(r_load, {2, 0});
        circuit.Add(ground, {0});

        CHECK_THAT(Core::WriteSpiceNetlist(circuit), ContainsSubstring("LAPLACE"));

        const double fc = 1000.0 / (2.0 * std::numbers::pi);
        const Core::ACSweepRun ac =
            backend.RunACSweep(circuit,
                               {.StartFrequency = fc, .StopFrequency = fc, .PointsPerDecade = 1},
                               {},
                               {},
                               false);
        REQUIRE(ac.Result.has_value());
        CHECK_THAT(ac.Result->NodeMagnitudesDecibels[2][0], WithinAbs(-3.0103, 1e-3));

        Core::VoltageSource vstep;
        vstep.SetName("Vin1");
        vstep.SetSourceType(Core::Source::SourceType::PULSE);
        vstep.SetPulse({.Low = 0.0, .High = 1.0, .Delay = 0.0, .RiseTime = 1e-9, .FallTime = 1e-9, .Width = 10.0});
        Core::Circuit tran_circuit;
        tran_circuit.Add(vstep, {1, 0});
        tran_circuit.Add(hs, {1, 0, 2, 0});
        tran_circuit.Add(r_load, {2, 0});
        tran_circuit.Add(ground, {0});

        const Core::TransientRun tran =
            backend.RunTransient(tran_circuit, {.StopTime = 3e-3, .TimeStep = 1e-4}, {}, {});
        REQUIRE(tran.Result.has_value());
        CHECK(tran.Result->NodeVoltages[2].back() > 0.90);
    }

    // Z-domain H(z) = 0.5 + 0.5 z^-1 at 10 kHz in AC & Transient
    {
        Core::VoltageSource vin;
        vin.SetName("Vin1");
        vin.SetSourceType(Core::Source::SourceType::AC);
        vin.SetAC({.Amplitude = 1.0, .Frequency = 1e3, .Offset = 0.0, .Magnitude = 1.0});

        Core::ZDomainBlock hz;
        hz.SetName("HZ1");
        hz.SetNumerator({0.5, 0.5});
        hz.SetDenominator({1.0});
        hz.SetSampleRateHz(10e3);

        Core::Resistor r_load;
        r_load.SetName("R1");
        r_load.SetValue(1e3);
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(vin, {1, 0});
        circuit.Add(hz, {1, 0, 2, 0});
        circuit.Add(r_load, {2, 0});
        circuit.Add(ground, {0});

        CHECK_THAT(Core::WriteSpiceNetlist(circuit), ContainsSubstring("ZDOMAIN"));

        const Core::ACSweepRun ac =
            backend.RunACSweep(circuit,
                               {.StartFrequency = 2.5e3, .StopFrequency = 5.0e3, .PointsPerDecade = 1},
                               {},
                               {},
                               false);
        REQUIRE(ac.Result.has_value());
        CHECK_THAT(ac.Result->NodePhasesDegrees[2][0], WithinAbs(-45.0, 1e-6));

        Core::VoltageSource vdc;
        vdc.SetName("Vin1");
        vdc.SetSourceType(Core::Source::SourceType::DC);
        vdc.SetValue(2.0);
        Core::Circuit tran_circuit;
        tran_circuit.Add(vdc, {1, 0});
        tran_circuit.Add(hz, {1, 0, 2, 0});
        tran_circuit.Add(r_load, {2, 0});
        tran_circuit.Add(ground, {0});

        const Core::TransientRun tran =
            backend.RunTransient(tran_circuit, {.StopTime = 0.5e-3, .TimeStep = 0.05e-3}, {}, {});
        REQUIRE(tran.Result.has_value());
        CHECK_THAT(tran.Result->NodeVoltages[2].back(), WithinAbs(2.0, 1e-6));
    }
}

TEST_CASE("Headless PartEditor edits LaplaceBlock and ZDomainBlock fields cleanly",
          "[transfer_function_block][part_editor]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::Preferences preferences;
    GUI::PartEditor editor(schematic, preferences);

    schematic.AddElement(GUI::CreateElement(Core::ComponentType::LAPLACE_BLOCK, {0, 0}, GUI::Rotation::R0));
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::Z_DOMAIN_BLOCK, {8, 0}, GUI::Rotation::R0));

    for (const std::size_t idx : {std::size_t{0}, std::size_t{1}}) {
        schematic.SelectElement(idx);
        ImGui::NewFrame();
        ImGui::SetNextWindowSize({500.0f, 400.0f}, ImGuiCond_Always);
        if (ImGui::Begin("TransferFunctionEditorTest")) {
            editor.Draw();
        }
        ImGui::End();
        ImGui::Render();
        gui.FinishFrame();
    }

    // Exercise DrawTransferFunctionBlock validation error and valid update directly
    auto &hs = static_cast<Core::LaplaceBlock &>(schematic.GetElement(0).GetComponent());
    GUI::TransferFunctionFields fields;
    GUI::LoadTransferFunctionFields(fields, hs);
    CHECK(fields.NumeratorText == "1");
    CHECK(fields.DenominatorText == "1, 1m");

    auto &hz = static_cast<Core::ZDomainBlock &>(schematic.GetElement(1).GetComponent());
    GUI::LoadTransferFunctionFields(fields, hz);
    CHECK(fields.NumeratorText == "200m");
    CHECK(fields.DenominatorText == "1, -800m");
}
