/**
 * @file    triode_tests.cpp
 * @brief   Integration tests for the vacuum tube triode part: models, validation, netlist, ngspice refusal,
 *          Nodalys OP/AC/transient/noise simulations, filament glow, ratings, and JSON persistence.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/circuit_netlist.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/triode.h"
#include "circuit/components/voltage_source.h"
#include "nodalys_in_use.h"
#include "overlays/tube_glow.h"
#include "schematic/element_factory.h"
#include "schematic/schematic_file.h"
#include "schematic_loading.h"
#include "simulation/simulation_backend.h"
#include "simulation/simulator.h"
#include "ui_elements/ui_triode.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

using Catch::Matchers::WithinAbs;

namespace {

constexpr int BPLUS_NODE = 1;
constexpr int PLATE_NODE = 2;
constexpr int GRID_NODE = 3;
constexpr int CATHODE_NODE = 4;
constexpr int SOURCE_NODE = 5;

/**
 * @struct  CommonCathodeStage
 * @brief   Self-biased 12AX7 common-cathode amplifier stage reused across OP, AC, noise and rating tests.
 */
struct CommonCathodeStage {
    Core::VoltageSource BPlus;
    Core::Resistor PlateLoad;
    Core::Resistor CathodeBias;
    Core::Capacitor CathodeBypass;
    Core::Resistor GridLeak;
    Core::VoltageSource Input;
    Core::Triode Tube;
    Core::Ground Reference;
    Core::Circuit Circuit;

    CommonCathodeStage() {
        BPlus.SetName("B1");
        BPlus.SetValue(250.0);
        PlateLoad.SetName("Rp");
        PlateLoad.SetValue(100e3);
        CathodeBias.SetName("Rk");
        CathodeBias.SetValue(1.5e3);
        CathodeBypass.SetName("Ck");
        CathodeBypass.SetValue(22e-6);
        GridLeak.SetName("Rg");
        GridLeak.SetValue(1e6);
        Input.SetName("Vin");
        Input.SetValue(0.0);
        Input.SetSourceType(Core::Source::SourceType::AC);
        Input.SetAC({.Amplitude = 0.0, .Frequency = 1e3, .Offset = 0.0, .Magnitude = 1.0});
        Tube.SetName("VT1");
        Circuit.Add(BPlus, {BPLUS_NODE, 0});
        Circuit.Add(PlateLoad, {BPLUS_NODE, PLATE_NODE});
        Circuit.Add(CathodeBias, {CATHODE_NODE, 0});
        Circuit.Add(CathodeBypass, {CATHODE_NODE, 0});
        Circuit.Add(GridLeak, {GRID_NODE, 0});
        Circuit.Add(Input, {GRID_NODE, 0});
        Circuit.Add(Tube, {PLATE_NODE, GRID_NODE, CATHODE_NODE});
        Circuit.Add(Reference, {0});
    }
};

double FindCurrent(const Core::OperatingPoint &result, const std::string_view name) {
    const auto it = std::ranges::find(result.Currents, name, &Core::ComponentCurrent::Name);
    REQUIRE(it != result.Currents.end());
    return it->Current;
}

const std::vector<double> &FindTrace(const Core::Transient &result, const std::string_view name) {
    const auto it = std::ranges::find(result.Currents, name, &Core::ComponentTrace::Name);
    REQUIRE(it != result.Currents.end());
    return it->Values;
}

bool HasWarning(const std::vector<std::string> &warnings, const std::string_view prefix) {
    return std::ranges::any_of(warnings, [&](const std::string &warning) { return warning.starts_with(prefix); });
}

} // namespace

TEST_CASE("Triode model catalog includes standard audio tubes and validates custom parameters", "[triode]") {
    Core::Triode tube;
    CHECK(tube.GetType() == Core::ComponentType::TRIODE);
    CHECK(Core::ParseComponentType("Triode") == Core::ComponentType::TRIODE);
    CHECK(std::string_view(tube.GetNamePrefix()) == "VT");
    REQUIRE(Core::GetTriodeModels().size() == 4);
    CHECK(std::string_view(tube.GetModelName()) == "12AX7");

    for (const char *name : {"12AX7", "12AU7", "12AT7", "6SN7"}) {
        const Core::TriodeModel *model = Core::FindTriodeModel(Core::ComponentType::TRIODE, name);
        REQUIRE(model != nullptr);
        CHECK(Core::Triode::IsValidParameters(model->Parameters));
    }
    CHECK(Core::FindTriodeModel(Core::ComponentType::TRIODE, "EL34") == nullptr);

    const Core::TriodeParameters valid = tube.GetParameters();
    Core::TriodeParameters bad_mu = valid;
    bad_mu.Mu = 0.0;
    Core::TriodeParameters bad_ex = valid;
    bad_ex.Exponent = 1.0;
    Core::TriodeParameters bad_rgi = valid;
    bad_rgi.GridResistance = -10.0;
    Core::TriodeParameters bad_cgp = valid;
    bad_cgp.GridPlateCapacitance = -1e-12;
    Core::TriodeParameters bad_power = valid;
    bad_power.MaxPlatePower = 0.0;
    for (const Core::TriodeParameters &candidate : {bad_mu, bad_ex, bad_rgi, bad_cgp, bad_power}) {
        CHECK_FALSE(Core::Triode::IsValidParameters(candidate));
    }
}

