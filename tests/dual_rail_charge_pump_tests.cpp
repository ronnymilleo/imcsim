/**
 * @file    dual_rail_charge_pump_tests.cpp
 * @brief   Integration tests for the six-terminal single-converter dual-rail DC-DC charge pump part: catalog parity,
 *          BOOST pin behavior, validation, netlist export, current probes, structural diagnostics, ngspice refusal,
 *          JSON round-trip, BOM, UI terminals, and end-to-end Nodalys OP and transient simulation.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/parameter_conversion.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/charge_pump.h"
#include "circuit/components/dual_rail_charge_pump.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "nodalys_in_use.h"
#include "schematic/bom.h"
#include "schematic/element_factory.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include "schematic_loading.h"
#include "simulation/simulation_backend.h"
#include "simulation/simulator.h"
#include "simulation/structural_diagnostics.h"
#include "ui_elements/ui_dual_rail_charge_pump.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double VDD_VOLTS = 9.0;
constexpr double CAP_FARADS = 10.0e-6;
constexpr double KLON_NEG_LOAD_OHMS = 1.8e3;
constexpr double KLON_POS_LOAD_OHMS = 2.2e3;
constexpr double STOP_SECONDS = 30.0e-3;
constexpr double TAIL_START_SECONDS = 25.0e-3;
constexpr double STEP_SECONDS = 5.0e-6;

/**
 * @struct  TailStats
 * @brief   Average voltage and peak-to-peak ripple measured over the steady-state tail of a transient waveform.
 */
struct TailStats {
    double Average = 0.0;
    double RippleVpp = 0.0;
};

TailStats MeasureTailStats(const Core::Transient &tr, const int node, const double t_start) {
    const std::vector<double> &times = tr.Times;
    const std::vector<double> &values = tr.NodeVoltages[static_cast<std::size_t>(node)];
    double sum = 0.0;
    double min_v = std::numeric_limits<double>::infinity();
    double max_v = -std::numeric_limits<double>::infinity();
    std::size_t count = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        if (times[i] >= t_start) {
            sum += values[i];
            min_v = std::min(min_v, values[i]);
            max_v = std::max(max_v, values[i]);
            ++count;
        }
    }
    REQUIRE(count > 2);
    return {.Average = sum / static_cast<double>(count), .RippleVpp = max_v - min_v};
}

double FindOpCurrent(const Core::OperatingPoint &op, const std::string_view name) {
    const auto found = std::ranges::find(op.Currents, name, &Core::ComponentCurrent::Name);
    REQUIRE(found != op.Currents.end());
    return found->Current;
}

double SumOpPumpCurrents(const Core::OperatingPoint &op, const std::string_view prefix) {
    const std::string p(prefix);
    return FindOpCurrent(op, p + ".VDD") + FindOpCurrent(op, p + ".GND") + FindOpCurrent(op, p + ".CAP_P")
         + FindOpCurrent(op, p + ".CAP_N") + FindOpCurrent(op, p + ".VOUT_NEG") + FindOpCurrent(op, p + ".VOUT_POS");
}

double FindMaxAbsTransientKcl(const Core::Transient &tr, const std::string_view prefix, const double t_start) {
    const std::string p(prefix);
    const auto find_trace = [&](const std::string &suffix) -> const std::vector<double> & {
        const auto found = std::ranges::find(tr.Currents, p + suffix, &Core::ComponentTrace::Name);
        REQUIRE(found != tr.Currents.end());
        return found->Values;
    };
    const std::vector<double> &i_vdd = find_trace(".VDD");
    const std::vector<double> &i_gnd = find_trace(".GND");
    const std::vector<double> &i_capp = find_trace(".CAP_P");
    const std::vector<double> &i_capn = find_trace(".CAP_N");
    const std::vector<double> &i_vneg = find_trace(".VOUT_NEG");
    const std::vector<double> &i_vpos = find_trace(".VOUT_POS");

    double max_abs = 0.0;
    for (std::size_t i = 0; i < tr.Times.size(); ++i) {
        if (tr.Times[i] >= t_start) {
            const double sum = i_vdd[i] + i_gnd[i] + i_capp[i] + i_capn[i] + i_vneg[i] + i_vpos[i];
            max_abs = std::max(max_abs, std::abs(sum));
        }
    }
    return max_abs;
}

