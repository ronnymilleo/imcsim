/**
 * @file    ota_buffer_tests.cpp
 * @brief   Integration tests for the LM13700 Darlington output buffer part: catalog, validation, probes, netlist,
 *          BOM, UI symbol, JSON round-trip, headless PartEditor, 20 mA rating warnings, legacy unbuffered OTA
 *          compatibility, and Nodalys-vs-ngspice parity.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/nodalys_backend.h"
#include "backends/nodalys/parameter_conversion.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/components/ground.h"
#include "circuit/components/ota.h"
#include "circuit/components/ota_buffer.h"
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

/**
 * @struct  StandaloneBufferFixture
 * @brief   Owns a standalone `OTA_BUFFER` test circuit and its referenced components so pointers remain valid.
 */
struct StandaloneBufferFixture {
    Core::VoltageSource Vdd;
    Core::VoltageSource Vee;
    Core::VoltageSource Vin;
    Core::Resistor Rload;
    Core::OtaBuffer Buffer;
    Core::Ground Gnd;
    Core::Circuit Circuit;

    StandaloneBufferFixture(const double vin_volts,
                            const double vdd_volts,
                            const double vee_volts,
                            const double r_load_ohms,
                            const Core::OtaBufferParameters &params = {}) {
        Vdd.SetName("Vdd");
        Vdd.SetValue(vdd_volts);
        Vee.SetName("Vee");
        Vee.SetValue(vee_volts);
        Vin.SetName("Vin");
        Vin.SetValue(vin_volts);
        Rload.SetName("Rload");
        Rload.SetValue(r_load_ohms);
        Buffer.SetName("U1B");
        if (params != Core::OtaBufferParameters{}) {
            Buffer.SetCustomParameters(params);
        }
        Circuit.Add(Vdd, {2, 0});
        Circuit.Add(Vee, {4, 0});
        Circuit.Add(Vin, {1, 0});
        Circuit.Add(Rload, {3, 4});
        Circuit.Add(Buffer, {1, 2, 3});
        Circuit.Add(Gnd, {0});
    }
};

bool HasOutputCurrentWarning(const std::vector<std::string> &warnings) {
    return std::ranges::any_of(warnings, [](const std::string &warning) {
        return warning.contains("U1B") && warning.contains("IO") && warning.contains("exceeds");
    });
}

} // namespace

TEST_CASE("OTA buffer catalog, validation, parameter conversion, and cloning match LM13700 defaults",
          "[ota][ota_buffer][component]") {
    Core::OtaBuffer buffer;
    CHECK(buffer.GetType() == Core::ComponentType::OTA_BUFFER);
    CHECK(Core::IsOtaBuffer(Core::ComponentType::OTA_BUFFER));
    CHECK_FALSE(Core::IsOta(Core::ComponentType::OTA_BUFFER));
    CHECK(std::string_view(Core::GetTypeName(Core::ComponentType::OTA_BUFFER)) == "OTA_BUFFER");
    CHECK(Core::ParseComponentType("OTA_BUFFER") == Core::ComponentType::OTA_BUFFER);
    CHECK(std::string_view(buffer.GetModelName()) == "LM13700");
    CHECK_FALSE(buffer.IsCustom());
    REQUIRE(Core::GetOtaBufferModels().size() == 1);
    CHECK(Core::FindOtaBufferModel(Core::ComponentType::OTA_BUFFER, "LM13700") != nullptr);
    CHECK(Core::FindOtaBufferModel(Core::ComponentType::OTA_BUFFER, "CA3080") == nullptr);

    Core::OtaBufferParameters custom = buffer.GetParameters();
    custom.ForwardBeta = 90.0;
    custom.OutputAreaScale = 8.0;
    custom.MaxOutputCurrent = 15.0e-3;
    CHECK(Core::OtaBuffer::IsValidParameters(custom));
    buffer.SetCustomParameters(custom);
    CHECK(buffer.IsCustom());

    const auto clone = buffer.Clone();
    const auto &cloned_buffer = static_cast<const Core::OtaBuffer &>(*clone);
    CHECK(cloned_buffer.IsCustom());
    CHECK_THAT(cloned_buffer.GetParameters().ForwardBeta, WithinRel(90.0, 1e-12));
    CHECK_THAT(cloned_buffer.GetParameters().OutputAreaScale, WithinRel(8.0, 1e-12));

    const Nodalys::OtaBufferParameters nodalys_params = Core::ToNodalysOtaBufferParameters(custom);
    CHECK_THAT(nodalys_params.ForwardBeta, WithinRel(90.0, 1e-12));
    CHECK_THAT(nodalys_params.OutputAreaScale, WithinRel(8.0, 1e-12));

    Core::OtaBufferParameters invalid = custom;
    invalid.SaturationCurrent = 0.0;
    CHECK_FALSE(Core::OtaBuffer::IsValidParameters(invalid));
    invalid = custom;
    invalid.MaxOutputCurrent = 0.0;
    CHECK_FALSE(Core::OtaBuffer::IsValidParameters(invalid));
    invalid = custom;
    invalid.BaseResistance = -1.0;
    CHECK_FALSE(Core::OtaBuffer::IsValidParameters(invalid));
}