TEST_CASE("Triode probes, netlist subcircuit, and ngspice refusal behave as expected", "[triode]") {
    Core::Triode first;
    first.SetName("VT1");
    Core::Triode second;
    second.SetName("VT2");
    Core::Ground gnd;
    Core::Circuit circuit;
    circuit.Add(first, {1, 2, 0});
    circuit.Add(second, {3, 2, 0});
    circuit.Add(gnd, {0});

    const std::vector<Core::CurrentProbe> probes = Core::GetCurrentProbes(first);
    REQUIRE(probes.size() == 3);
    CHECK(std::string_view(probes[0].Label) == "P");
    CHECK(std::string_view(probes[1].Label) == "G");
    CHECK(std::string_view(probes[2].Label) == "K");

    const std::string netlist = circuit.ToSpiceNetlist();
    CHECK(netlist.find(".subckt imcsim_triode") != std::string::npos);
    CHECK(netlist.find("X-VT1 1 2 0 imcsim_triode") != std::string::npos);
    CHECK(netlist.find("X-VT2 3 2 0 imcsim_triode") != std::string::npos);
    CHECK(netlist.find(".subckt imcsim_triode") == netlist.rfind(".subckt imcsim_triode"));

    const Core::NgspiceBackend ngspice;
    const std::optional<std::string> refusal =
        Core::FindUnsupported(ngspice, {Core::ComponentType::TRIODE}, Core::AnalysisKind::OPERATING_POINT);
    REQUIRE(refusal.has_value());
    CHECK(refusal->find("Vacuum tube triodes are simulated natively by Nodalys") != std::string::npos);
    const TestSupport::NodalysInUse nodalys;
    CHECK_FALSE(
        Core::FindUnsupported(Core::GetBackend(), {Core::ComponentType::TRIODE}, Core::AnalysisKind::OPERATING_POINT)
            .has_value());
}

TEST_CASE("Triode 12AX7 common-cathode stage runs OP, AC, transient clipping, noise, and ratings on Nodalys",
          "[triode][simulator]") {
    const TestSupport::NodalysInUse guard;
    CommonCathodeStage stage;

    const Core::OperatingPointRun op_run = Core::RunOperatingPoint(stage.Circuit);
    REQUIRE(op_run.Result.has_value());
    const Core::OperatingPoint &op = *op_run.Result;
    CHECK(op.NodeVoltages[PLATE_NODE] > 120.0);
    CHECK(op.NodeVoltages[PLATE_NODE] < 190.0);
    CHECK(op.NodeVoltages[CATHODE_NODE] > 0.9);
    CHECK(op.NodeVoltages[CATHODE_NODE] < 2.2);
    CHECK_THAT(FindCurrent(op, "VT1.P") + FindCurrent(op, "VT1.G") + FindCurrent(op, "VT1.K"), WithinAbs(0.0, 1e-12));

    const Core::ACSweepSettings ac_settings{.StartFrequency = 100.0, .StopFrequency = 10e3, .PointsPerDecade = 5};
    const Core::ACSweepRun ac_run = Core::RunACSweep(stage.Circuit, ac_settings);
    REQUIRE(ac_run.Result.has_value());
    REQUIRE_FALSE(ac_run.Result->NodeMagnitudesDecibels[PLATE_NODE].empty());
    const double midband_db = ac_run.Result->NodeMagnitudesDecibels[PLATE_NODE][ac_run.Result->Frequencies.size() / 2];
    const double gain = std::pow(10.0, midband_db / 20.0);
    CHECK(gain > 45.0);
    CHECK(gain < 85.0);

    const Core::NoiseSettings noise_settings{.OutputNode = PLATE_NODE,
                                             .InputSource = "Vin",
                                             .StartFrequency = 100.0,
                                             .StopFrequency = 10e3,
                                             .PointsPerDecade = 5};
    const Core::NoiseRun noise_run = Core::RunNoise(stage.Circuit, noise_settings);
    REQUIRE(noise_run.Result.has_value());
    REQUIRE_FALSE(noise_run.Result->OutputDensities.empty());
    CHECK(noise_run.Result->OutputDensities.front() > 1e-10);

    // Overdrive stage with positive grid swing
    Core::VoltageSource bplus;
    bplus.SetName("B1");
    bplus.SetValue(250.0);
    Core::Resistor plate_load;
    plate_load.SetName("Rp");
    plate_load.SetValue(100e3);
    Core::Resistor grid_stopper;
    grid_stopper.SetName("Rg");
    grid_stopper.SetValue(68e3);
    Core::VoltageSource drive;
    drive.SetName("Vin");
    drive.SetValue(0.0);
    drive.SetSourceType(Core::Source::SourceType::AC);
    drive.SetAC({.Amplitude = 5.0, .Frequency = 1e3, .Offset = 0.0, .Magnitude = 0.0});
    Core::Triode tube;
    tube.SetName("VT1");
    Core::Ground gnd;
    Core::Circuit overdrive;
    overdrive.Add(bplus, {BPLUS_NODE, 0});
    overdrive.Add(plate_load, {BPLUS_NODE, PLATE_NODE});
    overdrive.Add(grid_stopper, {SOURCE_NODE, GRID_NODE});
    overdrive.Add(drive, {SOURCE_NODE, 0});
    overdrive.Add(tube, {PLATE_NODE, GRID_NODE, 0});
    overdrive.Add(gnd, {0});

    const Core::TransientSettings tran_settings{.StopTime = 1e-3, .TimeStep = 10e-6};
    const Core::TransientRun tran_run = Core::RunTransient(overdrive, tran_settings);
    REQUIRE(tran_run.Result.has_value());
    const std::vector<double> &grid_current = FindTrace(*tran_run.Result, "VT1.G");
    // 5 V sine through 68 kOhm stopper + 2 kOhm Rgi peaks near 71 uA
    CHECK(*std::ranges::max_element(grid_current) > 50e-6);
    CHECK(*std::ranges::max_element(grid_current) < 90e-6);

    // Tight rating limits trigger Va, Ia, and power warnings
    Core::TriodeParameters tight = stage.Tube.GetParameters();
    tight.MaxPlateVoltage = 50.0;
    tight.MaxPlateCurrent = 1e-4;
    tight.MaxPlatePower = 0.01;
    stage.Tube.SetCustomParameters(tight);
    const Core::OperatingPointRun rated_run = Core::RunOperatingPoint(stage.Circuit);
    REQUIRE(rated_run.Result.has_value());
    CHECK(HasWarning(rated_run.Result->Warnings, "VT1 (Custom) exceeds its Va rating"));
    CHECK(HasWarning(rated_run.Result->Warnings, "VT1 (Custom) exceeds its Ia rating"));
    CHECK(HasWarning(rated_run.Result->Warnings, "VT1 (Custom) exceeds its power rating"));
}