void EraseJsonFlag(std::string &json, const std::string_view entry) {
    const std::size_t pos = json.find(entry);
    REQUIRE(pos != std::string::npos);
    const std::size_t after_pos = pos + entry.size();
    const std::size_t next_comma = json.find(',', after_pos);
    const std::size_t next_brace = json.find('}', after_pos);
    if (next_comma != std::string::npos && next_comma < next_brace) {
        json.erase(pos, (next_comma + 1) - pos);
    } else {
        const std::size_t prev_comma = json.rfind(',', pos);
        REQUIRE(prev_comma != std::string::npos);
        json.erase(prev_comma, after_pos - prev_comma);
    }
}

} // namespace

TEST_CASE("Dual-rail charge pump catalog mirrors ChargePump models in lockstep and validates all parameters",
          "[charge_pump][dual_rail][component]") {
    Core::DualRailChargePump pump;
    CHECK(pump.GetType() == Core::ComponentType::DUAL_RAIL_CHARGE_PUMP);
    CHECK(Core::IsDualRailChargePump(Core::ComponentType::DUAL_RAIL_CHARGE_PUMP));
    CHECK_FALSE(Core::IsDualRailChargePump(Core::ComponentType::CHARGE_PUMP));
    CHECK_FALSE(Core::IsChargePump(Core::ComponentType::DUAL_RAIL_CHARGE_PUMP));
    CHECK(std::string_view(Core::GetTypeName(Core::ComponentType::DUAL_RAIL_CHARGE_PUMP)) == "DUAL_RAIL_CHARGE_PUMP");
    CHECK(Core::ParseComponentType("DUAL_RAIL_CHARGE_PUMP") == Core::ComponentType::DUAL_RAIL_CHARGE_PUMP);
    CHECK(std::string_view(pump.GetModelName()) == "LT1054");

    const std::span<const Core::ChargePumpModel> single_models = Core::GetChargePumpModels();
    const std::span<const Core::DualRailChargePumpModel> dual_models = Core::GetDualRailChargePumpModels();
    REQUIRE(dual_models.size() == single_models.size());
    REQUIRE(dual_models.size() == 4);
    for (std::size_t i = 0; i < dual_models.size(); ++i) {
        CHECK(std::string_view(dual_models[i].Name) == single_models[i].Name);
        CHECK(dual_models[i].Type == Core::ComponentType::DUAL_RAIL_CHARGE_PUMP);
        CHECK_THAT(dual_models[i].Parameters.SwitchingFrequencyHz,
                   WithinRel(single_models[i].Parameters.SwitchingFrequencyHz, 1e-12));
        CHECK_THAT(dual_models[i].Parameters.OutputResistance,
                   WithinRel(single_models[i].Parameters.OutputResistance, 1e-12));
        CHECK_THAT(dual_models[i].Parameters.SwitchResistance,
                   WithinRel(single_models[i].Parameters.SwitchResistance, 1e-12));
        CHECK_THAT(dual_models[i].Parameters.DiodeDrop, WithinRel(single_models[i].Parameters.DiodeDrop, 1e-12));
        CHECK_THAT(dual_models[i].Parameters.QuiescentCurrent,
                   WithinRel(single_models[i].Parameters.QuiescentCurrent, 1e-12));
        CHECK_THAT(dual_models[i].Parameters.MaxOutputCurrent,
                   WithinRel(single_models[i].Parameters.MaxOutputCurrent, 1e-12));
        CHECK_THAT(dual_models[i].Parameters.BoostCapacitance, WithinRel(10.0e-6, 1e-12));
        CHECK_THAT(dual_models[i].Parameters.CrossCouplingFactor, WithinRel(0.5, 1e-12));
        CHECK_THAT(dual_models[i].BoostedSwitchingFrequencyHz,
                   WithinRel(single_models[i].BoostedSwitchingFrequencyHz, 1e-12));
        CHECK(Core::DualRailChargePump::IsValidParameters(dual_models[i].Parameters));
    }

    CHECK(Core::FindDualRailChargePumpModel(Core::ComponentType::DUAL_RAIL_CHARGE_PUMP, "UNKNOWN") == nullptr);
    CHECK(Core::FindDualRailChargePumpModel(Core::ComponentType::CHARGE_PUMP, "LT1054") == nullptr);

    const Core::DualRailChargePumpModel *lt1054 =
        Core::FindDualRailChargePumpModel(Core::ComponentType::DUAL_RAIL_CHARGE_PUMP, "LT1054");
    const Core::DualRailChargePumpModel *tc1044 =
        Core::FindDualRailChargePumpModel(Core::ComponentType::DUAL_RAIL_CHARGE_PUMP, "TC1044SCPA");
    const Core::DualRailChargePumpModel *max1044 =
        Core::FindDualRailChargePumpModel(Core::ComponentType::DUAL_RAIL_CHARGE_PUMP, "MAX1044");
    const Core::DualRailChargePumpModel *icl7660s =
        Core::FindDualRailChargePumpModel(Core::ComponentType::DUAL_RAIL_CHARGE_PUMP, "ICL7660S");
    REQUIRE(lt1054 != nullptr);
    REQUIRE(tc1044 != nullptr);
    REQUIRE(max1044 != nullptr);
    REQUIRE(icl7660s != nullptr);

    // BOOST is rejected on LT1054 and cleared on switching to LT1054 or Custom
    CHECK_FALSE(pump.SupportsBoost());
    pump.SetBoostEnabled(true);
    CHECK_FALSE(pump.IsBoostEnabled());

    pump.SetModel(*tc1044);
    pump.SetSimulationMode(Core::ChargePumpSimulationMode::SWITCHED);
    CHECK(pump.SupportsBoost());
    pump.SetBoostEnabled(true);
    CHECK(pump.IsBoostEnabled());
    CHECK(std::string_view(pump.GetModelName()) == "TC1044SCPA");
    CHECK_FALSE(pump.IsCustom());
    CHECK_THAT(pump.GetEffectiveParameters().SwitchingFrequencyHz, WithinRel(22.5e3, 1e-12));

    pump.SetModel(*max1044);
    CHECK(pump.IsBoostEnabled());
    CHECK_THAT(pump.GetEffectiveParameters().SwitchingFrequencyHz, WithinRel(30.0e3, 1e-12));

    pump.SetModel(*icl7660s);
    CHECK(pump.IsBoostEnabled());
    CHECK_THAT(pump.GetEffectiveParameters().SwitchingFrequencyHz, WithinRel(17.5e3, 1e-12));

    const Nodalys::DualRailChargePumpParameters nodalys =
        Core::ToNodalysDualRailChargePumpParameters(pump.GetEffectiveParameters());
    CHECK(nodalys.SimulationMode == Nodalys::ChargePumpSimulationMode::SWITCHED);
    CHECK_THAT(nodalys.SwitchingFrequencyHz, WithinRel(17.5e3, 1e-12));
    CHECK_THAT(nodalys.BoostCapacitance, WithinRel(10.0e-6, 1e-12));
    CHECK_THAT(nodalys.CrossCouplingFactor, WithinRel(0.5, 1e-12));

    pump.SetModel(*lt1054);
    CHECK_FALSE(pump.SupportsBoost());
    CHECK_FALSE(pump.IsBoostEnabled());

    pump.SetModel(*tc1044);
    pump.SetBoostEnabled(true);
    REQUIRE(pump.IsBoostEnabled());
    pump.SetCustom();
    CHECK_FALSE(pump.SupportsBoost());
    CHECK_FALSE(pump.IsBoostEnabled());

    // Parameter validation rejects invalid BoostCapacitance and CrossCouplingFactor bounds
    Core::DualRailChargePumpParameters invalid = tc1044->Parameters;
    invalid.BoostCapacitance = 0.0;
    CHECK_FALSE(Core::DualRailChargePump::IsValidParameters(invalid));
    invalid = tc1044->Parameters;
    invalid.BoostCapacitance = -1.0e-6;
    CHECK_FALSE(Core::DualRailChargePump::IsValidParameters(invalid));
    invalid = tc1044->Parameters;
    invalid.CrossCouplingFactor = -0.01;
    CHECK_FALSE(Core::DualRailChargePump::IsValidParameters(invalid));
    invalid = tc1044->Parameters;
    invalid.CrossCouplingFactor = 0.95;
    CHECK_FALSE(Core::DualRailChargePump::IsValidParameters(invalid));
    invalid = tc1044->Parameters;
    invalid.CrossCouplingFactor = 0.0;
    CHECK(Core::DualRailChargePump::IsValidParameters(invalid));
    invalid = tc1044->Parameters;
    invalid.OutputResistance = 0.0;
    CHECK_FALSE(Core::DualRailChargePump::IsValidParameters(invalid));
    invalid = tc1044->Parameters;
    invalid.DiodeDrop = -0.1;
    CHECK_FALSE(Core::DualRailChargePump::IsValidParameters(invalid));
}

