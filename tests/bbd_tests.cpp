/**
 * @file    bbd_tests.cpp
 * @brief   Integration tests for the bucket-brigade delay line (BBD) part: model catalog, parameter validation,
 *          parameter conversion, JSON round-trip, netlist subcircuit, UI symbol, ngspice refusal, and end-to-end
 *          Nodalys OP, transient delay, and AC comb-filter simulations.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/parameter_conversion.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/circuit_netlist.h"
#include "circuit/components/bbd.h"
#include "circuit/components/ground.h"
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
#include "ui_elements/ui_bbd.h"
#include "windows/part_editor.h"
#include <algorithm>
#include <array>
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

constexpr int VDD_NODE = 1;
constexpr int CTRL_NODE = 2;
constexpr int IN_NODE = 3;
constexpr int OUT1_NODE = 4;
constexpr int OUT2_NODE = 5;
constexpr int SUM_NODE = 6;

double FindCurrent(const Core::OperatingPoint &result, const std::string_view name) {
    const auto it = std::ranges::find(result.Currents, name, &Core::ComponentCurrent::Name);
    REQUIRE(it != result.Currents.end());
    return it->Current;
}

double SampleAt(const Core::Transient &result, const int node, const double target_time) {
    const std::vector<double> &times = result.Times;
    const std::vector<double> &values = result.NodeVoltages[static_cast<std::size_t>(node)];
    const auto upper = std::lower_bound(times.begin(), times.end(), target_time);
    if (upper == times.begin()) {
        return values.front();
    }
    if (upper == times.end()) {
        return values.back();
    }
    const auto idx = static_cast<std::size_t>(upper - times.begin());
    const double t0 = times[idx - 1];
    const double t1 = times[idx];
    const double alpha = (t1 > t0) ? (target_time - t0) / (t1 - t0) : 0.0;
    return values[idx - 1] + alpha * (values[idx] - values[idx - 1]);
}

double FindCrossingTime(const Core::Transient &result,
                        const int node,
                        const double threshold,
                        const double t_min,
                        const double t_max) {
    const std::vector<double> &times = result.Times;
    const std::vector<double> &values = result.NodeVoltages[static_cast<std::size_t>(node)];
    for (std::size_t i = 1; i < times.size(); ++i) {
        if (times[i] < t_min || times[i - 1] > t_max) {
            continue;
        }
        if (values[i - 1] < threshold && values[i] >= threshold) {
            const double alpha = (threshold - values[i - 1]) / (values[i] - values[i - 1]);
            return times[i - 1] + alpha * (times[i] - times[i - 1]);
        }
    }
    return std::numeric_limits<double>::quiet_NaN();
}

std::size_t FindClosestFrequencyIndex(const Core::ACSweep &result, const double target_hz) {
    std::size_t best_index = 0;
    double best_error = std::fabs(result.Frequencies[0] - target_hz);
    for (std::size_t i = 1; i < result.Frequencies.size(); ++i) {
        const double error = std::fabs(result.Frequencies[i] - target_hz);
        if (error < best_error) {
            best_error = error;
            best_index = i;
        }
    }
    return best_index;
}

} // namespace

TEST_CASE("BBD model catalog includes seven built-in chips and validates custom parameters", "[bbd][component]") {
    Core::Bbd bbd;
    CHECK(bbd.GetType() == Core::ComponentType::BBD);
    CHECK(Core::IsBbd(Core::ComponentType::BBD));
    CHECK_FALSE(Core::IsBbd(Core::ComponentType::OP_AMP));
    CHECK(Core::ParseComponentType("BBD") == Core::ComponentType::BBD);
    CHECK(std::string_view(bbd.GetNamePrefix()) == "U");
    CHECK(std::string_view(bbd.GetModelName()) == "MN3007");
    CHECK_FALSE(bbd.IsCustom());

    const std::span<const Core::BbdModel> models = Core::GetBbdModels();
    REQUIRE(models.size() == 7);
    const std::array<const char *, 7> expected_names = {
        "MN3007",
        "MN3207",
        "MN3005",
        "MN3205",
        "MN3008",
        "MN3208",
        "SAD1024",
    };
    for (std::size_t i = 0; i < expected_names.size(); ++i) {
        CHECK(std::string_view(models[i].Name) == expected_names[i]);
        const Core::BbdModel *found = Core::FindBbdModel(Core::ComponentType::BBD, expected_names[i]);
        REQUIRE(found != nullptr);
        CHECK(Core::Bbd::IsValidParameters(found->Parameters));
    }
    CHECK(Core::FindBbdModel(Core::ComponentType::BBD, "UNKNOWN") == nullptr);
    CHECK(Core::FindBbdModel(Core::ComponentType::TRIODE, "MN3007") == nullptr);

    // Spot-check datasheet stage counts and clock ranges
    CHECK(Core::FindBbdModel(Core::ComponentType::BBD, "MN3007")->Parameters.StageCount == 1024);
    CHECK(Core::FindBbdModel(Core::ComponentType::BBD, "MN3005")->Parameters.StageCount == 4096);
    CHECK(Core::FindBbdModel(Core::ComponentType::BBD, "MN3008")->Parameters.StageCount == 2048);
    CHECK(Core::FindBbdModel(Core::ComponentType::BBD, "SAD1024")->Parameters.StageCount == 512);
    CHECK_THAT(Core::FindBbdModel(Core::ComponentType::BBD, "SAD1024")->Parameters.MaxClockHz, WithinAbs(200e3, 1e-6));

    // Reject invalid custom parameters
    const Core::BbdParameters valid = bbd.GetParameters();
    CHECK(Core::Bbd::IsValidParameters(valid));

    Core::BbdParameters bad_stages = valid;
    bad_stages.StageCount = 0;
    Core::BbdParameters bad_clock_order = valid;
    bad_clock_order.MaxClockHz = 5e3;
    Core::BbdParameters bad_ctrl_range = valid;
    bad_ctrl_range.ControlMaxVoltage = bad_ctrl_range.ControlMinVoltage;
    Core::BbdParameters bad_hyst = valid;
    bad_hyst.ClockHysteresisVoltage = -0.1;
    Core::BbdParameters bad_cte = valid;
    bad_cte.ChargeTransferLoss = 1.0;
    Core::BbdParameters bad_headroom = valid;
    bad_headroom.HeadroomRatio = 0.0;
    Core::BbdParameters bad_rin = valid;
    bad_rin.InputResistance = -10.0;
    Core::BbdParameters bad_rout = valid;
    bad_rout.OutputResistance = 0.0;
    Core::BbdParameters bad_noise = valid;
    bad_noise.NoiseDensityVPerSqrtHz = -1e-9;
    Core::BbdParameters bad_nan = valid;
    bad_nan.DcGain = std::numeric_limits<double>::quiet_NaN();

    for (const Core::BbdParameters &candidate : {bad_stages,
                                                 bad_clock_order,
                                                 bad_ctrl_range,
                                                 bad_hyst,
                                                 bad_cte,
                                                 bad_headroom,
                                                 bad_rin,
                                                 bad_rout,
                                                 bad_noise,
                                                 bad_nan}) {
        CHECK_FALSE(Core::Bbd::IsValidParameters(candidate));
    }

    // Conversion to Nodalys preserves every field
    Core::BbdParameters custom = valid;
    custom.StageCount = 256;
    custom.ClockMode = Core::BbdClockMode::EXTERNAL_CLOCK;
    custom.ClockThresholdVoltage = 1.65;
    custom.ClockHysteresisVoltage = 0.35;
    custom.ChargeTransferLoss = 2e-4;
    custom.NoiseDensityVPerSqrtHz = 90e-9;
    const Nodalys::BbdParameters converted = Core::ToNodalysBbdParameters(custom);
    CHECK(converted.StageCount == 256);
    CHECK(converted.ClockMode == Nodalys::BbdClockMode::EXTERNAL_CLOCK);
    CHECK_THAT(converted.ClockThresholdVoltage, WithinAbs(1.65, 1e-12));
    CHECK_THAT(converted.ClockHysteresisVoltage, WithinAbs(0.35, 1e-12));
    CHECK_THAT(converted.ChargeTransferLoss, WithinAbs(2e-4, 1e-12));
    CHECK_THAT(converted.NoiseDensityVPerSqrtHz, WithinAbs(90e-9, 1e-15));
    CHECK(Core::ParseBbdClockMode("internal_vco") == Core::BbdClockMode::INTERNAL_VCO);
    CHECK(Core::ParseBbdClockMode("external_clock") == Core::BbdClockMode::EXTERNAL_CLOCK);
    CHECK_FALSE(Core::ParseBbdClockMode("invalid").has_value());
}

TEST_CASE("BBD netlist subcircuit, probes, BOM, and ngspice refusal behave as expected", "[bbd]") {
    Core::Bbd first;
    first.SetName("U1");
    Core::Bbd second;
    second.SetName("U2");
    Core::BbdParameters ext = second.GetParameters();
    ext.ClockMode = Core::BbdClockMode::EXTERNAL_CLOCK;
    second.SetCustomParameters(ext);
    Core::Ground gnd;

    Core::Circuit circuit;
    circuit.Add(first, {IN_NODE, CTRL_NODE, VDD_NODE, 0, OUT1_NODE, OUT2_NODE});
    circuit.Add(second, {IN_NODE, CTRL_NODE, VDD_NODE, 0, OUT1_NODE, OUT2_NODE});
    circuit.Add(gnd, {0});

    const std::vector<Core::CurrentProbe> probes = Core::GetCurrentProbes(first);
    REQUIRE(probes.size() == 6);
    CHECK(std::string_view(probes[0].Label) == "IN");
    CHECK(std::string_view(probes[1].Label) == "CTRL");
    CHECK(std::string_view(probes[2].Label) == "VDD");
    CHECK(std::string_view(probes[3].Label) == "GND");
    CHECK(std::string_view(probes[4].Label) == "OUT1");
    CHECK(std::string_view(probes[5].Label) == "OUT2");

    CHECK(Core::GetElementNames(first) == std::vector<std::string>{"X-U1"});

    const std::string netlist = circuit.ToSpiceNetlist();
    CHECK(netlist.find(".subckt imcsim_bbd") != std::string::npos);
    CHECK(netlist.find("X-U1 3 2 1 0 4 5 imcsim_bbd") != std::string::npos);
    CHECK(netlist.find("MODE=internal_vco") != std::string::npos);
    CHECK(netlist.find("X-U2 3 2 1 0 4 5 imcsim_bbd") != std::string::npos);
    CHECK(netlist.find("MODE=external_clock") != std::string::npos);
    CHECK(netlist.find(".subckt imcsim_bbd") == netlist.rfind(".subckt imcsim_bbd"));

    const Core::NgspiceBackend ngspice;
    const std::optional<std::string> refusal =
        Core::FindUnsupported(ngspice, {Core::ComponentType::BBD}, Core::AnalysisKind::OPERATING_POINT);
    REQUIRE(refusal.has_value());
    CHECK(refusal->find("Bucket-brigade delay lines are simulated natively by Nodalys") != std::string::npos);

    const TestSupport::NodalysInUse nodalys;
    CHECK_FALSE(
        Core::FindUnsupported(Core::GetBackend(), {Core::ComponentType::BBD}, Core::AnalysisKind::OPERATING_POINT)
            .has_value());

    // BOM groups BBDs by model
    GUI::Schematic schematic;
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::BBD, {0, 0}, GUI::Rotation::R0));
    schematic.GetElement(0).GetComponent().SetName("U1");
    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].ValueOrModel == "MN3007");
}

TEST_CASE("UIBbd exposes six terminals, updates control pin label for clock mode, and clones cleanly", "[bbd]") {
    auto element = GUI::CreateElement(Core::ComponentType::BBD, {4, 6}, GUI::Rotation::R0);
    auto *bbd_ui = dynamic_cast<GUI::UIBbd *>(element.get());
    REQUIRE(bbd_ui != nullptr);
    CHECK(bbd_ui->GetTerminals().size() == 6);
    CHECK(std::string_view(bbd_ui->GetControlPinLabel()) == "CV");

    auto &bbd = static_cast<Core::Bbd &>(bbd_ui->GetComponent());
    bbd.SetName("U1");
    Core::BbdParameters params = bbd.GetParameters();
    params.ClockMode = Core::BbdClockMode::EXTERNAL_CLOCK;
    params.StageCount = 512;
    bbd.SetCustomParameters(params);
    CHECK(std::string_view(bbd_ui->GetControlPinLabel()) == "CLK");

    // Cloning preserves custom state, mode, and stage count
    std::unique_ptr<Core::Component> cloned_comp = bbd.Clone();
    const auto *cloned_bbd = dynamic_cast<const Core::Bbd *>(cloned_comp.get());
    REQUIRE(cloned_bbd != nullptr);
    CHECK(cloned_bbd->IsCustom());
    CHECK(cloned_bbd->GetParameters() == params);

    // Headless render exercises DrawTerminals, DrawSymbol, DrawLabels, and PartEditor
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::Preferences preferences;
    GUI::PartEditor editor(schematic, preferences);
    schematic.AddElement(std::move(element));
    schematic.SelectElement(0);
    ImGui::NewFrame();
    ImGui::SetNextWindowSize({600.0f, 800.0f}, ImGuiCond_Always);
    if (ImGui::Begin("BbdEditorTest")) {
        editor.Draw();
    }
    ImGui::End();
    ImGui::Render();
    gui.FinishFrame();
}

TEST_CASE("BBD schematic JSON persistence round-trips built-in models, custom params, and clock modes",
          "[bbd][schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;

    elements.push_back(GUI::CreateElement(Core::ComponentType::BBD, {0, 0}, GUI::Rotation::R0));
    auto &catalog = static_cast<Core::Bbd &>(elements.back()->GetComponent());
    catalog.SetName("U1");
    catalog.SetModel(*Core::FindBbdModel(Core::ComponentType::BBD, "MN3005"));

    elements.push_back(GUI::CreateElement(Core::ComponentType::BBD, {10, 0}, GUI::Rotation::R90));
    auto &custom_ext = static_cast<Core::Bbd &>(elements.back()->GetComponent());
    custom_ext.SetName("U2");
    Core::BbdParameters ext_params = custom_ext.GetParameters();
    ext_params.StageCount = 256;
    ext_params.ClockMode = Core::BbdClockMode::EXTERNAL_CLOCK;
    ext_params.MinClockHz = 8e3;
    ext_params.MaxClockHz = 120e3;
    ext_params.ClockThresholdVoltage = 1.8;
    ext_params.ClockHysteresisVoltage = 0.3;
    ext_params.ChargeTransferLoss = 2.5e-4;
    ext_params.BiasRatio = 0.48;
    ext_params.HeadroomRatio = 0.28;
    ext_params.SupplyCurrent = 9e-3;
    custom_ext.SetCustomParameters(ext_params);

    elements.push_back(GUI::CreateElement(Core::ComponentType::BBD, {20, 0}, GUI::Rotation::R0));
    auto &custom_vco = static_cast<Core::Bbd &>(elements.back()->GetComponent());
    custom_vco.SetName("U3");
    Core::BbdParameters vco_params = custom_vco.GetParameters();
    vco_params.StageCount = 512;
    vco_params.ClockMode = Core::BbdClockMode::INTERNAL_VCO;
    vco_params.DcGain = 0.92;
    custom_vco.SetCustomParameters(vco_params);

    const std::string json = GUI::SaveSchematic(elements, {}, {}, {});
    const GUI::LoadedSchematic loaded = LoadOrFail(json);
    CHECK(loaded.Warnings.empty());
    REQUIRE(loaded.Elements.size() == 3);

    const auto &catalog_copy = static_cast<const Core::Bbd &>(loaded.Elements[0]->GetComponent());
    CHECK_FALSE(catalog_copy.IsCustom());
    CHECK(std::string_view(catalog_copy.GetModelName()) == "MN3005");
    CHECK(catalog_copy.GetParameters().StageCount == 4096);

    const auto &ext_copy = static_cast<const Core::Bbd &>(loaded.Elements[1]->GetComponent());
    CHECK(ext_copy.IsCustom());
    CHECK(ext_copy.GetParameters() == ext_params);

    const auto &vco_copy = static_cast<const Core::Bbd &>(loaded.Elements[2]->GetComponent());
    CHECK(vco_copy.IsCustom());
    CHECK(vco_copy.GetParameters() == vco_params);

    // Reject invalid clock mode and non-positive stage count
    std::string bad_mode_json = json;
    const std::size_t mode_pos = bad_mode_json.find("external_clock");
    REQUIRE(mode_pos != std::string::npos);
    bad_mode_json.replace(mode_pos, std::string_view("external_clock").size(), "bogus_mode");
    const std::expected<GUI::LoadedSchematic, std::string> bad_mode = GUI::LoadSchematic(bad_mode_json);
    CHECK((!bad_mode.has_value() || !bad_mode->Warnings.empty() || bad_mode->Elements.size() < 3));

    std::string bad_stages_json = json;
    const std::size_t stages_pos = bad_stages_json.find("256");
    REQUIRE(stages_pos != std::string::npos);
    bad_stages_json.replace(stages_pos, std::string_view("256").size(), "0");
    const std::expected<GUI::LoadedSchematic, std::string> bad_stages = GUI::LoadSchematic(bad_stages_json);
    CHECK((!bad_stages.has_value() || !bad_stages->Warnings.empty() || bad_stages->Elements.size() < 3));
}

TEST_CASE("BBD runs OP bias, transient propagation delay, and AC comb-filter notch on Nodalys", "[bbd][simulator]") {
    const TestSupport::NodalysInUse guard;

    Core::VoltageSource vdd;
    vdd.SetName("VDD1");
    vdd.SetValue(15.0);

    // CTRL = 2.5 V sits halfway between 0 V and 5 V -> f_clk = 55 kHz for MinClockHz = 10 kHz, MaxClockHz = 100 kHz
    Core::VoltageSource ctrl;
    ctrl.SetName("Vctrl");
    ctrl.SetValue(2.5);

    Core::Bbd bbd;
    bbd.SetName("U1");
    Core::BbdParameters params = bbd.GetParameters();
    params.StageCount = 64;
    params.MinClockHz = 10e3;
    params.MaxClockHz = 100e3;
    params.ControlMinVoltage = 0.0;
    params.ControlMaxVoltage = 5.0;
    params.ChargeTransferLoss = 0.0;
    params.DcGain = 1.0;
    params.BiasRatio = 0.45;
    params.HeadroomRatio = 0.30;
    params.ClockFeedthroughVolts = 0.0;
    params.NoiseDensityVPerSqrtHz = 0.0;
    bbd.SetCustomParameters(params);

    const double v_bias = params.BiasRatio * 15.0;
    const double f_clk = 55e3;
    const double nominal_delay = static_cast<double>(params.StageCount) / (2.0 * f_clk);

    Core::Ground gnd;

    SECTION("DC operating point matches bias ratio and quiescent supply current") {
        Core::VoltageSource vin;
        vin.SetName("Vin");
        vin.SetValue(v_bias);

        Core::Circuit circuit;
        circuit.Add(vdd, {VDD_NODE, 0});
        circuit.Add(ctrl, {CTRL_NODE, 0});
        circuit.Add(vin, {IN_NODE, 0});
        circuit.Add(bbd, {IN_NODE, CTRL_NODE, VDD_NODE, 0, OUT1_NODE, OUT2_NODE});
        circuit.Add(gnd, {0});

        const Core::OperatingPointRun op_run = Core::RunOperatingPoint(circuit);
        REQUIRE(op_run.Result.has_value());
        CHECK_THAT(op_run.Result->NodeVoltages[OUT1_NODE], WithinAbs(v_bias, 1e-3));
        CHECK_THAT(op_run.Result->NodeVoltages[OUT2_NODE], WithinAbs(v_bias, 1e-3));
        CHECK_THAT(FindCurrent(op_run.Result.value(), "U1.VDD"), WithinAbs(params.SupplyCurrent, 1e-5));
    }

    SECTION("Transient delays a step edge by N / (2 * f_clk)") {
        Core::VoltageSource vin;
        vin.SetName("Vin");
        vin.SetSourceType(Core::Source::SourceType::PULSE);
        vin.SetPulse({.Low = v_bias,
                      .High = v_bias + 0.5,
                      .Delay = 0.2e-3,
                      .RiseTime = 10e-6,
                      .FallTime = 10e-6,
                      .Width = 2.0e-3,
                      .Period = 10.0e-3});

        Core::Circuit circuit;
        circuit.Add(vdd, {VDD_NODE, 0});
        circuit.Add(ctrl, {CTRL_NODE, 0});
        circuit.Add(vin, {IN_NODE, 0});
        circuit.Add(bbd, {IN_NODE, CTRL_NODE, VDD_NODE, 0, OUT1_NODE, OUT2_NODE});
        circuit.Add(gnd, {0});

        const Core::TransientSettings tran_settings{.StopTime = 1.6e-3, .TimeStep = 5e-6};
        const Core::TransientRun tran_run = Core::RunTransient(circuit, tran_settings);
        REQUIRE(tran_run.Result.has_value());

        const double t_in = FindCrossingTime(*tran_run.Result, IN_NODE, v_bias + 0.25, 0.0, 1.0e-3);
        const double t_out1 = FindCrossingTime(*tran_run.Result, OUT1_NODE, v_bias + 0.25, 0.0, 1.6e-3);
        REQUIRE(std::isfinite(t_in));
        REQUIRE(std::isfinite(t_out1));
        CHECK_THAT(t_out1 - t_in, WithinRel(nominal_delay, 0.08));
        // Before the delayed edge arrives, OUT1 still holds the bias level
        CHECK_THAT(SampleAt(*tran_run.Result, OUT1_NODE, 0.4e-3), WithinAbs(v_bias, 0.02));
    }

    SECTION("AC sweep shows a comb-filter notch at 1 / (2 * Td) when wet and dry are summed") {
        Core::VoltageSource vin;
        vin.SetName("Vin");
        vin.SetSourceType(Core::Source::SourceType::AC);
        vin.SetAC({.Amplitude = 0.0, .Frequency = 1e3, .Offset = v_bias, .Magnitude = 1.0});

        Core::Resistor r_dry;
        r_dry.SetName("Rdry");
        r_dry.SetValue(100e3);
        Core::Resistor r_wet;
        r_wet.SetName("Rwet");
        r_wet.SetValue(100e3);

        Core::Circuit circuit;
        circuit.Add(vdd, {VDD_NODE, 0});
        circuit.Add(ctrl, {CTRL_NODE, 0});
        circuit.Add(vin, {IN_NODE, 0});
        circuit.Add(bbd, {IN_NODE, CTRL_NODE, VDD_NODE, 0, OUT1_NODE, OUT2_NODE});
        circuit.Add(r_dry, {IN_NODE, SUM_NODE});
        circuit.Add(r_wet, {OUT1_NODE, SUM_NODE});
        circuit.Add(gnd, {0});

        const double notch_hz = 1.0 / (2.0 * nominal_delay);
        const Core::ACSweepSettings ac_settings{.StartFrequency = 100.0, .StopFrequency = 5e3, .PointsPerDecade = 60};
        const Core::ACSweepRun ac_run = Core::RunACSweep(circuit, ac_settings);
        REQUIRE(ac_run.Result.has_value());

        const std::size_t notch_idx = FindClosestFrequencyIndex(*ac_run.Result, notch_hz);
        const std::size_t pass_idx = FindClosestFrequencyIndex(*ac_run.Result, 100.0);
        const double notch_db = ac_run.Result->NodeMagnitudesDecibels[SUM_NODE][notch_idx];
        const double pass_db = ac_run.Result->NodeMagnitudesDecibels[SUM_NODE][pass_idx];
        CHECK(pass_db - notch_db > 20.0);
    }
}
