/**
 * @file    linear_regulator_tests.cpp
 * @brief   Integration tests for linear voltage regulator (78Lxx / 78xx / 79xx / LM317) parts: model catalog,
 *          validation, parameter conversion, netlist export, ngspice refusal, BOM, UI symbol labels, JSON
 *          round-trip, and Nodalys OP/AC/Transient runs.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/parameter_conversion.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/circuit_netlist.h"
#include "circuit/components/ground.h"
#include "circuit/components/linear_regulator.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "headless_imgui.h"
#include "nlohmann/json.hpp"
#include "nodalys_in_use.h"
#include "schematic/bom.h"
#include "schematic/element_factory.h"
#include "schematic/preferences.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include "schematic_loading.h"
#include "simulation/simulation_backend.h"
#include "simulation/simulator.h"
#include "ui_elements/ui_linear_regulator.h"
#include "windows/part_editor.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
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

TEST_CASE("Linear regulator catalog exposes all nine models and validates custom parameters",
          "[linear_regulator][component]") {
    Core::LinearRegulator regulator;
    CHECK(regulator.GetType() == Core::ComponentType::LINEAR_REGULATOR);
    CHECK(Core::IsLinearRegulator(Core::ComponentType::LINEAR_REGULATOR));
    CHECK(std::string_view(Core::GetTypeName(Core::ComponentType::LINEAR_REGULATOR)) == "LINEAR_REGULATOR");
    CHECK(Core::ParseComponentType("LINEAR_REGULATOR") == Core::ComponentType::LINEAR_REGULATOR);
    CHECK(std::string_view(regulator.GetModelName()) == "78L15");

    const std::span<const Core::LinearRegulatorModel> models = Core::GetLinearRegulatorModels();
    REQUIRE(models.size() == 9);
    const std::vector<std::string_view> expected_names =
        {"78L15", "78L12", "78L05", "7815", "7812", "7805", "7915", "7912", "LM317"};
    for (std::size_t i = 0; i < expected_names.size(); ++i) {
        CHECK(std::string_view(models[i].Name) == expected_names[i]);
        CHECK(Core::FindLinearRegulatorModel(Core::ComponentType::LINEAR_REGULATOR, expected_names[i]) == &models[i]);
    }
    CHECK(Core::FindLinearRegulatorModel(Core::ComponentType::LINEAR_REGULATOR, "UNKNOWN") == nullptr);

    const Core::LinearRegulatorModel *lm317 =
        Core::FindLinearRegulatorModel(Core::ComponentType::LINEAR_REGULATOR, "LM317");
    REQUIRE(lm317 != nullptr);
    CHECK(lm317->Parameters.IsAdjustable);
    CHECK_THAT(lm317->Parameters.RegulatedVoltage, WithinRel(1.25, 1e-12));

    Core::LinearRegulatorParameters custom = lm317->Parameters;
    custom.RegulatedVoltage = -9.0;
    custom.IsAdjustable = false;
    CHECK(Core::LinearRegulator::IsValidParameters(custom));
    const Nodalys::LinearRegulatorParameters nodalys_params = Core::ToNodalysLinearRegulatorParameters(custom);
    CHECK_THAT(nodalys_params.RegulatedVoltage, WithinRel(-9.0, 1e-12));
    CHECK_FALSE(nodalys_params.IsAdjustable);

    custom.RegulatedVoltage = 0.0;
    CHECK_FALSE(Core::LinearRegulator::IsValidParameters(custom));
    custom = lm317->Parameters;
    custom.OutputResistance = 0.0;
    CHECK_FALSE(Core::LinearRegulator::IsValidParameters(custom));
    custom = lm317->Parameters;
    custom.CurrentLimit = -0.5;
    CHECK_FALSE(Core::LinearRegulator::IsValidParameters(custom));
    custom = lm317->Parameters;
    custom.PsrrDecibels = -1.0;
    CHECK_FALSE(Core::LinearRegulator::IsValidParameters(custom));
}

TEST_CASE("Linear regulator netlist, probes, BOM, symbol labels, and ngspice refusal work", "[linear_regulator]") {
    Core::Circuit circuit;
    Core::LinearRegulator regulator;
    regulator.SetName("U1");
    const std::vector<Core::CurrentProbe> probes = Core::GetCurrentProbes(regulator);
    REQUIRE(probes.size() == 3);
    CHECK(std::string_view(probes[0].Label) == "IN");
    CHECK(std::string_view(probes[1].Label) == "REF");
    CHECK(std::string_view(probes[2].Label) == "OUT");

    Core::Ground gnd;
    circuit.Add(regulator, {1, 0, 2});
    circuit.Add(gnd, {0});
    const std::string netlist = circuit.ToSpiceNetlist();
    CHECK(netlist.find(".subckt imcsim_linear_regulator") != std::string::npos);
    CHECK(netlist.find("X-U1 1 0 2 imcsim_linear_regulator") != std::string::npos);

    const Core::NgspiceBackend ngspice;
    const auto ngspice_refusal =
        Core::FindUnsupported(ngspice, {Core::ComponentType::LINEAR_REGULATOR}, Core::AnalysisKind::OPERATING_POINT);
    REQUIRE(ngspice_refusal.has_value());

    const TestSupport::NodalysInUse nodalys;
    CHECK_FALSE(Core::FindUnsupported(Core::GetBackend(),
                                      {Core::ComponentType::LINEAR_REGULATOR},
                                      Core::AnalysisKind::OPERATING_POINT)
                    .has_value());

    auto element = GUI::CreateElement(Core::ComponentType::LINEAR_REGULATOR, {0, 0}, GUI::Rotation::R0);
    auto *ui_reg = dynamic_cast<GUI::UILinearRegulator *>(element.get());
    REQUIRE(ui_reg != nullptr);
    CHECK(ui_reg->GetTerminals().size() == 3);
    CHECK(std::string_view(ui_reg->GetReferencePinLabel()) == "GND");

    auto &comp = static_cast<Core::LinearRegulator &>(ui_reg->GetComponent());
    comp.SetName("U1");
    comp.SetModel(*Core::FindLinearRegulatorModel(Core::ComponentType::LINEAR_REGULATOR, "LM317"));
    CHECK(std::string_view(ui_reg->GetReferencePinLabel()) == "ADJ");

    GUI::Schematic schematic;
    schematic.AddElement(std::move(element));
    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].ValueOrModel == "LM317");

    TestSupport::HeadlessImGui gui;
    GUI::Preferences preferences;
    GUI::PartEditor editor(schematic, preferences);
    schematic.SelectElement(0);
    ImGui::NewFrame();
    ImGui::SetNextWindowSize({500.0f, 600.0f}, ImGuiCond_Always);
    if (ImGui::Begin("LinearRegulatorEditorTest")) {
        editor.Draw();
    }
    ImGui::End();
    ImGui::Render();
    gui.FinishFrame();
}

TEST_CASE("Linear regulator JSON persistence round-trips built-in and custom models",
          "[linear_regulator][schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::LINEAR_REGULATOR, {0, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("U1");

    auto reg_7915 = GUI::CreateElement(Core::ComponentType::LINEAR_REGULATOR, {10, 0}, GUI::Rotation::R0);
    reg_7915->GetComponent().SetName("U2");
    static_cast<Core::LinearRegulator &>(reg_7915->GetComponent())
        .SetModel(*Core::FindLinearRegulatorModel(Core::ComponentType::LINEAR_REGULATOR, "7915"));
    elements.push_back(std::move(reg_7915));

    auto custom = GUI::CreateElement(Core::ComponentType::LINEAR_REGULATOR, {20, 0}, GUI::Rotation::R0);
    custom->GetComponent().SetName("U3");
    auto &custom_reg = static_cast<Core::LinearRegulator &>(custom->GetComponent());
    Core::LinearRegulatorParameters params{
        .RegulatedVoltage = 3.3,
        .DropoutVoltage = 1.2,
        .OutputResistance = 0.04,
        .CurrentLimit = 0.8,
        .QuiescentCurrent = 120e-6,
        .PsrrDecibels = 70.0,
        .IsAdjustable = true,
    };
    custom_reg.SetCustomParameters(params);
    elements.push_back(std::move(custom));

    const std::string json = GUI::SaveSchematic(elements, {}, {}, {});
    const GUI::LoadedSchematic loaded = LoadOrFail(json);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 3);

    const auto &loaded_default = static_cast<const Core::LinearRegulator &>(loaded.Elements[0]->GetComponent());
    const auto &loaded_7915 = static_cast<const Core::LinearRegulator &>(loaded.Elements[1]->GetComponent());
    const auto &loaded_custom = static_cast<const Core::LinearRegulator &>(loaded.Elements[2]->GetComponent());
    CHECK(std::string_view(loaded_default.GetModelName()) == "78L15");
    CHECK(std::string_view(loaded_7915.GetModelName()) == "7915");
    CHECK(loaded_custom.IsCustom());
    CHECK(loaded_custom.GetParameters() == params);

    // Out-of-range custom parameters are warned and dropped rather than failing the whole file
    nlohmann::json bad_doc = nlohmann::json::parse(json);
    bad_doc["elements"].clear();
    bad_doc["elements"].push_back({{"type", "LINEAR_REGULATOR"},
                                   {"name", "U9"},
                                   {"x", 0},
                                   {"y", 0},
                                   {"rotation", 0},
                                   {"model", "Custom"},
                                   {"parameters", {{"vreg", 0.0}}}});
    const GUI::LoadedSchematic loaded_bad = LoadOrFail(bad_doc.dump());
    CHECK(loaded_bad.Elements.empty());
    CHECK_FALSE(loaded_bad.Warnings.empty());
}

TEST_CASE("Linear regulator runs OP, AC, and transient analyses on Nodalys", "[linear_regulator][simulator]") {
    const TestSupport::NodalysInUse nodalys;

    Core::Circuit circuit;
    Core::VoltageSource vin;
    vin.SetName("Vin");
    vin.SetSourceType(Core::Source::SourceType::AC);
    vin.SetAC({.Amplitude = 0.0, .Frequency = 120.0, .Offset = 20.0, .Magnitude = 1.0});
    Core::LinearRegulator regulator;
    regulator.SetName("U1");
    regulator.SetModel(*Core::FindLinearRegulatorModel(Core::ComponentType::LINEAR_REGULATOR, "7815"));
    Core::Resistor load;
    load.SetName("Rl");
    load.SetValue(150.0);
    Core::Ground gnd;

    circuit.Add(vin, {1, 0});
    circuit.Add(regulator, {1, 0, 2});
    circuit.Add(load, {2, 0});
    circuit.Add(gnd, {0});

    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(circuit);
    REQUIRE(op_run.Result.has_value());
    CHECK_THAT(op_run.Result->NodeVoltages[2], WithinAbs(15.0, 1e-2));
    CHECK_THAT(FindCurrent(*op_run.Result, "U1.REF"), WithinAbs(-5.0e-3, 1e-5));

    const Core::ACSweepSettings ac_settings{.StartFrequency = 100.0, .StopFrequency = 10e3, .PointsPerDecade = 5};
    const Core::ACSweepRun ac_run = Core::RunACSweep(circuit, ac_settings);
    REQUIRE(ac_run.Result.has_value());
    const double psrr_db = -ac_run.Result->NodeMagnitudesDecibels[2][0];
    CHECK_THAT(psrr_db, WithinAbs(60.0, 0.2));

    const Core::TransientSettings tr_settings{.StopTime = 1e-3, .TimeStep = 50e-6};
    const Core::TransientRun tr_run = Core::RunTransient(circuit, tr_settings);
    REQUIRE(tr_run.Result.has_value());
    CHECK_THAT(tr_run.Result->NodeVoltages[2].back(), WithinAbs(15.0, 1e-2));
}