TEST_CASE("OTA buffer probes, netlist, BOM, symbol, and ngspice support work as designed", "[ota][ota_buffer]") {
    Core::OtaBuffer buffer;
    buffer.SetName("U1B");
    const std::vector<Core::CurrentProbe> probes = Core::GetCurrentProbes(buffer);
    REQUIRE(probes.size() == 3);
    CHECK(std::string_view(probes[0].Label) == "IN");
    CHECK(std::string_view(probes[1].Label) == "VDD");
    CHECK(std::string_view(probes[2].Label) == "OUT");

    const StandaloneBufferFixture fixture(0.0, 15.0, -15.0, 5.0e3);
    const std::string netlist = fixture.Circuit.ToSpiceNetlist();
    CHECK(netlist.find(".subckt OTA_BUF_LM13700 in vdd out") != std::string::npos);
    CHECK(netlist.find("Q1 vdd in mid q_in") != std::string::npos);
    CHECK(netlist.find("Q2 vdd mid out q_out") != std::string::npos);
    CHECK(netlist.find("X-U1B 1 2 3 OTA_BUF_LM13700") != std::string::npos);

    Core::NgspiceBackend ngspice;
    CHECK_FALSE(Core::FindUnsupported(ngspice, {Core::ComponentType::OTA_BUFFER}, Core::AnalysisKind::OPERATING_POINT)
                    .has_value());
    CHECK_FALSE(
        Core::FindUnsupported(ngspice, {Core::ComponentType::OTA_BUFFER}, Core::AnalysisKind::TRANSIENT).has_value());

    GUI::Schematic schematic;
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::OTA, {0, 0}, GUI::Rotation::R0));
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::OTA_BUFFER, {10, 0}, GUI::Rotation::R0));
    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 2);
    CHECK(std::ranges::any_of(rows, [](const GUI::BomRow &row) {
        return row.Type == "OTA Darlington buffer" && row.ValueOrModel == "LM13700" && row.Quantity == 1;
    }));

    auto element = GUI::CreateElement(Core::ComponentType::OTA_BUFFER, {0, 0}, GUI::Rotation::R0);
    const std::vector<GUI::GridPoint> terminals = element->GetTerminals();
    REQUIRE(terminals.size() == 3);
    CHECK(terminals[0] == GUI::GridPoint{-3, 0}); // IN
    CHECK(terminals[1] == GUI::GridPoint{0, -2}); // VDD
    CHECK(terminals[2] == GUI::GridPoint{3, 0});  // OUT
}

TEST_CASE("OTA buffer serializes preset and custom parameters cleanly in JSON", "[ota][ota_buffer][file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    auto preset = GUI::CreateElement(Core::ComponentType::OTA_BUFFER, {0, 0}, GUI::Rotation::R0);
    preset->GetComponent().SetName("U1B");
    elements.push_back(std::move(preset));

    auto custom = GUI::CreateElement(Core::ComponentType::OTA_BUFFER, {12, 0}, GUI::Rotation::R90);
    custom->GetComponent().SetName("U2B");
    auto &u2 = static_cast<Core::OtaBuffer &>(custom->GetComponent());
    Core::OtaBufferParameters params = u2.GetParameters();
    params.ForwardBeta = 85.0;
    params.OutputAreaScale = 6.0;
    params.MaxOutputCurrent = 25.0e-3;
    u2.SetCustomParameters(params);
    elements.push_back(std::move(custom));

    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    const GUI::LoadedSchematic loaded = LoadOrFail(saved);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 2);

    const auto &l1 = static_cast<const Core::OtaBuffer &>(loaded.Elements[0]->GetComponent());
    CHECK(std::string_view(l1.GetModelName()) == "LM13700");
    CHECK_FALSE(l1.IsCustom());

    const auto &l2 = static_cast<const Core::OtaBuffer &>(loaded.Elements[1]->GetComponent());
    CHECK(l2.IsCustom());
    CHECK_THAT(l2.GetParameters().ForwardBeta, WithinRel(85.0, 1e-12));
    CHECK_THAT(l2.GetParameters().OutputAreaScale, WithinRel(6.0, 1e-12));
    CHECK_THAT(l2.GetParameters().MaxOutputCurrent, WithinRel(25.0e-3, 1e-12));
}