TEST_CASE("Dual-rail charge pump netlist, probes, diagnostics, BOM, UI terminals, and ngspice refusal match contract",
          "[charge_pump][dual_rail][bom][structural_diagnostics]") {
    const Core::DualRailChargePumpModel *tc1044 =
        Core::FindDualRailChargePumpModel(Core::ComponentType::DUAL_RAIL_CHARGE_PUMP, "TC1044SCPA");
    REQUIRE(tc1044 != nullptr);

    Core::DualRailChargePump pump;
    pump.SetName("U1");
    pump.SetModel(*tc1044);
    pump.SetSimulationMode(Core::ChargePumpSimulationMode::SWITCHED);
    pump.SetBoostEnabled(true);

    const std::vector<Core::CurrentProbe> probes = Core::GetCurrentProbes(pump);
    REQUIRE(probes.size() == 6);
    CHECK(std::string_view(probes[0].Label) == "VDD");
    CHECK(std::string_view(probes[1].Label) == "GND");
    CHECK(std::string_view(probes[2].Label) == "CAP_P");
    CHECK(std::string_view(probes[3].Label) == "CAP_N");
    CHECK(std::string_view(probes[4].Label) == "VOUT_NEG");
    CHECK(std::string_view(probes[5].Label) == "VOUT_POS");

    Core::Circuit circuit;
    Core::VoltageSource vdd;
    vdd.SetName("Vdd");
    vdd.SetValue(VDD_VOLTS);
    Core::Capacitor cfly;
    cfly.SetName("Cfly");
    cfly.SetValue(CAP_FARADS);
    Core::Capacitor cneg;
    cneg.SetName("Cneg");
    cneg.SetValue(CAP_FARADS);
    Core::Capacitor cpos;
    cpos.SetName("Cpos");
    cpos.SetValue(CAP_FARADS);
    Core::Ground gnd;

    circuit.Add(vdd, {1, 0});
    circuit.Add(pump, {1, 0, 2, 3, 4, 5});
    circuit.Add(cfly, {2, 3});
    circuit.Add(cneg, {4, 0});
    circuit.Add(cpos, {5, 0});
    circuit.Add(gnd, {0});

    const std::string netlist = circuit.ToSpiceNetlist();
    CHECK(netlist.find(".subckt imcsim_charge_pump_dual_rail") != std::string::npos);
    CHECK(netlist.find("X-U1 1 0 2 3 4 5 imcsim_charge_pump_dual_rail") != std::string::npos);
    CHECK(netlist.find("MODE=switched") != std::string::npos);
    CHECK(netlist.find("BOOST=1") != std::string::npos);
    CHECK(netlist.find("FSW=22.5k") != std::string::npos);
    CHECK(netlist.find("CBOOST=10u") != std::string::npos);
    CHECK(netlist.find("KCROSS=0.5") != std::string::npos);

    // All 6 pins have DC paths to GND through the dual-rail charge pump edge rule
    const std::vector<Core::StructuralDiagnostic> diagnostics = Core::DiagnoseCircuitStructure(circuit);
    const bool has_no_dc_path = std::ranges::any_of(diagnostics, [](const Core::StructuralDiagnostic &d) {
        return d.Kind == Core::StructuralDiagnosticKind::NO_DC_PATH_TO_GROUND;
    });
    CHECK_FALSE(has_no_dc_path);

    const Core::NgspiceBackend ngspice;
    const auto refusal = Core::FindUnsupported(ngspice,
                                               {Core::ComponentType::DUAL_RAIL_CHARGE_PUMP},
                                               Core::AnalysisKind::OPERATING_POINT);
    REQUIRE(refusal.has_value());
    CHECK(refusal->find("Nodalys") != std::string::npos);

    const TestSupport::NodalysInUse nodalys;
    CHECK_FALSE(Core::FindUnsupported(Core::GetBackend(),
                                      {Core::ComponentType::DUAL_RAIL_CHARGE_PUMP},
                                      Core::AnalysisKind::OPERATING_POINT)
                    .has_value());

    std::unique_ptr<GUI::UIElement> ui =
        GUI::CreateElement(Core::ComponentType::DUAL_RAIL_CHARGE_PUMP, {0, 0}, GUI::Rotation::R0);
    REQUIRE(ui != nullptr);
    const std::vector<GUI::GridPoint> terminals = ui->GetTerminals();
    REQUIRE(terminals.size() == 6);
    CHECK(terminals[0] == GUI::GridPoint{-4, -1});
    CHECK(terminals[1] == GUI::GridPoint{-4, 1});
    CHECK(terminals[2] == GUI::GridPoint{-1, 3});
    CHECK(terminals[3] == GUI::GridPoint{1, 3});
    CHECK(terminals[4] == GUI::GridPoint{4, 1});
    CHECK(terminals[5] == GUI::GridPoint{4, -1});

    auto &ui_pump = static_cast<Core::DualRailChargePump &>(ui->GetComponent());
    ui_pump.SetName("U1");
    ui_pump.SetModel(*tc1044);
    ui_pump.SetBoostEnabled(true);
    GUI::Schematic schematic;
    schematic.AddElement(std::move(ui));
    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].Quantity == 1);
    CHECK(rows[0].ValueOrModel == "TC1044SCPA");
}

