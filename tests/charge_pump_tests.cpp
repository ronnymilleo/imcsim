/**
 * @file    charge_pump_tests.cpp
 * @brief   Integration tests for the DC-DC charge pump (LT1054 / TC1044SCPA / MAX1044 / ICL7660S) part: catalog,
 *          BOOST pin behavior, topology and simulation mode independence, validation, netlist export, ngspice refusal,
 *          Nodalys OP and transient, composed single-converter dual-rail behavior, JSON round-trip, BOM, and UI
 *          terminals.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/parameter_conversion.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/charge_pump.h"
#include "circuit/components/diode.h"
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
#include "ui_elements/ui_charge_pump.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cstddef>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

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

} // namespace

TEST_CASE("Charge pump catalog includes LT1054, TC1044SCPA, MAX1044, and ICL7660S and preserves built-in IC on mode "
          "changes",
          "[charge_pump][component]") {
    Core::ChargePump pump;
    CHECK(pump.GetType() == Core::ComponentType::CHARGE_PUMP);
    CHECK(Core::IsChargePump(Core::ComponentType::CHARGE_PUMP));
    CHECK(std::string_view(Core::GetTypeName(Core::ComponentType::CHARGE_PUMP)) == "CHARGE_PUMP");
    CHECK(Core::ParseComponentType("CHARGE_PUMP") == Core::ComponentType::CHARGE_PUMP);
    CHECK(std::string_view(pump.GetModelName()) == "LT1054");
    CHECK(Core::GetChargePumpModels().size() == 4);

    const Core::ChargePumpModel *lt1054 = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "LT1054");
    const Core::ChargePumpModel *tc1044 = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "TC1044SCPA");
    const Core::ChargePumpModel *max1044 = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "MAX1044");
    const Core::ChargePumpModel *icl7660s = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "ICL7660S");
    REQUIRE(lt1054 != nullptr);
    REQUIRE(tc1044 != nullptr);
    REQUIRE(max1044 != nullptr);
    REQUIRE(icl7660s != nullptr);
    CHECK(Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "UNKNOWN") == nullptr);
    CHECK(Core::ChargePump::IsValidParameters(icl7660s->Parameters));
    CHECK_THAT(icl7660s->Parameters.SwitchingFrequencyHz, WithinRel(5.0e3, 1e-12));
    CHECK_THAT(icl7660s->BoostedSwitchingFrequencyHz, WithinRel(17.5e3, 1e-12));
    CHECK_THAT(icl7660s->Parameters.OutputResistance, WithinRel(60.0, 1e-12));
    CHECK_THAT(icl7660s->Parameters.SwitchResistance, WithinRel(10.0, 1e-12));
    CHECK_THAT(icl7660s->Parameters.QuiescentCurrent, WithinRel(80.0e-6, 1e-12));
    CHECK_THAT(icl7660s->Parameters.MaxOutputCurrent, WithinRel(0.020, 1e-12));
    CHECK_THAT(tc1044->BoostedSwitchingFrequencyHz, WithinRel(22.5e3, 1e-12));
    CHECK_THAT(max1044->Parameters.SwitchingFrequencyHz, WithinRel(10.0e3, 1e-12));
    CHECK_THAT(max1044->BoostedSwitchingFrequencyHz, WithinRel(30.0e3, 1e-12));
    CHECK_THAT(lt1054->BoostedSwitchingFrequencyHz, WithinAbs(0.0, 1e-12));

    pump.SetModel(*tc1044);
    pump.SetTopology(Core::ChargePumpTopology::INVERTER);
    pump.SetSimulationMode(Core::ChargePumpSimulationMode::SWITCHED);
    CHECK(std::string_view(pump.GetModelName()) == "TC1044SCPA");
    CHECK_FALSE(pump.IsCustom());
    CHECK(pump.GetTopology() == Core::ChargePumpTopology::INVERTER);
    CHECK(pump.GetSimulationMode() == Core::ChargePumpSimulationMode::SWITCHED);

    const Core::ChargePumpParameters effective = pump.GetEffectiveParameters();
    CHECK(effective.Topology == Core::ChargePumpTopology::INVERTER);
    CHECK(effective.SimulationMode == Core::ChargePumpSimulationMode::SWITCHED);
    CHECK_THAT(effective.SwitchingFrequencyHz, WithinRel(10.0e3, 1e-12));
    CHECK_THAT(effective.OutputResistance, WithinRel(65.0, 1e-12));
    CHECK_THAT(effective.SwitchResistance, WithinRel(20.0, 1e-12));
    CHECK(Core::ChargePump::IsValidParameters(effective));

    const Nodalys::ChargePumpParameters nodalys = Core::ToNodalysChargePumpParameters(effective);
    CHECK(nodalys.Topology == Nodalys::ChargePumpTopology::INVERTER);
    CHECK(nodalys.SimulationMode == Nodalys::ChargePumpSimulationMode::SWITCHED);

    Core::ChargePumpParameters invalid = effective;
    invalid.OutputResistance = 0.0;
    CHECK_FALSE(Core::ChargePump::IsValidParameters(invalid));
    invalid = effective;
    invalid.DiodeDrop = -0.5;
    CHECK_FALSE(Core::ChargePump::IsValidParameters(invalid));
}

TEST_CASE("Charge pump netlist, probes, BOM, symbol terminals, and ngspice refusal behave as expected",
          "[charge_pump]") {
    Core::Circuit circuit;
    Core::ChargePump pump;
    pump.SetName("U1");
    pump.SetTopology(Core::ChargePumpTopology::INVERTER);
    const std::vector<Core::CurrentProbe> probes = Core::GetCurrentProbes(pump);
    REQUIRE(probes.size() == 5);
    CHECK(std::string_view(probes[0].Label) == "VDD");
    CHECK(std::string_view(probes[1].Label) == "GND");
    CHECK(std::string_view(probes[2].Label) == "CAP_P");
    CHECK(std::string_view(probes[3].Label) == "CAP_N");
    CHECK(std::string_view(probes[4].Label) == "VOUT");

    Core::Ground gnd;
    circuit.Add(pump, {1, 0, 2, 3, 4});
    circuit.Add(gnd, {0});
    const std::string netlist = circuit.ToSpiceNetlist();
    CHECK(netlist.find(".subckt imcsim_charge_pump") != std::string::npos);
    CHECK(netlist.find("X-U1 1 0 2 3 4 imcsim_charge_pump") != std::string::npos);
    CHECK(netlist.find("TOPO=inverter") != std::string::npos);
    CHECK(netlist.find("MODE=fast_averaged") != std::string::npos);

    const Core::NgspiceBackend ngspice;
    const auto refusal =
        Core::FindUnsupported(ngspice, {Core::ComponentType::CHARGE_PUMP}, Core::AnalysisKind::OPERATING_POINT);
    REQUIRE(refusal.has_value());
    CHECK(refusal->find("Nodalys") != std::string::npos);

    const TestSupport::NodalysInUse nodalys;
    CHECK_FALSE(Core::FindUnsupported(Core::GetBackend(),
                                      {Core::ComponentType::CHARGE_PUMP},
                                      Core::AnalysisKind::OPERATING_POINT)
                    .has_value());

    std::unique_ptr<GUI::UIElement> ui =
        GUI::CreateElement(Core::ComponentType::CHARGE_PUMP, {0, 0}, GUI::Rotation::R0);
    REQUIRE(ui != nullptr);
    const std::vector<GUI::GridPoint> terminals = ui->GetTerminals();
    REQUIRE(terminals.size() == 5);
    CHECK(terminals[0] == GUI::GridPoint{-4, -1});
    CHECK(terminals[1] == GUI::GridPoint{-4, 1});
    CHECK(terminals[2] == GUI::GridPoint{-1, 3});
    CHECK(terminals[3] == GUI::GridPoint{1, 3});
    CHECK(terminals[4] == GUI::GridPoint{4, 0});

    GUI::Schematic schematic;
    schematic.AddElement(std::move(ui));
    schematic.GetElement(0).GetComponent().SetName("U1");
    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].Quantity == 1);
    CHECK(rows[0].ValueOrModel == "LT1054");
}

TEST_CASE("Charge pump runs OP and transient on Nodalys in FAST_AVERAGED and SWITCHED modes",
          "[charge_pump][simulator]") {
    const TestSupport::NodalysInUse nodalys;

    Core::Circuit fast_circuit;
    Core::VoltageSource vdd;
    vdd.SetName("Vdd");
    vdd.SetValue(9.0);
    Core::ChargePump pump;
    pump.SetName("U1");
    Core::Capacitor cfly;
    cfly.SetName("Cfly");
    cfly.SetValue(10e-6);
    Core::Resistor rload;
    rload.SetName("Rload");
    rload.SetValue(1000.0);
    Core::Ground gnd;

    fast_circuit.Add(vdd, {1, 0});
    fast_circuit.Add(pump, {1, 0, 2, 3, 4});
    fast_circuit.Add(cfly, {2, 3});
    fast_circuit.Add(rload, {4, 0});
    fast_circuit.Add(gnd, {0});

    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(fast_circuit);
    REQUIRE(op_run.Result.has_value());
    CHECK_THAT(op_run.Result->NodeVoltages[4], WithinAbs(17.1 * 1000.0 / 1015.0, 0.05));

    Core::Circuit switched_circuit;
    Core::ChargePump switched_pump;
    switched_pump.SetName("U1");
    switched_pump.SetSimulationMode(Core::ChargePumpSimulationMode::SWITCHED);
    Core::Capacitor cout;
    cout.SetName("Cout");
    cout.SetValue(10e-6);
    switched_circuit.Add(vdd, {1, 0});
    switched_circuit.Add(switched_pump, {1, 0, 2, 3, 4});
    switched_circuit.Add(cfly, {2, 3});
    switched_circuit.Add(cout, {4, 0});
    switched_circuit.Add(rload, {4, 0});
    switched_circuit.Add(gnd, {0});

    const Core::TransientRun tr_run = Core::RunTransient(switched_circuit, {.StopTime = 3.0e-3, .TimeStep = 5.0e-6});
    REQUIRE(tr_run.Result.has_value());
    CHECK(tr_run.Result->NodeVoltages[4].back() > 15.8);
}

TEST_CASE("Charge pump saves and loads built-in and custom parameters with topology and simulation mode",
          "[charge_pump][schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    std::unique_ptr<GUI::UIElement> built_in =
        GUI::CreateElement(Core::ComponentType::CHARGE_PUMP, {0, 0}, GUI::Rotation::R0);
    auto &built_in_pump = static_cast<Core::ChargePump &>(built_in->GetComponent());
    const Core::ChargePumpModel *tc1044 = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "TC1044SCPA");
    REQUIRE(tc1044 != nullptr);
    built_in_pump.SetModel(*tc1044);
    built_in_pump.SetTopology(Core::ChargePumpTopology::INVERTER);
    built_in_pump.SetSimulationMode(Core::ChargePumpSimulationMode::SWITCHED);
    built_in_pump.SetName("U1");
    elements.push_back(std::move(built_in));

    std::unique_ptr<GUI::UIElement> custom =
        GUI::CreateElement(Core::ComponentType::CHARGE_PUMP, {10, 0}, GUI::Rotation::R0);
    auto &custom_pump = static_cast<Core::ChargePump &>(custom->GetComponent());
    Core::ChargePumpParameters custom_params = tc1044->Parameters;
    custom_params.SwitchingFrequencyHz = 40.0e3;
    custom_params.OutputResistance = 22.0;
    custom_pump.SetCustomParameters(custom_params);
    custom_pump.SetTopology(Core::ChargePumpTopology::DOUBLER);
    custom_pump.SetSimulationMode(Core::ChargePumpSimulationMode::FAST_AVERAGED);
    custom_pump.SetName("U2");
    elements.push_back(std::move(custom));

    const std::string json = GUI::SaveSchematic(elements, {}, {}, {});
    const GUI::LoadedSchematic loaded = LoadOrFail(json);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 2);

    const auto &loaded_u1 = static_cast<const Core::ChargePump &>(loaded.Elements[0]->GetComponent());
    CHECK(std::string_view(loaded_u1.GetModelName()) == "TC1044SCPA");
    CHECK_FALSE(loaded_u1.IsCustom());
    CHECK(loaded_u1.GetTopology() == Core::ChargePumpTopology::INVERTER);
    CHECK(loaded_u1.GetSimulationMode() == Core::ChargePumpSimulationMode::SWITCHED);

    const auto &loaded_u2 = static_cast<const Core::ChargePump &>(loaded.Elements[1]->GetComponent());
    CHECK(loaded_u2.IsCustom());
    CHECK(loaded_u2.GetTopology() == Core::ChargePumpTopology::DOUBLER);
    CHECK(loaded_u2.GetSimulationMode() == Core::ChargePumpSimulationMode::FAST_AVERAGED);
    CHECK_THAT(loaded_u2.GetParameters().SwitchingFrequencyHz, WithinRel(40.0e3, 1e-12));
    CHECK_THAT(loaded_u2.GetParameters().OutputResistance, WithinRel(22.0, 1e-12));
}

TEST_CASE("Composed TC1044SCPA inverter with external 1N5817 doubler generates dual rails only in SWITCHED mode",
          "[charge_pump][simulator]") {
    const TestSupport::NodalysInUse nodalys;
    const Core::ChargePumpModel *tc1044 = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "TC1044SCPA");
    const Core::DiodeModel *schottky = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N5817");
    REQUIRE(tc1044 != nullptr);
    REQUIRE(schottky != nullptr);

    auto run_dual_rail = [&](const Core::ChargePumpSimulationMode mode) {
        constexpr double VDD_VOLTS = 9.0;
        constexpr double CAP_FARADS = 10.0e-6;
        constexpr double NEG_LOAD_OHMS = 1.8e3;
        constexpr double POS_LOAD_OHMS = 2.2e3;
        constexpr double STOP_SECONDS = 25.0e-3;
        constexpr double STEP_SECONDS = 5.0e-6;

        Core::Circuit circuit;
        Core::VoltageSource vdd;
        vdd.SetName("Vdd");
        vdd.SetValue(VDD_VOLTS);

        Core::ChargePump pump;
        pump.SetName("U1");
        pump.SetModel(*tc1044);
        pump.SetTopology(Core::ChargePumpTopology::INVERTER);
        pump.SetSimulationMode(mode);

        Core::Capacitor cfly1;
        cfly1.SetName("Cfly1");
        cfly1.SetValue(CAP_FARADS);
        Core::Capacitor cres_neg;
        cres_neg.SetName("CresNeg");
        cres_neg.SetValue(CAP_FARADS);
        Core::Capacitor cfly2;
        cfly2.SetName("Cfly2");
        cfly2.SetValue(CAP_FARADS);
        Core::Capacitor cres_pos;
        cres_pos.SetName("CresPos");
        cres_pos.SetValue(CAP_FARADS);

        Core::Diode d1(Core::ComponentType::DIODE);
        d1.SetName("D1");
        d1.SetModel(*schottky);
        Core::Diode d2(Core::ComponentType::DIODE);
        d2.SetName("D2");
        d2.SetModel(*schottky);

        Core::Resistor rneg;
        rneg.SetName("Rneg");
        rneg.SetValue(NEG_LOAD_OHMS);
        Core::Resistor rpos;
        rpos.SetName("Rpos");
        rpos.SetValue(POS_LOAD_OHMS);
        Core::Ground gnd;

        circuit.Add(vdd, {1, 0});
        circuit.Add(pump, {1, 0, 2, 3, 4});
        circuit.Add(cfly1, {2, 3});
        circuit.Add(cres_neg, {4, 0});
        circuit.Add(cfly2, {2, 5});
        circuit.Add(d1, {1, 5});
        circuit.Add(d2, {5, 6});
        circuit.Add(cres_pos, {6, 0});
        circuit.Add(rneg, {4, 0});
        circuit.Add(rpos, {6, 0});
        circuit.Add(gnd, {0});

        return Core::RunTransient(circuit, {.StopTime = STOP_SECONDS, .TimeStep = STEP_SECONDS});
    };

    const Core::TransientRun switched = run_dual_rail(Core::ChargePumpSimulationMode::SWITCHED);
    REQUIRE(switched.Result.has_value());
    const double sw_vneg = switched.Result->NodeVoltages[4].back();
    const double sw_vpos = switched.Result->NodeVoltages[6].back();
    INFO("Core SWITCHED end: Vneg=" << sw_vneg << " V, Vpos=" << sw_vpos << " V");
    CHECK(sw_vneg < -7.0);
    CHECK(sw_vpos > 14.0);

    const Core::TransientRun averaged = run_dual_rail(Core::ChargePumpSimulationMode::FAST_AVERAGED);
    REQUIRE(averaged.Result.has_value());
    const double avg_vneg = averaged.Result->NodeVoltages[4].back();
    const double avg_vpos = averaged.Result->NodeVoltages[6].back();
    INFO("Core FAST_AVERAGED end: Vneg=" << avg_vneg << " V, Vpos=" << avg_vpos << " V");
    CHECK(avg_vneg < -8.0);
    CHECK(avg_vpos < 9.0);
}

TEST_CASE("Charge pump BOOST pin updates effective frequency, netlist, BOM, and disables cleanly on unsupported models",
          "[charge_pump][component][bom]") {
    const Core::ChargePumpModel *lt1054 = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "LT1054");
    const Core::ChargePumpModel *tc1044 = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "TC1044SCPA");
    const Core::ChargePumpModel *max1044 = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "MAX1044");
    const Core::ChargePumpModel *icl7660s = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "ICL7660S");
    REQUIRE(lt1054 != nullptr);
    REQUIRE(tc1044 != nullptr);
    REQUIRE(max1044 != nullptr);
    REQUIRE(icl7660s != nullptr);

    Core::ChargePump pump;
    pump.SetName("U1");
    CHECK_FALSE(pump.SupportsBoost());
    pump.SetBoostEnabled(true);
    CHECK_FALSE(pump.IsBoostEnabled());

    pump.SetModel(*tc1044);
    CHECK(pump.SupportsBoost());
    pump.SetBoostEnabled(true);
    CHECK(pump.IsBoostEnabled());
    CHECK(std::string_view(pump.GetModelName()) == "TC1044SCPA");
    CHECK_FALSE(pump.IsCustom());
    CHECK_THAT(pump.GetEffectiveParameters().SwitchingFrequencyHz, WithinRel(22.5e3, 1e-12));

    pump.SetModel(*max1044);
    CHECK(pump.SupportsBoost());
    CHECK_THAT(pump.GetEffectiveParameters().SwitchingFrequencyHz, WithinRel(30.0e3, 1e-12));

    pump.SetModel(*icl7660s);
    CHECK(pump.SupportsBoost());
    CHECK(pump.IsBoostEnabled());
    CHECK(std::string_view(pump.GetModelName()) == "ICL7660S");
    CHECK_FALSE(pump.IsCustom());
    CHECK_THAT(pump.GetEffectiveParameters().SwitchingFrequencyHz, WithinRel(17.5e3, 1e-12));

    Core::Circuit circuit;
    Core::Ground gnd;
    circuit.Add(pump, {1, 0, 2, 3, 4});
    circuit.Add(gnd, {0});
    const std::string boosted_netlist = circuit.ToSpiceNetlist();
    CHECK(boosted_netlist.find("BOOST=1") != std::string::npos);
    CHECK(boosted_netlist.find("FSW=17.5k") != std::string::npos);

    const Core::NgspiceBackend ngspice;
    CHECK(Core::FindUnsupported(ngspice, {Core::ComponentType::CHARGE_PUMP}, Core::AnalysisKind::OPERATING_POINT)
              .has_value());

    std::unique_ptr<GUI::UIElement> ui =
        GUI::CreateElement(Core::ComponentType::CHARGE_PUMP, {0, 0}, GUI::Rotation::R0);
    REQUIRE(ui != nullptr);
    auto &ui_pump = static_cast<Core::ChargePump &>(ui->GetComponent());
    ui_pump.SetName("U1");
    ui_pump.SetModel(*icl7660s);
    ui_pump.SetBoostEnabled(true);
    GUI::Schematic schematic;
    schematic.AddElement(std::move(ui));
    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].Quantity == 1);
    CHECK(rows[0].ValueOrModel == "ICL7660S");

    pump.SetModel(*lt1054);
    CHECK_FALSE(pump.SupportsBoost());
    CHECK_FALSE(pump.IsBoostEnabled());
    CHECK_THAT(pump.GetEffectiveParameters().SwitchingFrequencyHz, WithinRel(25.0e3, 1e-12));

    pump.SetModel(*icl7660s);
    pump.SetBoostEnabled(true);
    REQUIRE(pump.IsBoostEnabled());
    pump.SetCustom();
    CHECK_FALSE(pump.SupportsBoost());
    CHECK_FALSE(pump.IsBoostEnabled());
}

TEST_CASE("Charge pump JSON persists boost flag only when enabled and rejects invalid boost entries",
          "[charge_pump][schematic_file]") {
    const Core::ChargePumpModel *icl7660s = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "ICL7660S");
    const Core::ChargePumpModel *tc1044 = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "TC1044SCPA");
    REQUIRE(icl7660s != nullptr);
    REQUIRE(tc1044 != nullptr);

    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    std::unique_ptr<GUI::UIElement> unboosted =
        GUI::CreateElement(Core::ComponentType::CHARGE_PUMP, {0, 0}, GUI::Rotation::R0);
    auto &u1 = static_cast<Core::ChargePump &>(unboosted->GetComponent());
    u1.SetName("U1");
    u1.SetModel(*icl7660s);
    elements.push_back(std::move(unboosted));

    std::unique_ptr<GUI::UIElement> boosted =
        GUI::CreateElement(Core::ComponentType::CHARGE_PUMP, {10, 0}, GUI::Rotation::R0);
    auto &u2 = static_cast<Core::ChargePump &>(boosted->GetComponent());
    u2.SetName("U2");
    u2.SetModel(*tc1044);
    u2.SetTopology(Core::ChargePumpTopology::INVERTER);
    u2.SetSimulationMode(Core::ChargePumpSimulationMode::SWITCHED);
    u2.SetBoostEnabled(true);
    elements.push_back(std::move(boosted));

    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    // Boost is omitted when disabled to avoid churn in default/legacy files
    CHECK(saved.find("\"boost\": false") == std::string::npos);
    CHECK(saved.find("\"boost\": true") != std::string::npos);

    const GUI::LoadedSchematic loaded = LoadOrFail(saved);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 2);
    const auto &loaded_u1 = static_cast<const Core::ChargePump &>(loaded.Elements[0]->GetComponent());
    const auto &loaded_u2 = static_cast<const Core::ChargePump &>(loaded.Elements[1]->GetComponent());
    CHECK(std::string_view(loaded_u1.GetModelName()) == "ICL7660S");
    CHECK_FALSE(loaded_u1.IsBoostEnabled());
    CHECK(std::string_view(loaded_u2.GetModelName()) == "TC1044SCPA");
    CHECK(loaded_u2.IsBoostEnabled());
    CHECK_THAT(loaded_u2.GetEffectiveParameters().SwitchingFrequencyHz, WithinRel(22.5e3, 1e-12));

    // Legacy file omitting "boost" loads cleanly with boost disabled
    std::string legacy_json = saved;
    const std::string_view boost_entry = "\"boost\": true";
    const std::size_t boost_pos = legacy_json.find(boost_entry);
    REQUIRE(boost_pos != std::string::npos);
    const std::size_t after_pos = boost_pos + boost_entry.size();
    const std::size_t next_comma = legacy_json.find(',', after_pos);
    const std::size_t next_brace = legacy_json.find('}', after_pos);
    if (next_comma != std::string::npos && next_comma < next_brace) {
        legacy_json.erase(boost_pos, (next_comma + 1) - boost_pos);
    } else {
        const std::size_t prev_comma = legacy_json.rfind(',', boost_pos);
        REQUIRE(prev_comma != std::string::npos);
        legacy_json.erase(prev_comma, after_pos - prev_comma);
    }
    const GUI::LoadedSchematic legacy_loaded = LoadOrFail(legacy_json);
    CHECK(legacy_loaded.Warnings.empty());
    REQUIRE(legacy_loaded.Elements.size() == 2);
    CHECK_FALSE(static_cast<const Core::ChargePump &>(legacy_loaded.Elements[1]->GetComponent()).IsBoostEnabled());

    // Non-boolean "boost" is rejected as a load warning and the element is skipped
    std::string bad_type_json = saved;
    const std::size_t bad_pos = bad_type_json.find("\"boost\": true");
    REQUIRE(bad_pos != std::string::npos);
    bad_type_json.replace(bad_pos, std::string_view("\"boost\": true").size(), "\"boost\": \"yes\"");
    const auto bad_type = GUI::LoadSchematic(bad_type_json);
    REQUIRE(bad_type.has_value());
    CHECK(bad_type->Elements.size() == 1);
    REQUIRE_FALSE(bad_type->Warnings.empty());
    CHECK(bad_type->Warnings.front().find("boost") != std::string::npos);

    // "boost": true on LT1054 (no hardware BOOST pin) is rejected as a load warning and the element is skipped
    std::string unsupported_json = saved;
    const std::size_t model_pos = unsupported_json.find("\"TC1044SCPA\"");
    REQUIRE(model_pos != std::string::npos);
    unsupported_json.replace(model_pos, std::string_view("\"TC1044SCPA\"").size(), "\"LT1054\"");
    const auto unsupported = GUI::LoadSchematic(unsupported_json);
    REQUIRE(unsupported.has_value());
    CHECK(unsupported->Elements.size() == 1);
    REQUIRE_FALSE(unsupported->Warnings.empty());
    CHECK(unsupported->Warnings.front().find("does not support") != std::string::npos);
}

TEST_CASE("ICL7660S and boosted TC1044SCPA reduce ripple and raise load voltage in Nodalys SWITCHED mode",
          "[charge_pump][simulator]") {
    const TestSupport::NodalysInUse nodalys;
    const Core::ChargePumpModel *icl7660s = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "ICL7660S");
    const Core::ChargePumpModel *tc1044 = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "TC1044SCPA");
    REQUIRE(icl7660s != nullptr);
    REQUIRE(tc1044 != nullptr);

    auto run_inverter =
        [&](const Core::ChargePumpModel &model, const Core::ChargePumpSimulationMode mode, const bool is_boost) {
            Core::Circuit circuit;
            Core::VoltageSource vdd;
            vdd.SetName("Vdd");
            vdd.SetValue(5.0);
            Core::ChargePump pump;
            pump.SetName("U1");
            pump.SetModel(model);
            pump.SetTopology(Core::ChargePumpTopology::INVERTER);
            pump.SetSimulationMode(mode);
            pump.SetBoostEnabled(is_boost);
            Core::Capacitor cfly;
            cfly.SetName("Cfly");
            cfly.SetValue(10.0e-6);
            Core::Capacitor cout;
            cout.SetName("Cout");
            cout.SetValue(10.0e-6);
            Core::Resistor rload;
            rload.SetName("Rload");
            rload.SetValue(500.0);
            Core::Ground gnd;

            circuit.Add(vdd, {1, 0});
            circuit.Add(pump, {1, 0, 2, 3, 4});
            circuit.Add(cfly, {2, 3});
            circuit.Add(cout, {4, 0});
            circuit.Add(rload, {4, 0});
            circuit.Add(gnd, {0});

            return std::make_pair(Core::RunOperatingPoint(circuit),
                                  Core::RunTransient(circuit, {.StopTime = 10.0e-3, .TimeStep = 5.0e-6}));
        };

    const auto [icl_op_nom, icl_tr_nom] = run_inverter(*icl7660s, Core::ChargePumpSimulationMode::FAST_AVERAGED, false);
    const auto [icl_op_bst, icl_tr_bst] = run_inverter(*icl7660s, Core::ChargePumpSimulationMode::FAST_AVERAGED, true);
    REQUIRE(icl_op_nom.Result.has_value());
    REQUIRE(icl_op_bst.Result.has_value());
    // FAST_AVERAGED uses fixed OutputResistance (60 Ohm) regardless of BOOST frequency
    CHECK_THAT(icl_op_nom.Result->NodeVoltages[4], WithinAbs(-5.0 * 500.0 / 560.0, 0.02));
    CHECK_THAT(icl_op_bst.Result->NodeVoltages[4], WithinAbs(icl_op_nom.Result->NodeVoltages[4], 1e-6));

    const auto icl_sw_nom = run_inverter(*icl7660s, Core::ChargePumpSimulationMode::SWITCHED, false).second;
    const auto icl_sw_bst = run_inverter(*icl7660s, Core::ChargePumpSimulationMode::SWITCHED, true).second;
    REQUIRE(icl_sw_nom.Result.has_value());
    REQUIRE(icl_sw_bst.Result.has_value());
    const TailStats icl_nom = MeasureTailStats(*icl_sw_nom.Result, 4, 8.0e-3);
    const TailStats icl_bst = MeasureTailStats(*icl_sw_bst.Result, 4, 8.0e-3);
    INFO("ICL7660S 5kHz: Vout=" << icl_nom.Average << " V, ripple=" << icl_nom.RippleVpp << " Vpp");
    INFO("ICL7660S 17.5kHz boost: Vout=" << icl_bst.Average << " V, ripple=" << icl_bst.RippleVpp << " Vpp");
    CHECK(icl_bst.Average < icl_nom.Average);
    CHECK(icl_bst.RippleVpp < icl_nom.RippleVpp);

    const auto tc_sw_nom = run_inverter(*tc1044, Core::ChargePumpSimulationMode::SWITCHED, false).second;
    const auto tc_sw_bst = run_inverter(*tc1044, Core::ChargePumpSimulationMode::SWITCHED, true).second;
    REQUIRE(tc_sw_nom.Result.has_value());
    REQUIRE(tc_sw_bst.Result.has_value());
    const TailStats tc_nom = MeasureTailStats(*tc_sw_nom.Result, 4, 8.0e-3);
    const TailStats tc_bst = MeasureTailStats(*tc_sw_bst.Result, 4, 8.0e-3);
    INFO("TC1044SCPA 10kHz: Vout=" << tc_nom.Average << " V, ripple=" << tc_nom.RippleVpp << " Vpp");
    INFO("TC1044SCPA 22.5kHz boost: Vout=" << tc_bst.Average << " V, ripple=" << tc_bst.RippleVpp << " Vpp");
    CHECK(tc_bst.Average < tc_nom.Average);
    CHECK(tc_bst.RippleVpp < tc_nom.RippleVpp);
}
