/**
 * @file    charge_pump_tests.cpp
 * @brief   Integration tests for the DC-DC charge pump (LT1054 / TC1044SCPA / MAX1044) part: catalog, topology and
 *          simulation mode independence, validation, netlist export, ngspice refusal, Nodalys OP and transient,
 *          composed single-converter dual-rail behavior, JSON round-trip, BOM, and UI terminals.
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
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

TEST_CASE("Charge pump catalog includes LT1054, TC1044SCPA, and MAX1044 and preserves built-in IC on mode changes",
          "[charge_pump][component]") {
    Core::ChargePump pump;
    CHECK(pump.GetType() == Core::ComponentType::CHARGE_PUMP);
    CHECK(Core::IsChargePump(Core::ComponentType::CHARGE_PUMP));
    CHECK(std::string_view(Core::GetTypeName(Core::ComponentType::CHARGE_PUMP)) == "CHARGE_PUMP");
    CHECK(Core::ParseComponentType("CHARGE_PUMP") == Core::ComponentType::CHARGE_PUMP);
    CHECK(std::string_view(pump.GetModelName()) == "LT1054");
    CHECK(Core::GetChargePumpModels().size() == 3);

    const Core::ChargePumpModel *lt1054 = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "LT1054");
    const Core::ChargePumpModel *tc1044 = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "TC1044SCPA");
    const Core::ChargePumpModel *max1044 = Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "MAX1044");
    REQUIRE(lt1054 != nullptr);
    REQUIRE(tc1044 != nullptr);
    REQUIRE(max1044 != nullptr);
    CHECK(Core::FindChargePumpModel(Core::ComponentType::CHARGE_PUMP, "UNKNOWN") == nullptr);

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