TEST_CASE("Dual-rail charge pump JSON round-trips built-in, boosted, custom, and rejects invalid boost flags",
          "[charge_pump][dual_rail][schematic_file]") {
    const Core::DualRailChargePumpModel *tc1044 =
        Core::FindDualRailChargePumpModel(Core::ComponentType::DUAL_RAIL_CHARGE_PUMP, "TC1044SCPA");
    const Core::DualRailChargePumpModel *icl7660s =
        Core::FindDualRailChargePumpModel(Core::ComponentType::DUAL_RAIL_CHARGE_PUMP, "ICL7660S");
    REQUIRE(tc1044 != nullptr);
    REQUIRE(icl7660s != nullptr);

    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    std::unique_ptr<GUI::UIElement> built_in =
        GUI::CreateElement(Core::ComponentType::DUAL_RAIL_CHARGE_PUMP, {0, 0}, GUI::Rotation::R0);
    auto &u1 = static_cast<Core::DualRailChargePump &>(built_in->GetComponent());
    u1.SetName("U1");
    u1.SetModel(*icl7660s);
    elements.push_back(std::move(built_in));

    std::unique_ptr<GUI::UIElement> boosted =
        GUI::CreateElement(Core::ComponentType::DUAL_RAIL_CHARGE_PUMP, {10, 0}, GUI::Rotation::R0);
    auto &u2 = static_cast<Core::DualRailChargePump &>(boosted->GetComponent());
    u2.SetName("U2");
    u2.SetModel(*tc1044);
    u2.SetSimulationMode(Core::ChargePumpSimulationMode::SWITCHED);
    u2.SetBoostEnabled(true);
    elements.push_back(std::move(boosted));

    std::unique_ptr<GUI::UIElement> custom =
        GUI::CreateElement(Core::ComponentType::DUAL_RAIL_CHARGE_PUMP, {20, 0}, GUI::Rotation::R0);
    auto &u3 = static_cast<Core::DualRailChargePump &>(custom->GetComponent());
    u3.SetName("U3");
    Core::DualRailChargePumpParameters custom_params = tc1044->Parameters;
    custom_params.SwitchingFrequencyHz = 35.0e3;
    custom_params.OutputResistance = 24.0;
    custom_params.BoostCapacitance = 22.0e-6;
    custom_params.CrossCouplingFactor = 0.35;
    u3.SetCustomParameters(custom_params);
    u3.SetSimulationMode(Core::ChargePumpSimulationMode::FAST_AVERAGED);
    elements.push_back(std::move(custom));

    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    CHECK(saved.find("\"boost\": false") == std::string::npos);
    CHECK(saved.find("\"boost\": true") != std::string::npos);
    CHECK(saved.find("\"cboost\"") != std::string::npos);
    CHECK(saved.find("\"kcross\"") != std::string::npos);

    const GUI::LoadedSchematic loaded = LoadOrFail(saved);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 3);

    const auto &l1 = static_cast<const Core::DualRailChargePump &>(loaded.Elements[0]->GetComponent());
    CHECK(std::string_view(l1.GetModelName()) == "ICL7660S");
    CHECK_FALSE(l1.IsBoostEnabled());
    CHECK(l1.GetSimulationMode() == Core::ChargePumpSimulationMode::FAST_AVERAGED);

    const auto &l2 = static_cast<const Core::DualRailChargePump &>(loaded.Elements[1]->GetComponent());
    CHECK(std::string_view(l2.GetModelName()) == "TC1044SCPA");
    CHECK(l2.IsBoostEnabled());
    CHECK(l2.GetSimulationMode() == Core::ChargePumpSimulationMode::SWITCHED);
    CHECK_THAT(l2.GetEffectiveParameters().SwitchingFrequencyHz, WithinRel(22.5e3, 1e-12));

    const auto &l3 = static_cast<const Core::DualRailChargePump &>(loaded.Elements[2]->GetComponent());
    CHECK(l3.IsCustom());
    CHECK_FALSE(l3.IsBoostEnabled());
    CHECK_THAT(l3.GetParameters().SwitchingFrequencyHz, WithinRel(35.0e3, 1e-12));
    CHECK_THAT(l3.GetParameters().OutputResistance, WithinRel(24.0, 1e-12));
    CHECK_THAT(l3.GetParameters().BoostCapacitance, WithinRel(22.0e-6, 1e-12));
    CHECK_THAT(l3.GetParameters().CrossCouplingFactor, WithinRel(0.35, 1e-12));

    // Legacy omission without "boost" loads cleanly with boost disabled
    std::string legacy_json = saved;
    EraseJsonFlag(legacy_json, "\"boost\": true");
    const GUI::LoadedSchematic legacy_loaded = LoadOrFail(legacy_json);
    CHECK(legacy_loaded.Warnings.empty());
    REQUIRE(legacy_loaded.Elements.size() == 3);
    CHECK_FALSE(
        static_cast<const Core::DualRailChargePump &>(legacy_loaded.Elements[1]->GetComponent()).IsBoostEnabled());

    // Non-boolean "boost" is rejected as a load warning and the element is skipped
    std::string bad_type_json = saved;
    const std::size_t bad_pos = bad_type_json.find("\"boost\": true");
    REQUIRE(bad_pos != std::string::npos);
    bad_type_json.replace(bad_pos, std::string_view("\"boost\": true").size(), "\"boost\": 1");
    const auto bad_type = GUI::LoadSchematic(bad_type_json);
    REQUIRE(bad_type.has_value());
    CHECK(bad_type->Elements.size() == 2);
    REQUIRE_FALSE(bad_type->Warnings.empty());
    CHECK(bad_type->Warnings.front().find("boost") != std::string::npos);

    // "boost": true on LT1054 (no hardware BOOST pin) is rejected as a load warning and the element is skipped
    std::string unsupported_json = saved;
    const std::size_t model_pos = unsupported_json.find("\"TC1044SCPA\"");
    REQUIRE(model_pos != std::string::npos);
    unsupported_json.replace(model_pos, std::string_view("\"TC1044SCPA\"").size(), "\"LT1054\"");
    const auto unsupported = GUI::LoadSchematic(unsupported_json);
    REQUIRE(unsupported.has_value());
    CHECK(unsupported->Elements.size() == 2);
    REQUIRE_FALSE(unsupported->Warnings.empty());
    CHECK(unsupported->Warnings.front().find("does not support") != std::string::npos);
}

