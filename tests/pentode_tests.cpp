/**
 * @file    pentode_tests.cpp
 * @brief   Integration tests for the vacuum tube pentode part: models, datasheet points, validation, netlist,
 *          ngspice refusal, Nodalys OP/AC/transient/noise simulations, filament glow, ratings, and JSON persistence.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/circuit_netlist.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/ground.h"
#include "circuit/components/pentode.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "nodalys_in_use.h"
#include "overlays/tube_glow.h"
#include "schematic/element_factory.h"
#include "schematic/schematic_file.h"
#include "schematic_loading.h"
#include "simulation/simulation_backend.h"
#include "simulation/simulator.h"
#include "ui_elements/ui_pentode.h"
#include <algorithm>
#include <array>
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

constexpr int BPLUS_NODE = 1;
constexpr int PLATE_NODE = 2;
constexpr int GRID1_NODE = 3;
constexpr int SCREEN_NODE = 4;
constexpr int CATHODE_NODE = 5;
constexpr int SOURCE_NODE = 6;

/**
 * @struct  DatasheetPoint
 * @brief   Reference operating point used to verify each built-in pentode model.
 */
struct DatasheetPoint {
    const char *Name;
    double Va;
    double Vg2;
    double Vg1;
    double ExpectedIp;
    double ExpectedIg2;
};

/**
 * @struct  SingleEndedPentodeStage
 * @brief   Self-biased EL84 single-ended power pentode stage reused across OP, AC, noise and rating tests.
 */
struct SingleEndedPentodeStage {
    Core::VoltageSource BPlus;
    Core::Resistor PlateLoad;
    Core::Resistor ScreenStopper;
    Core::Resistor CathodeBias;
    Core::Capacitor CathodeBypass;
    Core::Resistor GridLeak;
    Core::VoltageSource Input;
    Core::Pentode Tube;
    Core::Ground Reference;
    Core::Circuit Circuit;

    SingleEndedPentodeStage() {
        BPlus.SetName("B1");
        BPlus.SetValue(250.0);
        PlateLoad.SetName("Rp");
        PlateLoad.SetValue(5000.0);
        ScreenStopper.SetName("Rg2");
        ScreenStopper.SetValue(1000.0);
        CathodeBias.SetName("Rk");
        CathodeBias.SetValue(150.0);
        CathodeBypass.SetName("Ck");
        CathodeBypass.SetValue(47e-6);
        GridLeak.SetName("Rg1");
        GridLeak.SetValue(470e3);
        Input.SetName("Vin");
        Input.SetValue(0.0);
        Input.SetSourceType(Core::Source::SourceType::AC);
        Input.SetAC({.Amplitude = 0.0, .Frequency = 1e3, .Offset = 0.0, .Magnitude = 1.0});
        Tube.SetName("VT1");
        Tube.SetModel(*Core::FindPentodeModel(Core::ComponentType::PENTODE, "EL84"));
        Circuit.Add(BPlus, {BPLUS_NODE, 0});
        Circuit.Add(PlateLoad, {BPLUS_NODE, PLATE_NODE});
        Circuit.Add(ScreenStopper, {BPLUS_NODE, SCREEN_NODE});
        Circuit.Add(CathodeBias, {CATHODE_NODE, 0});
        Circuit.Add(CathodeBypass, {CATHODE_NODE, 0});
        Circuit.Add(GridLeak, {GRID1_NODE, 0});
        Circuit.Add(Input, {GRID1_NODE, 0});
        Circuit.Add(Tube, {PLATE_NODE, GRID1_NODE, SCREEN_NODE, CATHODE_NODE});
        Circuit.Add(Reference, {0});
    }
};

double FindCurrent(const Core::OperatingPoint &result, const std::string_view name) {
    const auto it = std::ranges::find(result.Currents, name, &Core::ComponentCurrent::Name);
    REQUIRE(it != result.Currents.end());
    return it->Current;
}

/**
 * @struct  PentodeCurvePoint
 * @brief   One digitized plate-characteristic datasheet point (Va, Vg2, Vg1, Ia).
 */
struct PentodeCurvePoint {
    double Va;
    double Vg2;
    double Vg1;
    double ExpectedMilliAmps;
};

