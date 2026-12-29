/**
 * @file    comparator_tests.cpp
 * @brief   Integration tests for the analog voltage comparator (LM311 / LM393 / TLV3501) part: model catalog,
 *          output-stage preservation, validation, parameter conversion, JSON round-trip, netlist subcircuit, BOM,
 *          UI symbol, ngspice refusal, headless PartEditor, and Nodalys backend simulation.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/parameter_conversion.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/components/comparator.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "headless_imgui.h"
#include "imgui.h"
#include "nodalys_in_use.h"
#include "schematic/bom.h"
#include "schematic/element_factory.h"
#include "schematic/preferences.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include "schematic_loading.h"
#include "simulation/simulation_backend.h"
#include "simulation/simulator.h"
#include "ui_elements/ui_comparator.h"
#include "windows/part_editor.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

double FindCurrent(const Core::OperatingPoint &result, const std::string_view name) {
    const auto it = std::ranges::find(result.Currents, name, &Core::ComponentCurrent::Name);
    REQUIRE(it != result.Currents.end());
    return it->Current;
}

} // namespace

TEST_CASE("Comparator catalog includes LM311, LM393, and TLV3501 and preserves preset on output-stage toggle",
          "[comparator][component]") {
    Core::Comparator comparator;
    CHECK(comparator.GetType() == Core::ComponentType::COMPARATOR);
    CHECK(Core::IsComparator(Core::ComponentType::COMPARATOR));
    CHECK(std::string_view(Core::GetTypeName(Core::ComponentType::COMPARATOR)) == "Comparator");
    CHECK(Core::ParseComponentType("Comparator") == Core::ComponentType::COMPARATOR);
    CHECK(std::string_view(comparator.GetModelName()) == "LM311");
    CHECK(comparator.GetOutputStage() == Core::ComparatorOutputStage::OPEN_COLLECTOR);
    CHECK_FALSE(comparator.IsCustom());
    CHECK(Core::GetComparatorModels().size() == 3);

    const Core::ComparatorModel *lm311 = Core::FindComparatorModel(Core::ComponentType::COMPARATOR, "LM311");
    const Core::ComparatorModel *lm393 = Core::FindComparatorModel(Core::ComponentType::COMPARATOR, "LM393");
    const Core::ComparatorModel *tlv3501 = Core::FindComparatorModel(Core::ComponentType::COMPARATOR, "TLV3501");
    REQUIRE(lm311 != nullptr);
    REQUIRE(lm393 != nullptr);
    REQUIRE(tlv3501 != nullptr);
    CHECK(lm311->Parameters.OutputStage == Core::ComparatorOutputStage::OPEN_COLLECTOR);
    CHECK_THAT(lm311->Parameters.MaxSinkCurrent, WithinRel(50.0e-3, 1e-12));
    CHECK_THAT(lm311->Parameters.PropagationDelaySeconds, WithinRel(165.0e-9, 1e-12));
    CHECK_THAT(lm393->Parameters.MaxSinkCurrent, WithinRel(16.0e-3, 1e-12));
    CHECK_THAT(lm393->Parameters.SupplyCurrent, WithinRel(0.4e-3, 1e-12));
    CHECK(tlv3501->Parameters.OutputStage == Core::ComparatorOutputStage::PUSH_PULL);
    CHECK_THAT(tlv3501->Parameters.HysteresisVoltage, WithinRel(6.0e-3, 1e-12));
    CHECK_THAT(tlv3501->Parameters.PropagationDelaySeconds, WithinRel(4.5e-9, 1e-12));
    CHECK(Core::FindComparatorModel(Core::ComponentType::COMPARATOR, "UNKNOWN") == nullptr);

    comparator.SetOutputStage(Core::ComparatorOutputStage::PUSH_PULL);
    CHECK_FALSE(comparator.IsCustom());
    CHECK(std::string_view(comparator.GetModelName()) == "LM311");
    CHECK(comparator.GetOutputStage() == Core::ComparatorOutputStage::PUSH_PULL);
    CHECK(comparator.GetEffectiveParameters().OutputStage == Core::ComparatorOutputStage::PUSH_PULL);

    const auto clone = comparator.Clone();
    const auto &cloned = static_cast<const Core::Comparator &>(*clone);
    CHECK(std::string_view(cloned.GetModelName()) == "LM311");
    CHECK(cloned.GetOutputStage() == Core::ComparatorOutputStage::PUSH_PULL);

    comparator.SetModel(*tlv3501);
    CHECK(std::string_view(comparator.GetModelName()) == "TLV3501");
    CHECK(comparator.GetOutputStage() == Core::ComparatorOutputStage::PUSH_PULL);

    comparator.SetModel(*lm393);
    CHECK(std::string_view(comparator.GetModelName()) == "LM393");
    CHECK(comparator.GetOutputStage() == Core::ComparatorOutputStage::OPEN_COLLECTOR);

    Core::ComparatorParameters custom = tlv3501->Parameters;
    custom.OpenLoopGain = 50.0e3;
    CHECK(Core::Comparator::IsValidParameters(custom));
    const Nodalys::ComparatorParameters converted = Core::ToNodalysComparatorParameters(custom);
    CHECK(converted.OutputStage == Nodalys::ComparatorOutputStage::PUSH_PULL);
    CHECK_THAT(converted.OpenLoopGain, WithinRel(50.0e3, 1e-12));

    custom.OpenLoopGain = 0.0;
    CHECK_FALSE(Core::Comparator::IsValidParameters(custom));
    custom = tlv3501->Parameters;
    custom.HysteresisVoltage = -1.0e-3;
    CHECK_FALSE(Core::Comparator::IsValidParameters(custom));
}

TEST_CASE("Comparator netlist, probes, BOM, symbol, and ngspice refusal behave as expected", "[comparator][bom]") {
    Core::Circuit circuit;
    Core::Comparator comparator;
    comparator.SetName("U1");
    comparator.SetOutputStage(Core::ComparatorOutputStage::PUSH_PULL);
    const std::vector<Core::CurrentProbe> probes = Core::GetCurrentProbes(comparator);
    REQUIRE(probes.size() == 5);
    CHECK(std::string_view(probes[0].Label) == "INP");
    CHECK(std::string_view(probes[1].Label) == "INN");
    CHECK(std::string_view(probes[2].Label) == "VDD");
    CHECK(std::string_view(probes[3].Label) == "VEE");
    CHECK(std::string_view(probes[4].Label) == "OUT");

    Core::Ground gnd;
    circuit.Add(comparator, {1, 2, 3, 4, 5});
    circuit.Add(gnd, {0});
    const std::string netlist = circuit.ToSpiceNetlist();
    CHECK(netlist.find(".subckt imcsim_comparator") != std::string::npos);
    CHECK(netlist.find("X-U1 1 2 3 4 5 imcsim_comparator") != std::string::npos);
    CHECK(netlist.find("STAGE=1") != std::string::npos);

    Core::NgspiceBackend ngspice;
    const auto op_refusal =
        Core::FindUnsupported(ngspice, {Core::ComponentType::COMPARATOR}, Core::AnalysisKind::OPERATING_POINT);
    REQUIRE(op_refusal.has_value());
    CHECK(op_refusal->find("Nodalys") != std::string::npos);
    const auto tran_refusal =
        Core::FindUnsupported(ngspice, {Core::ComponentType::COMPARATOR}, Core::AnalysisKind::TRANSIENT);
    REQUIRE(tran_refusal.has_value());

    GUI::Schematic schematic;
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::COMPARATOR, {0, 0}, GUI::Rotation::R0));
    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].Quantity == 1);
    CHECK(rows[0].ValueOrModel == "LM311");

    auto element = GUI::CreateElement(Core::ComponentType::COMPARATOR, {0, 0}, GUI::Rotation::R0);
    CHECK(dynamic_cast<GUI::UIComparator *>(element.get()) != nullptr);
    const std::vector<GUI::GridPoint> terminals = element->GetTerminals();
    REQUIRE(terminals.size() == 5);
    CHECK(terminals[0] == GUI::GridPoint{-4, -1}); // IN+
    CHECK(terminals[1] == GUI::GridPoint{-4, 1});  // IN-
    CHECK(terminals[2] == GUI::GridPoint{0, -3});  // VDD
    CHECK(terminals[3] == GUI::GridPoint{0, 3});   // VEE
    CHECK(terminals[4] == GUI::GridPoint{4, 0});   // OUT
}

TEST_CASE("Comparator serializes built-in models, output_stage override, and custom parameters in JSON",
          "[comparator][schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::COMPARATOR, {0, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("U1");

    auto lm393 = GUI::CreateElement(Core::ComponentType::COMPARATOR, {12, 0}, GUI::Rotation::R0);
    lm393->GetComponent().SetName("U2");
    auto &u2 = static_cast<Core::Comparator &>(lm393->GetComponent());
    u2.SetModel(*Core::FindComparatorModel(Core::ComponentType::COMPARATOR, "LM393"));
    u2.SetOutputStage(Core::ComparatorOutputStage::PUSH_PULL);
    elements.push_back(std::move(lm393));

    auto custom = GUI::CreateElement(Core::ComponentType::COMPARATOR, {24, 0}, GUI::Rotation::R0);
    custom->GetComponent().SetName("U3");
    auto &u3 = static_cast<Core::Comparator &>(custom->GetComponent());
    Core::ComparatorParameters params = u3.GetParameters();
    params.OpenLoopGain = 50.0e3;
    params.HysteresisVoltage = 4.0e-3;
    u3.SetCustomParameters(params);
    u3.SetOutputStage(Core::ComparatorOutputStage::PUSH_PULL);
    elements.push_back(std::move(custom));

    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    CHECK(saved.find("\"output_stage\": \"push_pull\"") != std::string::npos);

    const GUI::LoadedSchematic loaded = LoadOrFail(saved);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 3);

    const auto &l1 = static_cast<const Core::Comparator &>(loaded.Elements[0]->GetComponent());
    CHECK(std::string_view(l1.GetModelName()) == "LM311");
    CHECK(l1.GetOutputStage() == Core::ComparatorOutputStage::OPEN_COLLECTOR);
    CHECK_FALSE(l1.IsCustom());

    const auto &l2 = static_cast<const Core::Comparator &>(loaded.Elements[1]->GetComponent());
    CHECK(std::string_view(l2.GetModelName()) == "LM393");
    CHECK(l2.GetOutputStage() == Core::ComparatorOutputStage::PUSH_PULL);
    CHECK_FALSE(l2.IsCustom());

    const auto &l3 = static_cast<const Core::Comparator &>(loaded.Elements[2]->GetComponent());
    CHECK(l3.IsCustom());
    CHECK(l3.GetOutputStage() == Core::ComparatorOutputStage::PUSH_PULL);
    CHECK_THAT(l3.GetParameters().OpenLoopGain, WithinRel(50.0e3, 1e-12));
    CHECK_THAT(l3.GetParameters().HysteresisVoltage, WithinRel(4.0e-3, 1e-12));
}

TEST_CASE("Nodalys backend simulates Core::Comparator in OP and transient", "[comparator][backend]") {
    const TestSupport::NodalysInUse nodalys_in_use;

    Core::Circuit circuit;
    Core::VoltageSource vdd;
    vdd.SetName("V1");
    vdd.SetValue(5.0);
    Core::VoltageSource vp;
    vp.SetName("V2");
    vp.SetValue(3.0);
    Core::VoltageSource vn;
    vn.SetName("V3");
    vn.SetValue(2.0);
    Core::Resistor rp;
    rp.SetName("R1");
    rp.SetValue(10.0e3);
    Core::Comparator comp;
    comp.SetName("U1");
    Core::Ground gnd;

    circuit.Add(vdd, {1, 0});
    circuit.Add(vp, {2, 0});
    circuit.Add(vn, {3, 0});
    circuit.Add(rp, {1, 4});
    circuit.Add(comp, {2, 3, 1, 0, 4});
    circuit.Add(gnd, {0});

    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(circuit);
    if (!op_run.Result.has_value()) {
        FAIL("OP failed: " << op_run.Result.error());
    }
    CHECK_THAT(op_run.Result->NodeVoltages[4], WithinAbs(5.0, 2.0e-3));
    CHECK_THAT(FindCurrent(*op_run.Result, "U1.VDD"), WithinRel(5.1e-3, 1.0e-3));

    const Core::TransientRun tran_run = Core::RunTransient(circuit, {.StopTime = 1.0e-6, .TimeStep = 100.0e-9});
    if (!tran_run.Result.has_value()) {
        FAIL("Transient failed: " << tran_run.Result.error());
    }
    CHECK_THAT(tran_run.Result->NodeVoltages[4].back(), WithinAbs(5.0, 2.0e-3));
}

TEST_CASE("PartEditor renders preset and custom comparator controls", "[comparator][part_editor]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::Preferences preferences;
    GUI::PartEditor editor(schematic, preferences);

    schematic.AddElement(GUI::CreateElement(Core::ComponentType::COMPARATOR, {0, 0}, GUI::Rotation::R0));
    schematic.SelectElement(0);

    ImGui::NewFrame();
    ImGui::SetNextWindowSize({600.0f, 800.0f}, ImGuiCond_Always);
    if (ImGui::Begin("ComparatorEditorTest")) {
        editor.Draw();
    }
    ImGui::End();
    ImGui::Render();
    gui.FinishFrame();

    static_cast<Core::Comparator &>(schematic.GetElement(0).GetComponent()).SetCustom();
    ImGui::NewFrame();
    ImGui::SetNextWindowSize({600.0f, 800.0f}, ImGuiCond_Always);
    if (ImGui::Begin("ComparatorEditorTest")) {
        editor.Draw();
    }
    ImGui::End();
    ImGui::Render();
    gui.FinishFrame();
}