TEST_CASE("OTA buffer matches between Nodalys and ngspice and enforces 20 mA rating warnings", "[ota][ota_buffer]") {
    const TestSupport::NodalysInUse nodalys_in_use;

    // Normal load (~2.7 mA at +/-15 V / 5 kOhm): no rating warning, Nodalys and ngspice agree closely.
    const StandaloneBufferFixture nominal(0.0, 15.0, -15.0, 5.0e3);
    Core::NodalysBackend nodalys;
    const Core::OperatingPointRun nodalys_op = nodalys.RunOperatingPoint(nominal.Circuit, std::nullopt, false);
    REQUIRE(nodalys_op.Result.has_value());
    CHECK_FALSE(HasOutputCurrentWarning(nodalys_op.Result->Warnings));

    Core::NgspiceBackend ngspice;
    const Core::OperatingPointRun ngspice_op = ngspice.RunOperatingPoint(nominal.Circuit, std::nullopt, false);
    INFO((ngspice_op.Result ? std::string{} : ngspice_op.Result.error()));
    REQUIRE(ngspice_op.Result.has_value());
    CHECK_THAT(nodalys_op.Result->NodeVoltages[3], WithinAbs(ngspice_op.Result->NodeVoltages[3], 5e-3));
    CHECK_THAT(FindCurrent(*nodalys_op.Result, "U1B.IN") + FindCurrent(*nodalys_op.Result, "U1B.VDD")
                   + FindCurrent(*nodalys_op.Result, "U1B.OUT"),
               WithinAbs(0.0, 1e-7));

    // Overloaded output (~27 mA at +/-15 V / 500 Ohm): emits IO rating warning in OP and transient.
    const StandaloneBufferFixture overloaded(0.0, 15.0, -15.0, 500.0);
    const Core::OperatingPointRun over_op = Core::RunOperatingPoint(overloaded.Circuit);
    REQUIRE(over_op.Result.has_value());
    CHECK(HasOutputCurrentWarning(over_op.Result->Warnings));

    const Core::TransientRun over_tran = Core::RunTransient(overloaded.Circuit, {.StopTime = 1e-3, .TimeStep = 100e-6});
    REQUIRE(over_tran.Result.has_value());
    CHECK(HasOutputCurrentWarning(over_tran.Result->Warnings));
}

TEST_CASE("Legacy unbuffered CA3080 OTA remains unchanged alongside OTA buffer", "[ota][ota_buffer]") {
    const TestSupport::NodalysInUse nodalys_in_use;

    Core::Ota ca3080;
    ca3080.SetName("U1");
    ca3080.SetModel(*Core::FindOtaModel(Core::ComponentType::OTA, "CA3080"));
    CHECK(Core::GetCurrentProbes(ca3080).size() == 6);
    CHECK_FALSE(ca3080.HasLinearizingDiodes());
    CHECK_THAT(ca3080.GetParameters().BiasPinDrop, WithinRel(0.65, 1e-12));
    CHECK_THAT(ca3080.GetParameters().Headroom, WithinRel(1.0, 1e-12));
}

TEST_CASE("PartEditor renders preset and custom OTA buffer controls", "[ota][ota_buffer][part_editor]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::Preferences preferences;
    GUI::PartEditor editor(schematic, preferences);

    schematic.AddElement(GUI::CreateElement(Core::ComponentType::OTA_BUFFER, {0, 0}, GUI::Rotation::R0));
    schematic.SelectElement(0);

    ImGui::NewFrame();
    ImGui::SetNextWindowSize({600.0f, 800.0f}, ImGuiCond_Always);
    if (ImGui::Begin("OtaBufferEditorTest")) {
        editor.Draw();
    }
    ImGui::End();
    ImGui::Render();
    gui.FinishFrame();

    static_cast<Core::OtaBuffer &>(schematic.GetElement(0).GetComponent()).SetCustom();
    ImGui::NewFrame();
    ImGui::SetNextWindowSize({600.0f, 800.0f}, ImGuiCond_Always);
    if (ImGui::Begin("OtaBufferEditorTest")) {
        editor.Draw();
    }
    ImGui::End();
    ImGui::Render();
    gui.FinishFrame();
}