double MeasurePentodePlateMilliAmps(const char *model_name, const double va, const double vg2, const double vg1) {
    const Core::PentodeModel *model = Core::FindPentodeModel(Core::ComponentType::PENTODE, model_name);
    REQUIRE(model != nullptr);
    Core::VoltageSource vp;
    vp.SetName("Vp");
    vp.SetValue(va);
    Core::VoltageSource vg2_src;
    vg2_src.SetName("Vg2");
    vg2_src.SetValue(vg2);
    Core::VoltageSource vg1_src;
    vg1_src.SetName("Vg1");
    vg1_src.SetValue(vg1);
    Core::Pentode dut;
    dut.SetName("VT1");
    dut.SetModel(*model);
    Core::Ground gnd;
    Core::Circuit circuit;
    circuit.Add(vp, {1, 0});
    circuit.Add(vg1_src, {2, 0});
    circuit.Add(vg2_src, {3, 0});
    circuit.Add(dut, {1, 2, 3, 0});
    circuit.Add(gnd, {0});
    const Core::OperatingPointRun op = Core::RunOperatingPoint(circuit);
    REQUIRE(op.Result.has_value());
    return FindCurrent(*op.Result, "VT1.P") * 1e3;
}

} // namespace

TEST_CASE("Pentode model catalog hits datasheet points and validates custom parameters", "[pentode][simulator]") {
    Core::Pentode tube;
    CHECK(tube.GetType() == Core::ComponentType::PENTODE);
    CHECK(Core::ParseComponentType("Pentode") == Core::ComponentType::PENTODE);

    const std::array<DatasheetPoint, 4> datasheet = {{
        {"EL34", 250.0, 250.0, -12.2, 0.0947, 0.0150},
        {"6L6GC", 250.0, 250.0, -14.0, 0.072, 0.0050},
        {"EL84", 250.0, 250.0, -7.3, 0.048, 0.0055},
        {"6V6GT", 250.0, 250.0, -12.5, 0.045, 0.0045},
    }};
    REQUIRE(Core::GetPentodeModels().size() == datasheet.size());
    CHECK(Core::FindPentodeModel(Core::ComponentType::PENTODE, "12AX7") == nullptr);

    const TestSupport::NodalysInUse nodalys;
    for (const DatasheetPoint &pt : datasheet) {
        INFO(pt.Name);
        const Core::PentodeModel *model = Core::FindPentodeModel(Core::ComponentType::PENTODE, pt.Name);
        REQUIRE(model != nullptr);
        CHECK(Core::Pentode::IsValidParameters(model->Parameters));

        Core::VoltageSource vp;
        vp.SetName("Vp");
        vp.SetValue(pt.Va);
        Core::VoltageSource vg2;
        vg2.SetName("Vg2");
        vg2.SetValue(pt.Vg2);
        Core::VoltageSource vg1;
        vg1.SetName("Vg1");
        vg1.SetValue(pt.Vg1);
        Core::Pentode dut;
        dut.SetName("VT1");
        dut.SetModel(*model);
        Core::Ground gnd;
        Core::Circuit circuit;
        circuit.Add(vp, {1, 0});
        circuit.Add(vg1, {2, 0});
        circuit.Add(vg2, {3, 0});
        circuit.Add(dut, {1, 2, 3, 0});
        circuit.Add(gnd, {0});

        const Core::OperatingPointRun op = Core::RunOperatingPoint(circuit);
        REQUIRE(op.Result.has_value());
        CHECK_THAT(FindCurrent(*op.Result, "VT1.P"), WithinRel(pt.ExpectedIp, 0.01));
        CHECK_THAT(FindCurrent(*op.Result, "VT1.G2"), WithinRel(pt.ExpectedIg2, 0.01));
    }

    const Core::PentodeParameters valid = tube.GetParameters();
    Core::PentodeParameters bad_kg2 = valid;
    bad_kg2.Kg2 = 0.0;
    Core::PentodeParameters bad_ex = valid;
    bad_ex.Exponent = 1.0;
    Core::PentodeParameters bad_cg2k = valid;
    bad_cg2k.ScreenGridCathodeCapacitance = -1e-12;
    Core::PentodeParameters bad_vg2 = valid;
    bad_vg2.MaxScreenVoltage = 0.0;
    Core::PentodeParameters bad_pg2 = valid;
    bad_pg2.MaxScreenPower = -1.0;
    for (const Core::PentodeParameters &candidate : {bad_kg2, bad_ex, bad_cg2k, bad_vg2, bad_pg2}) {
        CHECK_FALSE(Core::Pentode::IsValidParameters(candidate));
    }
}