TEST_CASE("Dual-rail charge pump runs Klon-like boosted TC1044SCPA load end to end in FAST_AVERAGED and SWITCHED modes",
          "[charge_pump][dual_rail][simulator]") {
    const TestSupport::NodalysInUse nodalys;
    const Core::DualRailChargePumpModel *tc1044 =
        Core::FindDualRailChargePumpModel(Core::ComponentType::DUAL_RAIL_CHARGE_PUMP, "TC1044SCPA");
    REQUIRE(tc1044 != nullptr);

    struct DualRailBench {
        Core::VoltageSource Vdd;
        Core::DualRailChargePump Pump;
        Core::Capacitor Cfly;
        Core::Capacitor Cneg;
        Core::Capacitor Cpos;
        Core::Resistor Rneg;
        Core::Resistor Rpos;
        Core::Ground Gnd;
        Core::Circuit Circuit;
    };

    auto build_bench = [&](DualRailBench &bench, const Core::ChargePumpSimulationMode mode, const bool is_boost) {
        bench.Vdd.SetName("Vdd");
        bench.Vdd.SetValue(VDD_VOLTS);
        bench.Pump.SetName("U1");
        bench.Pump.SetModel(*tc1044);
        bench.Pump.SetSimulationMode(mode);
        bench.Pump.SetBoostEnabled(is_boost);
        bench.Cfly.SetName("Cfly");
        bench.Cfly.SetValue(CAP_FARADS);
        bench.Cneg.SetName("Cneg");
        bench.Cneg.SetValue(CAP_FARADS);
        bench.Cpos.SetName("Cpos");
        bench.Cpos.SetValue(CAP_FARADS);
        bench.Rneg.SetName("Rneg");
        bench.Rneg.SetValue(KLON_NEG_LOAD_OHMS);
        bench.Rpos.SetName("Rpos");
        bench.Rpos.SetValue(KLON_POS_LOAD_OHMS);

        bench.Circuit.Add(bench.Vdd, {1, 0});
        bench.Circuit.Add(bench.Pump, {1, 0, 2, 3, 4, 5});
        bench.Circuit.Add(bench.Cfly, {2, 3});
        bench.Circuit.Add(bench.Cneg, {4, 0});
        bench.Circuit.Add(bench.Cpos, {5, 0});
        bench.Circuit.Add(bench.Rneg, {4, 0});
        bench.Circuit.Add(bench.Rpos, {5, 0});
        bench.Circuit.Add(bench.Gnd, {0});
    };

    DualRailBench fast_bench;
    build_bench(fast_bench, Core::ChargePumpSimulationMode::FAST_AVERAGED, true);
    const Core::OperatingPointRun fast_op = Core::RunOperatingPoint(fast_bench.Circuit);
    REQUIRE(fast_op.Result.has_value());
    const double fast_vneg = fast_op.Result->NodeVoltages[4];
    const double fast_vpos = fast_op.Result->NodeVoltages[5];
    const double fast_kcl = SumOpPumpCurrents(*fast_op.Result, "U1");
    INFO("FAST_AVERAGED TC1044SCPA boost: Vneg=" << fast_vneg << " V, Vpos=" << fast_vpos << " V, KCL=" << fast_kcl);
    CHECK(fast_vneg < -8.0);
    CHECK(fast_vpos > 16.0);
    CHECK_THAT(fast_kcl, WithinAbs(0.0, 1.0e-12));

    DualRailBench sw_nom_bench;
    build_bench(sw_nom_bench, Core::ChargePumpSimulationMode::SWITCHED, false);
    const Core::TransientRun sw_nom_run =
        Core::RunTransient(sw_nom_bench.Circuit, {.StopTime = STOP_SECONDS, .TimeStep = STEP_SECONDS});
    REQUIRE(sw_nom_run.Result.has_value());
    const TailStats nom_neg = MeasureTailStats(*sw_nom_run.Result, 4, TAIL_START_SECONDS);
    const TailStats nom_pos = MeasureTailStats(*sw_nom_run.Result, 5, TAIL_START_SECONDS);

    DualRailBench sw_bst_bench;
    build_bench(sw_bst_bench, Core::ChargePumpSimulationMode::SWITCHED, true);
    const Core::TransientRun sw_bst_run =
        Core::RunTransient(sw_bst_bench.Circuit, {.StopTime = STOP_SECONDS, .TimeStep = STEP_SECONDS});
    REQUIRE(sw_bst_run.Result.has_value());
    const TailStats bst_neg = MeasureTailStats(*sw_bst_run.Result, 4, TAIL_START_SECONDS);
    const TailStats bst_pos = MeasureTailStats(*sw_bst_run.Result, 5, TAIL_START_SECONDS);
    const double bst_max_kcl = FindMaxAbsTransientKcl(*sw_bst_run.Result, "U1", TAIL_START_SECONDS);

    INFO("SWITCHED TC1044SCPA 10kHz: Vneg=" << nom_neg.Average << " V (" << nom_neg.RippleVpp << " Vpp), Vpos="
                                            << nom_pos.Average << " V (" << nom_pos.RippleVpp << " Vpp)");
    INFO("SWITCHED TC1044SCPA 22.5kHz boost: Vneg=" << bst_neg.Average << " V (" << bst_neg.RippleVpp
                                                    << " Vpp), Vpos=" << bst_pos.Average << " V (" << bst_pos.RippleVpp
                                                    << " Vpp), maxKCL=" << bst_max_kcl);

    // Boosted switching frequency lowers ripple and brings rails closer to ideal (-VDD, 2*VDD - 2*Vd)
    CHECK(bst_neg.Average < nom_neg.Average);
    CHECK(bst_pos.Average > nom_pos.Average);
    CHECK(bst_neg.RippleVpp < nom_neg.RippleVpp);
    CHECK(bst_pos.RippleVpp < nom_pos.RippleVpp);
    CHECK_THAT(bst_max_kcl, WithinAbs(0.0, 5.0e-4));

    // Period-averaged SWITCHED boosted rails agree reasonably with FAST_AVERAGED under matching IC parameters
    CHECK_THAT(bst_neg.Average, WithinAbs(fast_vneg, 0.8));
    CHECK_THAT(bst_pos.Average, WithinAbs(fast_vpos, 1.5));
}

