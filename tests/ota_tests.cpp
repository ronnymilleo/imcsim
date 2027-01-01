/**
 * @file    ota_tests.cpp
 * @brief   Integration tests for the operational transconductance amplifier (LM13700 / CA3080 / CA3094) part: model
 *          catalog, linearizing-diode preservation, validation, parameter conversion, JSON round-trip, netlist
 *          subcircuit, BOM, UI symbol, ngspice refusal, headless PartEditor, and Nodalys backend simulation.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/parameter_conversion.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/circuit_netlist.h"
#include "circuit/components/current_source.h"
#include "circuit/components/ground.h"
#include "circuit/components/ota.h"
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
#include "ui_elements/ui_ota.h"
#include "windows/part_editor.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <limits>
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

TEST_CASE("OTA catalog includes LM13700, CA3080, and CA3094 and preserves preset on linearizing-diode toggle",
          "[ota][component]") {
    Core::Ota ota;
    CHECK(ota.GetType() == Core::ComponentType::OTA);
    CHECK(Core::IsOta(Core::ComponentType::OTA));
    CHECK(std::string_view(Core::GetTypeName(Core::ComponentType::OTA)) == "OTA");
    CHECK(Core::ParseComponentType("OTA") == Core::ComponentType::OTA);
    CHECK(std::string_view(ota.GetModelName()) == "LM13700");
    CHECK_FALSE(ota.HasLinearizingDiodes());
    CHECK_FALSE(ota.IsCustom());
    CHECK(Core::GetOtaModels().size() == 3);

    const Core::OtaModel *lm13700 = Core::FindOtaModel(Core::ComponentType::OTA, "LM13700");
    const Core::OtaModel *ca3080 = Core::FindOtaModel(Core::ComponentType::OTA, "CA3080");
    const Core::OtaModel *ca3094 = Core::FindOtaModel(Core::ComponentType::OTA, "CA3094");
    REQUIRE(lm13700 != nullptr);
    REQUIRE(ca3080 != nullptr);
    REQUIRE(ca3094 != nullptr);
    CHECK_THAT(lm13700->Parameters.BiasPinDrop, WithinRel(1.2, 1e-12));
    CHECK_THAT(lm13700->Parameters.SupplyCurrent, WithinRel(1.3e-3, 1e-12));
    CHECK_THAT(ca3080->Parameters.BiasPinDrop, WithinRel(0.65, 1e-12));
    CHECK_THAT(ca3080->Parameters.Headroom, WithinRel(1.0, 1e-12));
    CHECK_THAT(ca3080->Parameters.SupplyCurrent, WithinRel(0.8e-3, 1e-12));
    CHECK_THAT(ca3094->Parameters.OutputResistance, WithinRel(5.0e6, 1e-12));
    CHECK_THAT(ca3094->Parameters.SupplyCurrent, WithinRel(1.0e-3, 1e-12));
    CHECK(Core::FindOtaModel(Core::ComponentType::OTA, "UNKNOWN") == nullptr);

    ota.SetLinearizingDiodes(true);
    CHECK_FALSE(ota.IsCustom());
    CHECK(std::string_view(ota.GetModelName()) == "LM13700");
    CHECK(ota.HasLinearizingDiodes());
    CHECK(ota.GetEffectiveParameters().LinearizingDiodes);

    ota.SetModel(*ca3080);
    CHECK(std::string_view(ota.GetModelName()) == "CA3080");
    CHECK(ota.HasLinearizingDiodes());

    const auto clone = ota.Clone();
    const auto &cloned_ota = static_cast<const Core::Ota &>(*clone);
    CHECK(std::string_view(cloned_ota.GetModelName()) == "CA3080");
    CHECK(cloned_ota.HasLinearizingDiodes());

    Core::OtaParameters custom = ca3094->Parameters;
    custom.LinearizingDiodes = true;
    custom.TransconductancePerAmp = 20.0;
    CHECK(Core::Ota::IsValidParameters(custom));

    const Nodalys::OtaParameters nodalys_params = Core::ToNodalysOtaParameters(custom);
    CHECK(nodalys_params.LinearizingDiodes);
    CHECK_THAT(nodalys_params.TransconductancePerAmp, WithinRel(20.0, 1e-12));

    custom.TransconductancePerAmp = 0.0;
    CHECK_FALSE(Core::Ota::IsValidParameters(custom));
    custom = ca3094->Parameters;
    custom.MaxBiasCurrent = -1e-3;
    CHECK_FALSE(Core::Ota::IsValidParameters(custom));
    custom = ca3094->Parameters;
    custom.Headroom = -0.1;
    CHECK_FALSE(Core::Ota::IsValidParameters(custom));
}

TEST_CASE("OTA netlist, probes, BOM, symbol, and ngspice refusal behave as expected", "[ota]") {
    Core::Circuit circuit;
    Core::Ota ota;
    ota.SetName("U1");
    ota.SetLinearizingDiodes(true);
    const std::vector<Core::CurrentProbe> probes = Core::GetCurrentProbes(ota);
    REQUIRE(probes.size() == 6);
    CHECK(std::string_view(probes[0].Label) == "INP");
    CHECK(std::string_view(probes[1].Label) == "INN");
    CHECK(std::string_view(probes[2].Label) == "IABC");
    CHECK(std::string_view(probes[3].Label) == "VDD");
    CHECK(std::string_view(probes[4].Label) == "VEE");
    CHECK(std::string_view(probes[5].Label) == "OUT");

    Core::Ground gnd;
    circuit.Add(ota, {1, 2, 3, 4, 5, 6});
    circuit.Add(gnd, {0});
    const std::string netlist = circuit.ToSpiceNetlist();
    CHECK(netlist.find(".subckt imcsim_ota") != std::string::npos);
    CHECK(netlist.find("X-U1 1 2 3 4 5 6 imcsim_ota") != std::string::npos);
    CHECK(netlist.find("LINDIODES=1") != std::string::npos);

    Core::NgspiceBackend ngspice;
    const auto op_refusal =
        Core::FindUnsupported(ngspice, {Core::ComponentType::OTA}, Core::AnalysisKind::OPERATING_POINT);
    REQUIRE(op_refusal.has_value());
    CHECK(op_refusal->find("Nodalys") != std::string::npos);
    const auto tran_refusal = Core::FindUnsupported(ngspice, {Core::ComponentType::OTA}, Core::AnalysisKind::TRANSIENT);
    REQUIRE(tran_refusal.has_value());

    GUI::Schematic schematic;
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::OTA, {0, 0}, GUI::Rotation::R0));
    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].Quantity == 1);
    CHECK(rows[0].ValueOrModel == "LM13700");

    auto element = GUI::CreateElement(Core::ComponentType::OTA, {0, 0}, GUI::Rotation::R0);
    const std::vector<GUI::GridPoint> terminals = element->GetTerminals();
    REQUIRE(terminals.size() == 6);
    CHECK(terminals[0] == GUI::GridPoint{-4, -1}); // IN+
    CHECK(terminals[1] == GUI::GridPoint{-4, 1});  // IN-
    CHECK(terminals[2] == GUI::GridPoint{-1, 3});  // I_ABC
    CHECK(terminals[3] == GUI::GridPoint{0, -3});  // VDD
    CHECK(terminals[4] == GUI::GridPoint{1, 3});   // VEE
    CHECK(terminals[5] == GUI::GridPoint{4, 0});   // OUT
}

TEST_CASE("OTA serializes built-in models, linearizing diodes, and custom parameters in JSON", "[ota][file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::OTA, {0, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("U1");

    auto ca3080 = GUI::CreateElement(Core::ComponentType::OTA, {12, 0}, GUI::Rotation::R90);
    ca3080->GetComponent().SetName("U2");
    auto &u2 = static_cast<Core::Ota &>(ca3080->GetComponent());
    u2.SetModel(*Core::FindOtaModel(Core::ComponentType::OTA, "CA3080"));
    u2.SetLinearizingDiodes(true);
    elements.push_back(std::move(ca3080));

    auto custom = GUI::CreateElement(Core::ComponentType::OTA, {24, 0}, GUI::Rotation::R0);
    custom->GetComponent().SetName("U3");
    auto &u3 = static_cast<Core::Ota &>(custom->GetComponent());
    Core::OtaParameters params = u3.GetParameters();
    params.TransconductancePerAmp = 18.0;
    params.OutputResistance = 10.0e6;
    u3.SetCustomParameters(params);
    u3.SetLinearizingDiodes(true);
    elements.push_back(std::move(custom));

    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    CHECK(saved.find("\"linearizing_diodes\": true") != std::string::npos);

    const GUI::LoadedSchematic loaded = LoadOrFail(saved);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 3);

    const auto &l1 = static_cast<const Core::Ota &>(loaded.Elements[0]->GetComponent());
    CHECK(std::string_view(l1.GetModelName()) == "LM13700");
    CHECK_FALSE(l1.HasLinearizingDiodes());
    CHECK_FALSE(l1.IsCustom());

    const auto &l2 = static_cast<const Core::Ota &>(loaded.Elements[1]->GetComponent());
    CHECK(std::string_view(l2.GetModelName()) == "CA3080");
    CHECK(l2.HasLinearizingDiodes());
    CHECK_FALSE(l2.IsCustom());

    const auto &l3 = static_cast<const Core::Ota &>(loaded.Elements[2]->GetComponent());
    CHECK(l3.IsCustom());
    CHECK(l3.HasLinearizingDiodes());
    CHECK_THAT(l3.GetParameters().TransconductancePerAmp, WithinRel(18.0, 1e-12));
    CHECK_THAT(l3.GetParameters().OutputResistance, WithinRel(10.0e6, 1e-12));

    std::string invalid_flag = saved;
    const std::size_t pos = invalid_flag.find("true");
    REQUIRE(pos != std::string::npos);
    invalid_flag.replace(pos, std::string("true").size(), "\"yes\"");
    const auto bad_read = GUI::LoadSchematic(invalid_flag);
    REQUIRE(bad_read.has_value());
    CHECK(bad_read->Elements.size() == 2);
    REQUIRE(bad_read->Warnings.size() == 1);
    CHECK(bad_read->Warnings.front().find("linearizing_diodes") != std::string::npos);
}

TEST_CASE("Nodalys backend simulates Core::Ota in OP and AC", "[ota][backend]") {
    const TestSupport::NodalysInUse nodalys_in_use;

    Core::Circuit circuit;
    Core::VoltageSource vdd;
    vdd.SetName("Vdd");
    vdd.SetValue(15.0);
    Core::VoltageSource vee;
    vee.SetName("Vee");
    vee.SetValue(-15.0);
    Core::CurrentSource ibias;
    ibias.SetName("Ibias");
    ibias.SetValue(200.0e-6);
    Core::VoltageSource vin;
    vin.SetName("Vin");
    vin.SetSourceType(Core::Source::SourceType::AC);
    vin.SetAC({.Amplitude = 0.0, .Frequency = 1000.0, .Offset = 1.0e-3, .Magnitude = 1.0});
    Core::VoltageSource vinn;
    vinn.SetName("Vinn");
    vinn.SetValue(0.0);
    Core::Resistor rload;
    rload.SetName("Rload");
    rload.SetValue(10.0e3);
    Core::Ota ota;
    ota.SetName("U1");
    ota.SetModel(*Core::FindOtaModel(Core::ComponentType::OTA, "LM13700"));
    Core::Ground gnd;

    circuit.Add(vdd, {4, 0});
    circuit.Add(vee, {5, 0});
    circuit.Add(ibias, {0, 3});
    circuit.Add(vin, {1, 0});
    circuit.Add(vinn, {2, 0});
    circuit.Add(rload, {6, 0});
    circuit.Add(ota, {1, 2, 3, 4, 5, 6});
    circuit.Add(gnd, {0});

    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(circuit);
    if (!op_run.Result.has_value()) {
        FAIL("OP failed: " << op_run.Result.error());
    }
    const double expected_gm = 19.2 * 200.0e-6;
    CHECK_THAT(FindCurrent(*op_run.Result, "U1.IABC"), WithinRel(200.0e-6, 1e-4));
    CHECK_THAT(op_run.Result->NodeVoltages[6], WithinRel(expected_gm * 1.0e-3 * 10.0e3, 0.01));

    const Core::ACSweepRun ac_run =
        Core::RunACSweep(circuit, {.StartFrequency = 1000.0, .StopFrequency = 10000.0, .PointsPerDecade = 1});
    if (!ac_run.Result.has_value()) {
        FAIL("AC failed: " << ac_run.Result.error());
    }
    const double out_mag = std::pow(10.0, ac_run.Result->NodeMagnitudesDecibels[6][0] / 20.0);
    CHECK_THAT(out_mag / 10.0e3, WithinRel(expected_gm, 0.01));
}

TEST_CASE("PartEditor renders preset and custom OTA controls", "[ota][part_editor]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::Preferences preferences;
    GUI::PartEditor editor(schematic, preferences);

    schematic.AddElement(GUI::CreateElement(Core::ComponentType::OTA, {0, 0}, GUI::Rotation::R0));
    schematic.SelectElement(0);

    ImGui::NewFrame();
    ImGui::SetNextWindowSize({600.0f, 800.0f}, ImGuiCond_Always);
    if (ImGui::Begin("OtaEditorTest")) {
        editor.Draw();
    }
    ImGui::End();
    ImGui::Render();
    gui.FinishFrame();

    static_cast<Core::Ota &>(schematic.GetElement(0).GetComponent()).SetCustom();
    ImGui::NewFrame();
    ImGui::SetNextWindowSize({600.0f, 800.0f}, ImGuiCond_Always);
    if (ImGui::Begin("OtaEditorTest")) {
        editor.Draw();
    }
    ImGui::End();
    ImGui::Render();
    gui.FinishFrame();
}

TEST_CASE("OTA BiasPinDropTempco validates, converts, round-trips in JSON, and preserves legacy files",
          "[ota][temperature]") {
    Core::OtaParameters params = Core::FindOtaModel(Core::ComponentType::OTA, "CA3080")->Parameters;
    CHECK_THAT(params.BiasPinDropTempco, WithinAbs(-2.0e-3, 1.0e-12));
    CHECK(Core::Ota::IsValidParameters(params));

    params.BiasPinDropTempco = 0.0;
    CHECK(Core::Ota::IsValidParameters(params));
    params.BiasPinDropTempco = 1.5e-3;
    CHECK(Core::Ota::IsValidParameters(params));
    params.BiasPinDropTempco = std::numeric_limits<double>::quiet_NaN();
    CHECK_FALSE(Core::Ota::IsValidParameters(params));
    params.BiasPinDropTempco = -std::numeric_limits<double>::infinity();
    CHECK_FALSE(Core::Ota::IsValidParameters(params));

    params.BiasPinDropTempco = -3.5e-3;
    const Nodalys::OtaParameters nodalys_params = Core::ToNodalysOtaParameters(params);
    CHECK_THAT(nodalys_params.BiasPinDropTempco, WithinAbs(-3.5e-3, 1.0e-12));

    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::OTA, {0, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("U1");
    auto &ota = static_cast<Core::Ota &>(elements.back()->GetComponent());
    ota.SetCustomParameters(params);
    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    CHECK(saved.find("\"vbias_tc\"") != std::string::npos);

    const GUI::LoadedSchematic loaded = LoadOrFail(saved);
    REQUIRE(loaded.Elements.size() == 1);
    const auto &reloaded = static_cast<const Core::Ota &>(loaded.Elements[0]->GetComponent());
    CHECK_THAT(reloaded.GetParameters().BiasPinDropTempco, WithinAbs(-3.5e-3, 1.0e-12));

    // Legacy JSON omitting vbias_tc must stay loadable and inherit the default LM13700 value (-4 mV/K).
    std::string legacy = saved;
    const std::size_t key_pos = legacy.find("\"vbias_tc\"");
    REQUIRE(key_pos != std::string::npos);
    const std::size_t comma_pos = legacy.find(',', key_pos);
    const std::size_t brace_pos = legacy.find('}', key_pos);
    REQUIRE(brace_pos != std::string::npos);
    if (comma_pos != std::string::npos && comma_pos < brace_pos) {
        legacy.erase(key_pos, comma_pos - key_pos + 1);
    } else {
        const std::size_t prev_comma = legacy.rfind(',', key_pos);
        REQUIRE(prev_comma != std::string::npos);
        legacy.erase(prev_comma, brace_pos - prev_comma);
    }
    const GUI::LoadedSchematic legacy_loaded = LoadOrFail(legacy);
    REQUIRE(legacy_loaded.Elements.size() == 1);
    const auto &legacy_ota = static_cast<const Core::Ota &>(legacy_loaded.Elements[0]->GetComponent());
    CHECK_THAT(legacy_ota.GetParameters().BiasPinDropTempco, WithinAbs(-4.0e-3, 1.0e-12));
}

TEST_CASE("OTA parasitic capacitances default to zero, validate, convert, and round-trip in JSON",
          "[ota][bandwidth][parasitics]") {
    Core::OtaParameters params = Core::FindOtaModel(Core::ComponentType::OTA, "LM13700")->Parameters;
    CHECK(params.InputCapacitance == 0.0);
    CHECK(params.OutputCapacitance == 0.0);
    CHECK(Core::Ota::IsValidParameters(params));

    params.InputCapacitance = -1.0e-12;
    CHECK_FALSE(Core::Ota::IsValidParameters(params));
    params.InputCapacitance = 4.0e-12;
    params.OutputCapacitance = std::numeric_limits<double>::quiet_NaN();
    CHECK_FALSE(Core::Ota::IsValidParameters(params));

    params.OutputCapacitance = 5.0e-12;
    CHECK(Core::Ota::IsValidParameters(params));
    const Nodalys::OtaParameters nodalys_params = Core::ToNodalysOtaParameters(params);
    CHECK_THAT(nodalys_params.InputCapacitance, WithinAbs(4.0e-12, 1.0e-20));
    CHECK_THAT(nodalys_params.OutputCapacitance, WithinAbs(5.0e-12, 1.0e-20));

    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::OTA, {0, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("U1");
    auto &ota = static_cast<Core::Ota &>(elements.back()->GetComponent());
    ota.SetCustomParameters(params);
    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    CHECK(saved.find("\"cin\"") != std::string::npos);
    CHECK(saved.find("\"cout\"") != std::string::npos);

    const GUI::LoadedSchematic loaded = LoadOrFail(saved);
    REQUIRE(loaded.Elements.size() == 1);
    const auto &reloaded = static_cast<const Core::Ota &>(loaded.Elements[0]->GetComponent());
    CHECK_THAT(reloaded.GetParameters().InputCapacitance, WithinAbs(4.0e-12, 1.0e-20));
    CHECK_THAT(reloaded.GetParameters().OutputCapacitance, WithinAbs(5.0e-12, 1.0e-20));
}

TEST_CASE("OTA DiodeBiasCurrent validates, excludes legacy flag, converts, exports netlist, and round-trips",
          "[ota][linearization][diode_bias]") {
    Core::OtaParameters params = Core::FindOtaModel(Core::ComponentType::OTA, "LM13700")->Parameters;
    CHECK(params.DiodeBiasCurrent == 0.0);
    CHECK(Core::Ota::IsValidParameters(params));

    params.DiodeBiasCurrent = -1.0e-6;
    CHECK_FALSE(Core::Ota::IsValidParameters(params));
    params.DiodeBiasCurrent = 1.1e-3;
    CHECK_FALSE(Core::Ota::IsValidParameters(params));
    params.DiodeBiasCurrent = 500.0e-6;
    params.LinearizingDiodes = true;
    CHECK_FALSE(Core::Ota::IsValidParameters(params));
    params.LinearizingDiodes = false;
    CHECK(Core::Ota::IsValidParameters(params));

    const Nodalys::OtaParameters nodalys_params = Core::ToNodalysOtaParameters(params);
    CHECK_THAT(nodalys_params.DiodeBiasCurrent, WithinAbs(500.0e-6, 1.0e-12));

    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::OTA, {0, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("U1");
    auto &ota = static_cast<Core::Ota &>(elements.back()->GetComponent());
    ota.SetCustomParameters(params);
    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    CHECK(saved.find("\"diode_bias_current\"") != std::string::npos);

    const GUI::LoadedSchematic loaded = LoadOrFail(saved);
    REQUIRE(loaded.Elements.size() == 1);
    const auto &reloaded = static_cast<const Core::Ota &>(loaded.Elements[0]->GetComponent());
    CHECK_THAT(reloaded.GetParameters().DiodeBiasCurrent, WithinAbs(500.0e-6, 1.0e-12));

    Core::Circuit circuit;
    Core::Ground gnd;
    circuit.Add(ota, {1, 2, 3, 4, 5, 6});
    circuit.Add(gnd, {0});
    const std::string netlist = circuit.ToSpiceNetlist();
    CHECK(netlist.find("IDIODE=5e-04") != std::string::npos);
}

TEST_CASE("OTA input offset and bias currents validate, convert, export netlist, and round-trip JSON",
          "[ota][offset][bias]") {
    Core::OtaParameters params = Core::FindOtaModel(Core::ComponentType::OTA, "CA3080")->Parameters;
    CHECK(params.InputOffsetVoltage == 0.0);
    CHECK(params.InputBiasCurrent == 0.0);
    CHECK(params.InputOffsetCurrent == 0.0);
    CHECK(Core::Ota::IsValidParameters(params));

    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    params.InputOffsetVoltage = nan;
    CHECK_FALSE(Core::Ota::IsValidParameters(params));
    params.InputOffsetVoltage = 0.0;
    params.InputBiasCurrent = inf;
    CHECK_FALSE(Core::Ota::IsValidParameters(params));
    params.InputBiasCurrent = 0.0;
    params.InputOffsetCurrent = -inf;
    CHECK_FALSE(Core::Ota::IsValidParameters(params));

    params.InputOffsetVoltage = 0.4e-3;
    params.InputBiasCurrent = 2.0e-6;
    params.InputOffsetCurrent = 0.1e-6;
    CHECK(Core::Ota::IsValidParameters(params));

    const Nodalys::OtaParameters nodalys_params = Core::ToNodalysOtaParameters(params);
    CHECK_THAT(nodalys_params.InputOffsetVoltage, WithinAbs(0.4e-3, 1.0e-12));
    CHECK_THAT(nodalys_params.InputBiasCurrent, WithinAbs(2.0e-6, 1.0e-12));
    CHECK_THAT(nodalys_params.InputOffsetCurrent, WithinAbs(0.1e-6, 1.0e-12));

    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::OTA, {0, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("U1");
    auto &ota = static_cast<Core::Ota &>(elements.back()->GetComponent());
    ota.SetCustomParameters(params);
    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    CHECK(saved.find("\"vos\"") != std::string::npos);
    CHECK(saved.find("\"ib\"") != std::string::npos);
    CHECK(saved.find("\"ios\"") != std::string::npos);

    const GUI::LoadedSchematic loaded = LoadOrFail(saved);
    REQUIRE(loaded.Elements.size() == 1);
    const auto &reloaded = static_cast<const Core::Ota &>(loaded.Elements[0]->GetComponent());
    CHECK_THAT(reloaded.GetParameters().InputOffsetVoltage, WithinAbs(0.4e-3, 1.0e-12));
    CHECK_THAT(reloaded.GetParameters().InputBiasCurrent, WithinAbs(2.0e-6, 1.0e-12));
    CHECK_THAT(reloaded.GetParameters().InputOffsetCurrent, WithinAbs(0.1e-6, 1.0e-12));

    // Legacy JSON omitting vos/ib/ios must default all three to 0.0.
    std::string legacy = saved;
    for (const char *key : {"\"vos\"", "\"ib\"", "\"ios\""}) {
        const std::size_t pos = legacy.find(key);
        REQUIRE(pos != std::string::npos);
        const std::size_t line_start = legacy.rfind('\n', pos);
        const std::size_t line_end = legacy.find('\n', pos);
        REQUIRE(line_start != std::string::npos);
        REQUIRE(line_end != std::string::npos);
        legacy.erase(line_start, line_end - line_start);
    }
    // Strip any trailing comma left before the closing brace.
    const std::size_t last_comma = legacy.rfind(",\n      }");
    if (last_comma != std::string::npos) {
        legacy.erase(last_comma, 1);
    }
    const GUI::LoadedSchematic loaded_legacy = LoadOrFail(legacy);
    REQUIRE(loaded_legacy.Elements.size() == 1);
    const auto &reloaded_legacy = static_cast<const Core::Ota &>(loaded_legacy.Elements[0]->GetComponent());
    CHECK(reloaded_legacy.GetParameters().InputOffsetVoltage == 0.0);
    CHECK(reloaded_legacy.GetParameters().InputBiasCurrent == 0.0);
    CHECK(reloaded_legacy.GetParameters().InputOffsetCurrent == 0.0);

    Core::Circuit circuit;
    Core::Ground gnd;
    circuit.Add(ota, {1, 2, 3, 4, 5, 6});
    circuit.Add(gnd, {0});
    const std::string netlist = circuit.ToSpiceNetlist();
    CHECK(netlist.find("VOS=4e-04") != std::string::npos);
    CHECK(netlist.find("IB=2u") != std::string::npos);
    CHECK(netlist.find("IOS=1e-07") != std::string::npos);
}

TEST_CASE("OTA noise density validates, converts, exports netlist, and round-trips JSON", "[ota][noise]") {
    Core::OtaParameters params = Core::FindOtaModel(Core::ComponentType::OTA, "CA3080")->Parameters;
    CHECK(params.NoiseDensityVPerSqrtHz == 0.0);
    CHECK(Core::Ota::IsValidParameters(params));

    for (const double bad :
         {-1.0e-9, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()}) {
        params.NoiseDensityVPerSqrtHz = bad;
        CHECK_FALSE(Core::Ota::IsValidParameters(params));
    }
    params.NoiseDensityVPerSqrtHz = 20.0e-9;
    CHECK(Core::Ota::IsValidParameters(params));

    const Nodalys::OtaParameters nodalys_params = Core::ToNodalysOtaParameters(params);
    CHECK_THAT(nodalys_params.NoiseDensityVPerSqrtHz, WithinAbs(20.0e-9, 1.0e-18));

    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::OTA, {0, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("U1");
    auto &ota = static_cast<Core::Ota &>(elements.back()->GetComponent());
    ota.SetCustomParameters(params);
    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    CHECK(saved.find("\"noise_density\"") != std::string::npos);

    const GUI::LoadedSchematic loaded = LoadOrFail(saved);
    REQUIRE(loaded.Elements.size() == 1);
    const auto &reloaded = static_cast<const Core::Ota &>(loaded.Elements[0]->GetComponent());
    CHECK_THAT(reloaded.GetParameters().NoiseDensityVPerSqrtHz, WithinAbs(20.0e-9, 1.0e-18));

    // Legacy JSON omitting noise_density defaults to 0.0.
    std::string legacy = saved;
    const std::size_t pos = legacy.find("\"noise_density\"");
    REQUIRE(pos != std::string::npos);
    const std::size_t line_start = legacy.rfind('\n', pos);
    const std::size_t line_end = legacy.find('\n', pos);
    REQUIRE(line_start != std::string::npos);
    REQUIRE(line_end != std::string::npos);
    legacy.erase(line_start, line_end - line_start);
    const std::size_t last_comma = legacy.rfind(",\n      }");
    if (last_comma != std::string::npos) {
        legacy.erase(last_comma, 1);
    }
    const GUI::LoadedSchematic loaded_legacy = LoadOrFail(legacy);
    REQUIRE(loaded_legacy.Elements.size() == 1);
    const auto &reloaded_legacy = static_cast<const Core::Ota &>(loaded_legacy.Elements[0]->GetComponent());
    CHECK(reloaded_legacy.GetParameters().NoiseDensityVPerSqrtHz == 0.0);

    Core::Circuit circuit;
    Core::Ground gnd;
    circuit.Add(ota, {1, 2, 3, 4, 5, 6});
    circuit.Add(gnd, {0});
    const std::string netlist = circuit.ToSpiceNetlist();
    CHECK(netlist.find("NOISE=20n") != std::string::npos);
}