TEST_CASE("Pentode probes, netlist subcircuit, and ngspice refusal behave as expected", "[pentode]") {
    Core::Pentode first;
    first.SetName("VT1");
    Core::Pentode second;
    second.SetName("VT2");
    Core::Ground gnd;
    Core::Circuit circuit;
    circuit.Add(first, {1, 2, 3, 0});
    circuit.Add(second, {4, 2, 3, 0});
    circuit.Add(gnd, {0});

    CHECK(Core::GetCurrentNames(first) == std::vector<std::string>{"VT1.P", "VT1.G1", "VT1.G2", "VT1.K"});
    CHECK(Core::GetCurrentTerminals(first) == std::vector<std::size_t>{0, 1, 2, 3});

    const std::string netlist = circuit.ToSpiceNetlist();
    CHECK(netlist.find(".subckt imcsim_pentode") != std::string::npos);
    CHECK(netlist.find("X-VT1 1 2 3 0 imcsim_pentode") != std::string::npos);
    CHECK(netlist.find("X-VT2 4 2 3 0 imcsim_pentode") != std::string::npos);
    CHECK(netlist.find(".subckt imcsim_pentode") == netlist.rfind(".subckt imcsim_pentode"));

    const Core::NgspiceBackend ngspice;
    const std::optional<std::string> refusal =
        Core::FindUnsupported(ngspice, {Core::ComponentType::PENTODE}, Core::AnalysisKind::OPERATING_POINT);
    REQUIRE(refusal.has_value());
    CHECK(refusal->find("Vacuum tube pentodes are simulated natively by Nodalys") != std::string::npos);

    const TestSupport::NodalysInUse nodalys;
    CHECK_FALSE(
        Core::FindUnsupported(Core::GetBackend(), {Core::ComponentType::PENTODE}, Core::AnalysisKind::OPERATING_POINT)
            .has_value());
}