TEST_CASE("Dual-rail charge pump handles unloaded outputs gracefully and refuses invalid parameters",
          "[charge_pump][dual_rail][simulator]") {
    const TestSupport::NodalysInUse nodalys;

    Core::Circuit unloaded;
    Core::VoltageSource vdd;
    vdd.SetName("Vdd");
    vdd.SetValue(VDD_VOLTS);
    Core::DualRailChargePump pump;
    pump.SetName("U1");
    Core::Capacitor cfly;
    cfly.SetName("Cfly");
    cfly.SetValue(CAP_FARADS);
    Core::Ground gnd;
    unloaded.Add(vdd, {1, 0});
    unloaded.Add(pump, {1, 0, 2, 3, 4, 5});
    unloaded.Add(cfly, {2, 3});
    unloaded.Add(gnd, {0});

    const Core::OperatingPointRun unloaded_op = Core::RunOperatingPoint(unloaded);
    REQUIRE(unloaded_op.Result.has_value());
    CHECK_THAT(unloaded_op.Result->NodeVoltages[4], WithinAbs(-9.0, 0.05));
    CHECK_THAT(unloaded_op.Result->NodeVoltages[5], WithinAbs(17.1, 0.05));
    CHECK_THAT(SumOpPumpCurrents(*unloaded_op.Result, "U1"), WithinAbs(0.0, 1.0e-12));

    Core::Circuit invalid_circuit;
    Core::DualRailChargePump bad_pump;
    bad_pump.SetName("U1");
    Core::DualRailChargePumpParameters bad_params = bad_pump.GetParameters();
    bad_params.CrossCouplingFactor = 0.99;
    bad_pump.SetCustomParameters(bad_params);
    invalid_circuit.Add(vdd, {1, 0});
    invalid_circuit.Add(bad_pump, {1, 0, 2, 3, 4, 5});
    invalid_circuit.Add(gnd, {0});
    const Core::OperatingPointRun invalid_op = Core::RunOperatingPoint(invalid_circuit);
    REQUIRE_FALSE(invalid_op.Result.has_value());
    CHECK(invalid_op.Result.error().find("CrossCouplingFactor") != std::string::npos);
}
