/**
 * @file    compander_tests.cpp
 * @brief   Integration tests for the dual compander (NE570 / SA571 / V571) part: model catalog, mode preservation,
 *          validation, parameter conversion, JSON round-trip, netlist subcircuit, BOM, UI symbol, ngspice refusal,
 *          and Nodalys backend OP/transient simulation.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/parameter_conversion.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/circuit_netlist.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/compander.h"
#include "circuit/components/ground.h"
#include "circuit/components/voltage_source.h"
#include "nodalys_in_use.h"
#include "schematic/bom.h"
#include "schematic/element_factory.h"
#include "schematic/preferences.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include "schematic_loading.h"
#include "simulation/simulation_backend.h"
#include "simulation/simulator.h"
#include "ui_elements/ui_compander.h"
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

TEST_CASE("Compander catalog includes NE570, SA571, and V571 and preserves built-in models on mode change",
          "[compander][component]") {
    Core::Compander compander;
    CHECK(compander.GetType() == Core::ComponentType::COMPANDER);
    CHECK(Core::IsCompander(Core::ComponentType::COMPANDER));
    CHECK(std::string_view(Core::GetTypeName(Core::ComponentType::COMPANDER)) == "COMPANDER");
    CHECK(Core::ParseComponentType("COMPANDER") == Core::ComponentType::COMPANDER);
    CHECK(std::string_view(compander.GetModelName()) == "NE570");
    CHECK(compander.GetMode() == Core::CompanderMode::COMPRESSOR);
    CHECK_FALSE(compander.IsCustom());
    CHECK(Core::GetCompanderModels().size() == 3);

    const Core::CompanderModel *ne570 = Core::FindCompanderModel(Core::ComponentType::COMPANDER, "NE570");
    const Core::CompanderModel *sa571 = Core::FindCompanderModel(Core::ComponentType::COMPANDER, "SA571");
    const Core::CompanderModel *v571 = Core::FindCompanderModel(Core::ComponentType::COMPANDER, "V571");
    REQUIRE(ne570 != nullptr);
    REQUIRE(sa571 != nullptr);
    REQUIRE(v571 != nullptr);
    CHECK_THAT(ne570->Parameters.MaxGain, WithinRel(100.0, 1e-12));
    CHECK_THAT(sa571->Parameters.MaxGain, WithinRel(80.0, 1e-12));
    CHECK_THAT(sa571->Parameters.Headroom, WithinRel(0.6, 1e-12));
    CHECK_THAT(v571->Parameters.OutputResistance, WithinRel(80.0, 1e-12));
    CHECK_THAT(v571->Parameters.SupplyCurrent, WithinRel(1.8e-3, 1e-12));
    CHECK(Core::FindCompanderModel(Core::ComponentType::COMPANDER, "UNKNOWN") == nullptr);

    compander.SetMode(Core::CompanderMode::EXPANDER);
    CHECK_FALSE(compander.IsCustom());
    CHECK(std::string_view(compander.GetModelName()) == "NE570");
    CHECK(compander.GetMode() == Core::CompanderMode::EXPANDER);
    CHECK(compander.GetEffectiveParameters().Mode == Core::CompanderMode::EXPANDER);

    compander.SetModel(*sa571);
    CHECK(std::string_view(compander.GetModelName()) == "SA571");
    CHECK(compander.GetMode() == Core::CompanderMode::EXPANDER);
    CHECK(compander.GetEffectiveParameters().Mode == Core::CompanderMode::EXPANDER);

    const auto clone = compander.Clone();
    const auto &cloned_compander = static_cast<const Core::Compander &>(*clone);
    CHECK(std::string_view(cloned_compander.GetModelName()) == "SA571");
    CHECK(cloned_compander.GetMode() == Core::CompanderMode::EXPANDER);

    Core::CompanderParameters custom = v571->Parameters;
    custom.Mode = Core::CompanderMode::EXPANDER;
    custom.RectifierResistance = 22e3;
    CHECK(Core::Compander::IsValidParameters(custom));

    const Nodalys::CompanderParameters nodalys_params = Core::ToNodalysCompanderParameters(custom);
    CHECK(nodalys_params.Mode == Nodalys::CompanderMode::EXPANDER);
    CHECK_THAT(nodalys_params.RectifierResistance, WithinRel(22e3, 1e-12));

    custom.ReferenceVoltage = 0.0;
    CHECK_FALSE(Core::Compander::IsValidParameters(custom));
    custom = v571->Parameters;
    custom.MaxGain = 0.9;
    CHECK_FALSE(Core::Compander::IsValidParameters(custom));
    custom = v571->Parameters;
    custom.BiasRatio = 1.0;
    CHECK_FALSE(Core::Compander::IsValidParameters(custom));
    custom = v571->Parameters;
    custom.Headroom = -0.1;
    CHECK_FALSE(Core::Compander::IsValidParameters(custom));
}

TEST_CASE("Compander netlist, probes, BOM, symbol, and ngspice refusal behave as expected", "[compander]") {
    Core::Circuit circuit;
    Core::Compander compander;
    compander.SetName("U1");
    compander.SetMode(Core::CompanderMode::EXPANDER);
    const std::vector<Core::CurrentProbe> probes = Core::GetCurrentProbes(compander);
    REQUIRE(probes.size() == 6);
    CHECK(std::string_view(probes[0].Label) == "IN");
    CHECK(std::string_view(probes[1].Label) == "CRECT");
    CHECK(std::string_view(probes[2].Label) == "VDD");
    CHECK(std::string_view(probes[3].Label) == "GND");
    CHECK(std::string_view(probes[4].Label) == "OUT");
    CHECK(std::string_view(probes[5].Label) == "VREF");

    Core::Ground gnd;
    circuit.Add(compander, {1, 2, 3, 0, 4, 5});
    circuit.Add(gnd, {0});
    const std::string netlist = circuit.ToSpiceNetlist();
    CHECK(netlist.find(".subckt imcsim_compander") != std::string::npos);
    CHECK(netlist.find("X-U1 1 2 3 0 4 5 imcsim_compander MODE=expander") != std::string::npos);
    CHECK(netlist.find("VREF0=") != std::string::npos);
    CHECK(netlist.find("GMAX=") != std::string::npos);
    CHECK(netlist.find("RRECT=") != std::string::npos);
    CHECK(netlist.find("RIN=") != std::string::npos);
    CHECK(netlist.find("ROUT=") != std::string::npos);
    CHECK(netlist.find("BIAS=") != std::string::npos);
    CHECK(netlist.find("VHR=") != std::string::npos);
    CHECK(netlist.find("IQ=") != std::string::npos);

    Core::NgspiceBackend ngspice;
    const auto refusal =
        Core::FindUnsupported(ngspice, {Core::ComponentType::COMPANDER}, Core::AnalysisKind::OPERATING_POINT);
    REQUIRE(refusal.has_value());
    CHECK(refusal->find("Nodalys") != std::string::npos);
    const auto tran_refusal =
        Core::FindUnsupported(ngspice, {Core::ComponentType::COMPANDER}, Core::AnalysisKind::TRANSIENT);
    REQUIRE(tran_refusal.has_value());

    GUI::Schematic schematic;
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::COMPANDER, {0, 0}, GUI::Rotation::R0));
    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].Quantity == 1);
    CHECK(rows[0].ValueOrModel == "NE570");

    auto element = GUI::CreateElement(Core::ComponentType::COMPANDER, {0, 0}, GUI::Rotation::R0);
    const std::vector<GUI::GridPoint> terminals = element->GetTerminals();
    REQUIRE(terminals.size() == 6);
    CHECK(terminals[0] == GUI::GridPoint{-4, -1}); // IN
    CHECK(terminals[1] == GUI::GridPoint{-4, 1});  // CRECT
    CHECK(terminals[2] == GUI::GridPoint{0, -3});  // VDD
    CHECK(terminals[3] == GUI::GridPoint{0, 3});   // GND
    CHECK(terminals[4] == GUI::GridPoint{4, -1});  // OUT
    CHECK(terminals[5] == GUI::GridPoint{4, 1});   // VREF
}

TEST_CASE("Compander serializes built-in models, modes, and custom parameters in JSON", "[compander][file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::COMPANDER, {0, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("U1");

    auto sa571 = GUI::CreateElement(Core::ComponentType::COMPANDER, {12, 0}, GUI::Rotation::R90);
    sa571->GetComponent().SetName("U2");
    auto &u2 = static_cast<Core::Compander &>(sa571->GetComponent());
    u2.SetModel(*Core::FindCompanderModel(Core::ComponentType::COMPANDER, "SA571"));
    u2.SetMode(Core::CompanderMode::EXPANDER);
    elements.push_back(std::move(sa571));

    auto custom = GUI::CreateElement(Core::ComponentType::COMPANDER, {24, 0}, GUI::Rotation::R0);
    custom->GetComponent().SetName("U3");
    auto &u3 = static_cast<Core::Compander &>(custom->GetComponent());
    Core::CompanderParameters params = u3.GetParameters();
    params.ReferenceVoltage = 0.5;
    params.RectifierResistance = 15e3;
    u3.SetCustomParameters(params);
    u3.SetMode(Core::CompanderMode::EXPANDER);
    elements.push_back(std::move(custom));

    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    CHECK(saved.find("\"mode\": \"expander\"") != std::string::npos);

    const GUI::LoadedSchematic loaded = LoadOrFail(saved);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 3);

    const auto &l1 = static_cast<const Core::Compander &>(loaded.Elements[0]->GetComponent());
    CHECK(std::string_view(l1.GetModelName()) == "NE570");
    CHECK(l1.GetMode() == Core::CompanderMode::COMPRESSOR);
    CHECK_FALSE(l1.IsCustom());

    const auto &l2 = static_cast<const Core::Compander &>(loaded.Elements[1]->GetComponent());
    CHECK(std::string_view(l2.GetModelName()) == "SA571");
    CHECK(l2.GetMode() == Core::CompanderMode::EXPANDER);
    CHECK_FALSE(l2.IsCustom());

    const auto &l3 = static_cast<const Core::Compander &>(loaded.Elements[2]->GetComponent());
    CHECK(l3.IsCustom());
    CHECK(l3.GetMode() == Core::CompanderMode::EXPANDER);
    CHECK_THAT(l3.GetParameters().ReferenceVoltage, WithinRel(0.5, 1e-12));
    CHECK_THAT(l3.GetParameters().RectifierResistance, WithinRel(15e3, 1e-12));

    std::string invalid_mode = saved;
    const std::size_t pos = invalid_mode.find("\"expander\"");
    REQUIRE(pos != std::string::npos);
    invalid_mode.replace(pos, std::string("\"expander\"").size(), "\"bogus\"");
    const auto bad_read = GUI::LoadSchematic(invalid_mode);
    REQUIRE(bad_read.has_value());
    CHECK(bad_read->Elements.size() == 2);
    REQUIRE(bad_read->Warnings.size() == 1);
    CHECK(bad_read->Warnings.front().find("compander mode") != std::string::npos);
}

TEST_CASE("Nodalys backend simulates Core::Compander in OP and transient", "[compander][backend]") {
    const TestSupport::NodalysInUse nodalys_in_use;

    Core::Circuit circuit;
    Core::VoltageSource vdd;
    vdd.SetName("Vdd");
    vdd.SetValue(9.0);
    Core::VoltageSource vin;
    vin.SetName("Vin");
    vin.SetSourceType(Core::Source::SourceType::AC);
    vin.SetAC({.Amplitude = 0.2, .Frequency = 1000.0, .Offset = 0.0, .Magnitude = 1.0});
    Core::Capacitor cin;
    cin.SetName("Cin");
    cin.SetValue(10e-6);
    Core::Capacitor crect;
    crect.SetName("Crect");
    crect.SetValue(1e-6);
    Core::Compander compander;
    compander.SetName("U1");
    compander.SetModel(*Core::FindCompanderModel(Core::ComponentType::COMPANDER, "SA571"));
    Core::Ground gnd;

    circuit.Add(vdd, {3, 0});
    circuit.Add(vin, {6, 5});
    circuit.Add(cin, {6, 1});
    circuit.Add(crect, {2, 0});
    circuit.Add(compander, {1, 2, 3, 0, 4, 5});
    circuit.Add(gnd, {0});

    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(circuit);
    REQUIRE(op_run.Result.has_value());
    CHECK_THAT(op_run.Result->NodeVoltages[5], WithinAbs(4.5, 1e-5));
    CHECK_THAT(op_run.Result->NodeVoltages[4], WithinAbs(4.5, 1e-5));
    CHECK_THAT(FindCurrent(*op_run.Result, "U1.VDD"), WithinRel(1.6e-3, 1e-5));

    const Core::TransientRun tr_run = Core::RunTransient(circuit, {.StopTime = 0.020, .TimeStep = 25e-6});
    REQUIRE(tr_run.Result.has_value());
    CHECK(tr_run.Result->Times.size() > 100);
    CHECK(tr_run.Result->NodeVoltages[2].back() > 0.1);
}