TEST_CASE("Pentode EL84 stage runs OP, AC, transient, noise, and rating checks on Nodalys", "[pentode][simulator]") {
    const TestSupport::NodalysInUse nodalys;
    SingleEndedPentodeStage stage;

    const Core::OperatingPointRun op = Core::RunOperatingPoint(stage.Circuit);
    REQUIRE(op.Result.has_value());
    const double ip = FindCurrent(*op.Result, "VT1.P");
    const double ig1 = FindCurrent(*op.Result, "VT1.G1");
    const double ig2 = FindCurrent(*op.Result, "VT1.G2");
    const double ik = FindCurrent(*op.Result, "VT1.K");
    CHECK(ip > 0.020);
    CHECK(ip < 0.050);
    CHECK(ig2 > 0.002);
    CHECK(ig2 < 0.010);
    CHECK_THAT(ip + ig1 + ig2 + ik, WithinAbs(0.0, 1e-10));
    CHECK(op.Result->Warnings.empty());

    const Core::ACSweepRun ac =
        Core::RunACSweep(stage.Circuit, {.StartFrequency = 100.0, .StopFrequency = 20e3, .PointsPerDecade = 10});
    REQUIRE(ac.Result.has_value());
    const std::size_t mid = ac.Result->Frequencies.size() / 2;
    const double gain = std::pow(10.0, ac.Result->NodeMagnitudesDecibels[PLATE_NODE][mid] / 20.0);
    CHECK(gain > 15.0);

    const Core::NoiseRun noise = Core::RunNoise(stage.Circuit,
                                                {.OutputNode = PLATE_NODE,
                                                 .InputSource = "Vin",
                                                 .StartFrequency = 100.0,
                                                 .StopFrequency = 10e3,
                                                 .PointsPerDecade = 5});
    REQUIRE(noise.Result.has_value());
    REQUIRE_FALSE(noise.Result->OutputDensities.empty());
    CHECK(noise.Result->OutputDensities.front() > 1e-10);

    // Transient with large drive across a coupling capacitor swings cleanly toward saturation and cutoff
    Core::Circuit tran_circuit;
    Core::VoltageSource drive;
    drive.SetName("Vdrv");
    drive.SetSourceType(Core::Source::SourceType::AC);
    drive.SetAC({.Amplitude = 10.0, .Frequency = 1e3, .Offset = 0.0, .Magnitude = 1.0});
    Core::Capacitor cin;
    cin.SetName("Cin");
    cin.SetValue(47e-9);
    tran_circuit.Add(stage.BPlus, {BPLUS_NODE, 0});
    tran_circuit.Add(stage.PlateLoad, {BPLUS_NODE, PLATE_NODE});
    tran_circuit.Add(stage.ScreenStopper, {BPLUS_NODE, SCREEN_NODE});
    tran_circuit.Add(stage.CathodeBias, {CATHODE_NODE, 0});
    tran_circuit.Add(stage.CathodeBypass, {CATHODE_NODE, 0});
    tran_circuit.Add(stage.GridLeak, {GRID1_NODE, 0});
    tran_circuit.Add(drive, {SOURCE_NODE, 0});
    tran_circuit.Add(cin, {SOURCE_NODE, GRID1_NODE});
    tran_circuit.Add(stage.Tube, {PLATE_NODE, GRID1_NODE, SCREEN_NODE, CATHODE_NODE});
    tran_circuit.Add(stage.Reference, {0});

    const Core::TransientRun tran = Core::RunTransient(tran_circuit, {.StopTime = 4e-3, .TimeStep = 20e-6});
    REQUIRE(tran.Result.has_value());
    const auto &plate_wave = tran.Result->NodeVoltages[PLATE_NODE];
    const auto [min_it, max_it] = std::ranges::minmax_element(plate_wave);
    CHECK(*max_it - *min_it > 100.0);

    // Tight ratings trigger warnings for Va, Vg2, Ia, Pa and Pg2
    Core::PentodeParameters tight = stage.Tube.GetParameters();
    tight.MaxPlateVoltage = 10.0;
    tight.MaxScreenVoltage = 10.0;
    tight.MaxPlateCurrent = 0.005;
    tight.MaxPlatePower = 0.1;
    tight.MaxScreenPower = 0.05;
    stage.Tube.SetCustomParameters(tight);
    const Core::OperatingPointRun warned = Core::RunOperatingPoint(stage.Circuit);
    REQUIRE(warned.Result.has_value());
    CHECK(warned.Result->Warnings.size() == 5);
}

TEST_CASE("Pentode filament glow helper and schematic JSON persistence work cleanly", "[pentode][schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::PENTODE, {2, 4}, GUI::Rotation::R0));
    auto &catalog = static_cast<Core::Pentode &>(elements.back()->GetComponent());
    catalog.SetName("VT1");
    catalog.SetModel(*Core::FindPentodeModel(Core::ComponentType::PENTODE, "6L6GC"));

    elements.push_back(GUI::CreateElement(Core::ComponentType::PENTODE, {10, 4}, GUI::Rotation::R90));
    auto &custom = static_cast<Core::Pentode &>(elements.back()->GetComponent());
    custom.SetName("VT2");
    Core::PentodeParameters figures = custom.GetParameters();
    figures.Kg1 = 750.0;
    figures.Kg2 = 3500.0;
    figures.MaxScreenPower = 6.0;
    custom.SetCustomParameters(figures);

    const std::vector<Core::ComponentCurrent> currents = {
        {.Name = "VT1.P", .Current = 0.072},
        {.Name = "VT2.P", .Current = 0.0},
    };
    const std::vector<GUI::TubeGlow> glows = GUI::ComputeTubeGlows(elements, currents);
    REQUIRE(glows.size() == 1);
    CHECK(glows[0].Center == GUI::GridPoint{2, 4});
    CHECK(glows[0].Brightness > 0.5f);

    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    const auto loaded_result = GUI::LoadSchematic(saved);
    REQUIRE(loaded_result.has_value());
    const GUI::LoadedSchematic &loaded = *loaded_result;
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 2);

    const auto &catalog_copy = static_cast<const Core::Pentode &>(loaded.Elements[0]->GetComponent());
    CHECK_FALSE(catalog_copy.IsCustom());
    CHECK(std::string_view(catalog_copy.GetModelName()) == "6L6GC");

    const auto &custom_copy = static_cast<const Core::Pentode &>(loaded.Elements[1]->GetComponent());
    CHECK(custom_copy.IsCustom());
    CHECK_THAT(custom_copy.GetParameters().Kg1, WithinAbs(750.0, 1e-9));
    CHECK_THAT(custom_copy.GetParameters().Kg2, WithinAbs(3500.0, 1e-9));
    CHECK_THAT(custom_copy.GetParameters().MaxScreenPower, WithinAbs(6.0, 1e-9));
}