TEST_CASE("Triode filament glow helper and schematic JSON persistence work cleanly", "[triode][schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::TRIODE, {2, 4}, GUI::Rotation::R0));
    auto &catalog = static_cast<Core::Triode &>(elements.back()->GetComponent());
    catalog.SetName("VT1");
    catalog.SetModel(*Core::FindTriodeModel(Core::ComponentType::TRIODE, "12AU7"));

    elements.push_back(GUI::CreateElement(Core::ComponentType::TRIODE, {8, 4}, GUI::Rotation::R90));
    auto &custom = static_cast<Core::Triode &>(elements.back()->GetComponent());
    custom.SetName("VT2");
    Core::TriodeParameters figures = custom.GetParameters();
    figures.Mu = 45.0;
    figures.Exponent = 1.32;
    figures.Kg1 = 900.0;
    figures.GridPlateCapacitance = 2.5e-12;
    custom.SetCustomParameters(figures);

    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 2);

    const auto &catalog_copy = static_cast<const Core::Triode &>(loaded.Elements[0]->GetComponent());
    CHECK(std::string_view(catalog_copy.GetModelName()) == "12AU7");
    CHECK_FALSE(catalog_copy.IsCustom());

    const auto &custom_copy = static_cast<const Core::Triode &>(loaded.Elements[1]->GetComponent());
    CHECK(custom_copy.IsCustom());
    CHECK_THAT(custom_copy.GetParameters().Mu, WithinAbs(45.0, 1e-12));
    CHECK_THAT(custom_copy.GetParameters().Exponent, WithinAbs(1.32, 1e-12));
    CHECK_THAT(custom_copy.GetParameters().Kg1, WithinAbs(900.0, 1e-12));
    CHECK_THAT(custom_copy.GetParameters().GridPlateCapacitance, WithinAbs(2.5e-12, 1e-18));

    // Glow helper reports subtle base glow when biased, brighter at higher plate current, off when <= 0
    CHECK(GUI::TubeBrightness(0.0, 0.008) == 0.0f);
    CHECK(GUI::TubeBrightness(-1e-3, 0.008) == 0.0f);
    const float dim = GUI::TubeBrightness(1e-7, 0.008);
    const float mid = GUI::TubeBrightness(1.2e-3, 0.008);
    const float bright = GUI::TubeBrightness(8e-3, 0.008);
    CHECK(dim > 0.0f);
    CHECK(mid > dim);
    CHECK(bright == 1.0f);

    const std::vector<Core::ComponentCurrent> currents = {{"VT1.P", 5e-3}, {"VT2.P", 0.0}};
    const std::vector<GUI::TubeGlow> glows = GUI::ComputeTubeGlows(elements, currents);
    REQUIRE(glows.size() == 1);
    CHECK(glows[0].Center == GUI::GridPoint{2, 4});
    CHECK(glows[0].Brightness > 0.5f);
}
