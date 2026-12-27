/**
 * @file    bbd_clock_driver_tests.cpp
 * @brief   Integration tests for the two-phase BBD clock driver (MN3101 / MN3102) part: model catalog, validation,
 *          parameter conversion, JSON round-trip, netlist subcircuit, UI symbol, ngspice refusal, and Nodalys OP
 *          plus transient chaining with Core::Bbd.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/parameter_conversion.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/circuit_netlist.h"
#include "circuit/components/bbd.h"
#include "circuit/components/bbd_clock_driver.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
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
#include "ui_elements/ui_bbd_clock_driver.h"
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

std::vector<double> FindRisingEdgeTimes(const Core::Transient &result, const int node, const double threshold) {
    std::vector<double> edges;
    const std::vector<double> &times = result.Times;
    const std::vector<double> &values = result.NodeVoltages[static_cast<std::size_t>(node)];
    for (std::size_t i = 1; i < times.size(); ++i) {
        if (values[i - 1] < threshold && values[i] >= threshold) {
            const double alpha = (threshold - values[i - 1]) / (values[i] - values[i - 1]);
            edges.push_back(times[i - 1] + alpha * (times[i] - times[i - 1]));
        }
    }
    return edges;
}

} // namespace

TEST_CASE("BBD clock driver catalog includes MN3101 and MN3102 and validates custom parameters",
          "[bbd_clock][component]") {
    Core::BbdClockDriver driver;
    CHECK(driver.GetType() == Core::ComponentType::BBD_CLOCK_DRIVER);
    CHECK(Core::IsBbdClockDriver(Core::ComponentType::BBD_CLOCK_DRIVER));
    CHECK(std::string_view(Core::GetTypeName(Core::ComponentType::BBD_CLOCK_DRIVER)) == "BBD_CLOCK_DRIVER");
    CHECK(Core::ParseComponentType("BBD_CLOCK_DRIVER") == Core::ComponentType::BBD_CLOCK_DRIVER);
    CHECK(std::string_view(driver.GetModelName()) == "MN3101");
    CHECK(Core::GetBbdClockDriverModels().size() == 2);

    const Core::BbdClockDriverModel *mn3101 =
        Core::FindBbdClockDriverModel(Core::ComponentType::BBD_CLOCK_DRIVER, "MN3101");
    const Core::BbdClockDriverModel *mn3102 =
        Core::FindBbdClockDriverModel(Core::ComponentType::BBD_CLOCK_DRIVER, "MN3102");
    REQUIRE(mn3101 != nullptr);
    REQUIRE(mn3102 != nullptr);
    CHECK_THAT(mn3101->Parameters.VggRatio, WithinRel(14.0 / 15.0, 1e-12));
    CHECK_THAT(mn3101->Parameters.SupplyCurrent, WithinRel(2.0e-3, 1e-12));
    CHECK_THAT(mn3102->Parameters.SupplyCurrent, WithinRel(1.5e-3, 1e-12));
    CHECK(Core::FindBbdClockDriverModel(Core::ComponentType::BBD_CLOCK_DRIVER, "UNKNOWN") == nullptr);

    Core::BbdClockDriverParameters custom = mn3101->Parameters;
    custom.OutputMode = Core::BbdClockOutputMode::TWO_PHASE_CLOCK;
    custom.OscDriveResistance = 150e3;
    CHECK(Core::BbdClockDriver::IsValidParameters(custom));

    const Nodalys::BbdClockDriverParameters nodalys_params = Core::ToNodalysBbdClockDriverParameters(custom);
    CHECK(nodalys_params.OutputMode == Nodalys::BbdClockOutputMode::TWO_PHASE_CLOCK);
    CHECK_THAT(nodalys_params.OscDriveResistance, WithinRel(150e3, 1e-12));

    custom.VggRatio = 1.5;
    CHECK_FALSE(Core::BbdClockDriver::IsValidParameters(custom));
    custom = mn3101->Parameters;
    custom.OscLowThresholdRatio = 0.8;
    custom.OscHighThresholdRatio = 0.7;
    CHECK_FALSE(Core::BbdClockDriver::IsValidParameters(custom));
}

TEST_CASE("BBD clock driver netlist, probes, BOM, symbol, and ngspice refusal behave as expected", "[bbd_clock]") {
    Core::Circuit circuit;
    Core::BbdClockDriver driver;
    driver.SetName("U1");
    const std::vector<Core::CurrentProbe> probes = Core::GetCurrentProbes(driver);
    REQUIRE(probes.size() == 7);
    CHECK(std::string_view(probes[0].Label) == "OSC");
    CHECK(std::string_view(probes[1].Label) == "MOD");
    CHECK(std::string_view(probes[2].Label) == "VDD");
    CHECK(std::string_view(probes[3].Label) == "GND");
    CHECK(std::string_view(probes[4].Label) == "CP1");
    CHECK(std::string_view(probes[5].Label) == "CP2");
    CHECK(std::string_view(probes[6].Label) == "VGG");

    Core::Ground gnd;
    circuit.Add(driver, {1, 2, 3, 0, 4, 5, 6});
    circuit.Add(gnd, {0});
    const std::string netlist = circuit.ToSpiceNetlist();
    CHECK(netlist.find(".subckt imcsim_bbd_clock") != std::string::npos);
    CHECK(netlist.find("X-U1 1 2 3 0 4 5 6 imcsim_bbd_clock") != std::string::npos);

    const Core::NgspiceBackend ngspice;
    const auto ngspice_refusal =
        Core::FindUnsupported(ngspice, {Core::ComponentType::BBD_CLOCK_DRIVER}, Core::AnalysisKind::OPERATING_POINT);
    REQUIRE(ngspice_refusal.has_value());

    const TestSupport::NodalysInUse nodalys;
    CHECK_FALSE(Core::FindUnsupported(Core::GetBackend(),
                                      {Core::ComponentType::BBD_CLOCK_DRIVER},
                                      Core::AnalysisKind::OPERATING_POINT)
                    .has_value());

    GUI::Schematic schematic;
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::BBD_CLOCK_DRIVER, {0, 0}, GUI::Rotation::R0));
    schematic.GetElement(0).GetComponent().SetName("U1");
    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].ValueOrModel == "MN3101");

    auto element = GUI::CreateElement(Core::ComponentType::BBD_CLOCK_DRIVER, {0, 0}, GUI::Rotation::R0);
    REQUIRE(element != nullptr);
    CHECK(element->GetTerminals().size() == 7);
}

TEST_CASE("BBD clock driver JSON persistence round-trips built-in and custom models", "[bbd_clock][schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::BBD_CLOCK_DRIVER, {0, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("U1");

    auto mn3102 = GUI::CreateElement(Core::ComponentType::BBD_CLOCK_DRIVER, {12, 0}, GUI::Rotation::R90);
    mn3102->GetComponent().SetName("U2");
    static_cast<Core::BbdClockDriver &>(mn3102->GetComponent())
        .SetModel(*Core::FindBbdClockDriverModel(Core::ComponentType::BBD_CLOCK_DRIVER, "MN3102"));
    elements.push_back(std::move(mn3102));

    auto custom = GUI::CreateElement(Core::ComponentType::BBD_CLOCK_DRIVER, {24, 0}, GUI::Rotation::R0);
    custom->GetComponent().SetName("U3");
    auto &custom_driver = static_cast<Core::BbdClockDriver &>(custom->GetComponent());
    Core::BbdClockDriverParameters params = custom_driver.GetParameters();
    params.OutputMode = Core::BbdClockOutputMode::TWO_PHASE_CLOCK;
    params.OscDriveResistance = 180e3;
    params.SupplyCurrent = 1.8e-3;
    custom_driver.SetCustomParameters(params);
    elements.push_back(std::move(custom));

    const std::string json = GUI::SaveSchematic(elements, {}, {}, {});
    const GUI::LoadedSchematic loaded = LoadOrFail(json);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 3);

    const auto &loaded_default = static_cast<const Core::BbdClockDriver &>(loaded.Elements[0]->GetComponent());
    const auto &loaded_mn3102 = static_cast<const Core::BbdClockDriver &>(loaded.Elements[1]->GetComponent());
    const auto &loaded_custom = static_cast<const Core::BbdClockDriver &>(loaded.Elements[2]->GetComponent());
    CHECK(std::string_view(loaded_default.GetModelName()) == "MN3101");
    CHECK(std::string_view(loaded_mn3102.GetModelName()) == "MN3102");
    CHECK(loaded_custom.IsCustom());
    CHECK(loaded_custom.GetParameters() == params);
}

TEST_CASE("BBD clock driver runs OP and TWO_PHASE_CLOCK transient on Nodalys", "[bbd_clock][simulator]") {
    const TestSupport::NodalysInUse nodalys;

    Core::Circuit circuit;
    Core::VoltageSource vdd;
    vdd.SetName("Vdd");
    vdd.SetValue(15.0);
    Core::VoltageSource vmod;
    vmod.SetName("Vmod");
    vmod.SetValue(0.0);
    Core::Capacitor c22;
    c22.SetName("C22");
    c22.SetValue(47e-12);
    Core::BbdClockDriver driver;
    driver.SetName("Uclk");
    Core::BbdClockDriverParameters params = driver.GetParameters();
    params.OutputMode = Core::BbdClockOutputMode::TWO_PHASE_CLOCK;
    params.OscDriveResistance = 200e3;
    driver.SetCustomParameters(params);
    Core::Ground gnd;

    circuit.Add(vdd, {3, 0});
    circuit.Add(vmod, {2, 0});
    circuit.Add(c22, {1, 0});
    circuit.Add(driver, {1, 2, 3, 0, 4, 5, 6});
    circuit.Add(gnd, {0});

    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(circuit);
    REQUIRE(op_run.Result.has_value());
    CHECK_THAT(op_run.Result->NodeVoltages[6], WithinAbs(14.0, 1e-4));
    CHECK_THAT(FindCurrent(*op_run.Result, "Uclk.VDD"), WithinRel(2.0e-3, 1e-3));

    const Core::TransientSettings settings{.StopTime = 120e-6, .TimeStep = 0.4e-6};
    const Core::TransientRun tr_run = Core::RunTransient(circuit, settings);
    REQUIRE(tr_run.Result.has_value());
    const std::vector<double> edges = FindRisingEdgeTimes(*tr_run.Result, 4, 7.5);
    CHECK(edges.size() >= 4);
}