TEST_CASE("Pentode models track digitized Philips EL34 and GE 6L6GC datasheet curves", "[pentode][simulator]") {
    const TestSupport::NodalysInUse nodalys;

    // Digitized Philips 1958 EL34 (Vg2 = 250 V) plate curves across Va = 50..250 V, Vg1 = 0..-25 V
    constexpr auto EL34_CURVES = std::to_array<PentodeCurvePoint>({
        {50.0, 250.0, 0.0, 213.9},    {100.0, 250.0, 0.0, 250.2},   {200.0, 250.0, 0.0, 269.7},
        {250.0, 250.0, 0.0, 274.1},   {50.0, 250.0, -5.0, 143.5},   {100.0, 250.0, -5.0, 174.4},
        {200.0, 250.0, -5.0, 195.3},  {250.0, 250.0, -5.0, 199.2},  {50.0, 250.0, -10.0, 81.9},
        {100.0, 250.0, -10.0, 106.1}, {200.0, 250.0, -10.0, 123.5}, {250.0, 250.0, -10.0, 126.6},
        {50.0, 250.0, -15.0, 37.5},   {100.0, 250.0, -15.0, 55.8},  {200.0, 250.0, -15.0, 65.3},
        {250.0, 250.0, -15.0, 68.3},  {100.0, 250.0, -20.0, 21.5},  {200.0, 250.0, -20.0, 28.2},
        {250.0, 250.0, -20.0, 28.8},  {100.0, 250.0, -25.0, 8.1},   {200.0, 250.0, -25.0, 10.4},
        {250.0, 250.0, -25.0, 10.5},
    });
    for (const PentodeCurvePoint &point : EL34_CURVES) {
        CAPTURE(point.Va, point.Vg2, point.Vg1, point.ExpectedMilliAmps);
        const double simulated_ma = MeasurePentodePlateMilliAmps("EL34", point.Va, point.Vg2, point.Vg1);
        const double rel_tol = point.Va <= 50.0 ? 0.15 : 0.12;
        CHECK_THAT(simulated_ma, WithinRel(point.ExpectedMilliAmps, rel_tol));
    }

    // Digitized GE 6L6GC (Vg2 = 400 V) curves verify extrapolation across screen voltage
    constexpr auto L6_400V_CURVES = std::to_array<PentodeCurvePoint>({
        {100.0, 400.0, -12.0, 202.4},
        {250.0, 400.0, -12.0, 219.9},
        {400.0, 400.0, -12.0, 229.0},
        {250.0, 400.0, -20.0, 147.6},
        {400.0, 400.0, -20.0, 156.1},
        {250.0, 400.0, -30.0, 82.7},
        {400.0, 400.0, -30.0, 89.4},
        {250.0, 400.0, -40.0, 38.0},
        {400.0, 400.0, -40.0, 43.4},
    });
    for (const PentodeCurvePoint &point : L6_400V_CURVES) {
        CAPTURE(point.Va, point.Vg2, point.Vg1, point.ExpectedMilliAmps);
        const double simulated_ma = MeasurePentodePlateMilliAmps("6L6GC", point.Va, point.Vg2, point.Vg1);
        CHECK_THAT(simulated_ma, WithinRel(point.ExpectedMilliAmps, 0.15));
    }
}
