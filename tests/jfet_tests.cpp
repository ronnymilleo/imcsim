/**
 * @file    jfet_tests.cpp
 * @brief   Tests for discrete N-channel and P-channel JFET models, UI, netlists, ratings, caching, and cross-engine
 *          parity.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/nodalys_backend.h"
#include "backends/nodalys/session_cache.h"
#include "canvas/schematic_canvas.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/ground.h"
#include "circuit/components/jfet.h"
#include "circuit/components/resistor.h"
#include "circuit/components/source.h"
#include "circuit/components/vcc.h"
#include "circuit/components/voltage_source.h"
#include "circuit/library_model.h"
#include "circuit/library_model_parser.h"
#include "headless_imgui.h"
#include "schematic/element_factory.h"
#include "schematic/schematic_file.h"
#include "simulation/ratings.h"
#include "ui_elements/ui_jfet.h"
#include "ui_elements/ui_mosfet.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

double CurrentOf(const Core::OperatingPoint &point, const std::string &name) {
    const auto found = std::ranges::find(point.Currents, name, &Core::ComponentCurrent::Name);
    REQUIRE(found != point.Currents.end());
    return found->Current;
}

double ValueAt(const std::vector<double> &times, const std::vector<double> &values, const double instant) {
    const auto after = std::ranges::lower_bound(times, instant);
    if (after == times.begin()) {
        return values.front();
    }
    if (after == times.end()) {
        return values.back();
    }
    const auto upper = static_cast<std::size_t>(after - times.begin());
    const double span = times[upper] - times[upper - 1];
    const double fraction = span > 0.0 ? (instant - times[upper - 1]) / span : 1.0;
    return values[upper - 1] + fraction * (values[upper] - values[upper - 1]);
}

/**
 * @class   CountingCanvas
 * @brief   Test canvas that counts drawing primitives and records emitted labels.
 */
class CountingCanvas final : public GUI::SchematicCanvas {
public:
    int Lines = 0;
    int Circles = 0;
    int FilledTriangles = 0;
    std::vector<std::string> Texts;

    void AddLine(ImVec2, ImVec2, ImU32, float) override { ++Lines; }

    void AddPolyline(const ImVec2 *, int, ImU32, ImDrawFlags, float) override {}

    void AddTriangle(ImVec2, ImVec2, ImVec2, ImU32, float) override {}

    void AddTriangleFilled(ImVec2, ImVec2, ImVec2, ImU32) override { ++FilledTriangles; }

    void AddRectFilled(ImVec2, ImVec2, ImU32) override {}

    void AddCircle(ImVec2, float, ImU32, int, float) override { ++Circles; }

    void AddCircleFilled(ImVec2, float, ImU32) override {}

    void AddText(ImFont *, float, ImVec2, ImU32, const char *text) override { Texts.emplace_back(text); }

    void AddText(ImVec2, ImU32, const char *text) override { Texts.emplace_back(text); }
};

/**
 * @struct  NjfCommonSourceFixture
 * @brief   Reusable common-source N-channel JFET test circuit.
 */
struct NjfCommonSourceFixture {
    Core::VCC Supply;
    Core::VoltageSource Gate;
    Core::Resistor DrainResistor;
    Core::Resistor GateResistor;
    Core::JFET Transistor;
    Core::Ground Ground;
    Core::Circuit Circuit;

    NjfCommonSourceFixture(const Core::JFET &jfet,
                           const double vdd_volts,
                           const double vgs_dc,
                           const double ac_mag = 0.0)
        : Transistor(jfet) {
        Supply.SetName("Vdd");
        Supply.SetValue(vdd_volts);
        Gate.SetName("Vin");
        Gate.SetValue(vgs_dc);
        if (ac_mag > 0.0) {
            Gate.SetSourceType(Core::Source::SourceType::AC);
            Gate.SetAC({.Amplitude = 0.0, .Frequency = 1e3, .Offset = vgs_dc, .Magnitude = ac_mag});
        }
        DrainResistor.SetName("Rd");
        DrainResistor.SetValue(1e3);
        GateResistor.SetName("Rg");
        GateResistor.SetValue(10e3);

        Circuit.Add(Supply, {1});
        Circuit.Add(DrainResistor, {1, 2});
        Circuit.Add(Gate, {3, 0});
        Circuit.Add(GateResistor, {3, 4});
        Circuit.Add(Transistor, {2, 4, 0});
        Circuit.Add(Ground, {0});
    }
};

} // namespace

TEST_CASE("JFET presets, validation, ideal stripping, and library model parsing behave consistently", "[jfet]") {
    CHECK(Core::IsJFET(Core::ComponentType::NJF));
    CHECK(Core::IsJFET(Core::ComponentType::PJF));
    CHECK_FALSE(Core::IsJFET(Core::ComponentType::NMOS));

    const auto njf_models = Core::GetJFETModels(Core::ComponentType::NJF);
    const auto pjf_models = Core::GetJFETModels(Core::ComponentType::PJF);
    REQUIRE(njf_models.size() == 6);
    REQUIRE(pjf_models.size() == 2);
    CHECK(Core::FindJFETModel(Core::ComponentType::NJF, "J201") != nullptr);
    CHECK(Core::FindJFETModel(Core::ComponentType::NJF, "2N5457") != nullptr);
    CHECK(Core::FindJFETModel(Core::ComponentType::NJF, "2N5458") != nullptr);
    CHECK(Core::FindJFETModel(Core::ComponentType::NJF, "BF245B") != nullptr);
    CHECK(Core::FindJFETModel(Core::ComponentType::NJF, "2SK30A") != nullptr);
    CHECK(Core::FindJFETModel(Core::ComponentType::NJF, "2N5952") != nullptr);
    CHECK(Core::FindJFETModel(Core::ComponentType::PJF, "J175") != nullptr);
    CHECK(Core::FindJFETModel(Core::ComponentType::PJF, "2N5460") != nullptr);

    for (const auto type : {Core::ComponentType::NJF, Core::ComponentType::PJF}) {
        Core::JFET part(type);
        CHECK(std::string_view(part.GetNamePrefix()) == "J");
        CHECK(part.TakesLibraryModel());
        CHECK(part.SupportsFidelity());
        CHECK(part.GetFidelity() == Core::ComponentFidelity::REAL);
        for (const Core::JFETModel &model : Core::GetJFETModels(type)) {
            CAPTURE(model.Name);
            CHECK(Core::JFET::IsValidParameters(model.Parameters));
            // Both NJF and PJF use negative VTO in standard SPICE Shichman-Hodges models
            CHECK(model.Parameters.ThresholdVoltage < 0.0);
            CHECK(model.Parameters.Beta > 0.0);
        }
    }

    // Invalid parameter rejection
    Core::JFETParameters bad;
    bad.Beta = 0.0;
    CHECK_FALSE(Core::JFET::IsValidParameters(bad));
    bad = {};
    bad.ChannelModulation = -0.01;
    CHECK_FALSE(Core::JFET::IsValidParameters(bad));
    bad = {};
    bad.GateSourceCapacitance = -1e-12;
    CHECK_FALSE(Core::JFET::IsValidParameters(bad));
    bad = {};
    bad.GateJunctionPotential = 0.0;
    CHECK_FALSE(Core::JFET::IsValidParameters(bad));
    bad = {};
    bad.MaxPower = 0.0;
    CHECK_FALSE(Core::JFET::IsValidParameters(bad));

    // Ideal stripping keeps VTO, BETA, IS, PB and ratings while zeroing parasitics
    const Core::JFETParameters real = Core::FindJFETModel(Core::ComponentType::NJF, "2N5457")->Parameters;
    const Core::JFETParameters ideal = Core::MakeIdealJFETParameters(real);
    CHECK(ideal.ThresholdVoltage == real.ThresholdVoltage);
    CHECK(ideal.Beta == real.Beta);
    CHECK(ideal.GateSaturationCurrent == real.GateSaturationCurrent);
    CHECK(ideal.GateJunctionPotential == real.GateJunctionPotential);
    CHECK(ideal.MaxDrainSourceVoltage == real.MaxDrainSourceVoltage);
    CHECK(ideal.ChannelModulation == 0.0);
    CHECK(ideal.DrainResistance == 0.0);
    CHECK(ideal.SourceResistance == 0.0);
    CHECK(ideal.GateSourceCapacitance == 0.0);
    CHECK(ideal.GateDrainCapacitance == 0.0);

    // Library .model parsing for NJF and PJF
    const auto njf_lib = Core::ReadLibraryModel(
        ".model MYNJF NJF(VTO=-1.8 BETA=2.5m LAMBDA=3m RD=2 RS=1.5 IS=20f CGS=3.5p CGD=2.5p PB=0.9)");
    REQUIRE(njf_lib.has_value());
    CHECK(njf_lib->Kind == Core::ComponentType::NJF);
    CHECK(Core::CanUseLibraryModel(Core::ComponentType::NJF, njf_lib->Kind));
    CHECK_FALSE(Core::CanUseLibraryModel(Core::ComponentType::PJF, njf_lib->Kind));

    const auto pjf_lib = Core::ReadLibraryModel(".model MYPJF PJF(VTO=-3.1 BETA=0.9m LAMBDA=4m)");
    REQUIRE(pjf_lib.has_value());
    CHECK(pjf_lib->Kind == Core::ComponentType::PJF);
    CHECK(Core::CanUseLibraryModel(Core::ComponentType::PJF, pjf_lib->Kind));
    CHECK_FALSE(Core::CanUseLibraryModel(Core::ComponentType::NJF, pjf_lib->Kind));

    Core::JFET j1(Core::ComponentType::NJF);
    j1.SetName("J1");
    j1.SetLibraryModel("MYNJF");
    Core::Circuit circuit;
    circuit.AddLibraryModel(*njf_lib);
    circuit.Add(j1, {1, 2, 0});
    const auto resolved = Core::ResolveJFETParameters(circuit, j1);
    REQUIRE(resolved.has_value());
    CHECK_THAT(resolved->ThresholdVoltage, WithinRel(-1.8, 1e-9));
    CHECK_THAT(resolved->Beta, WithinRel(2.5e-3, 1e-9));
    CHECK_THAT(resolved->ChannelModulation, WithinRel(3e-3, 1e-9));
    CHECK_THAT(resolved->DrainResistance, WithinRel(2.0, 1e-9));
    CHECK_THAT(resolved->SourceResistance, WithinRel(1.5, 1e-9));
    CHECK_THAT(resolved->GateSaturationCurrent, WithinRel(20e-15, 1e-9));
    CHECK_THAT(resolved->GateSourceCapacitance, WithinRel(3.5e-12, 1e-9));
    CHECK_THAT(resolved->GateDrainCapacitance, WithinRel(2.5e-12, 1e-9));
    CHECK_THAT(resolved->GateJunctionPotential, WithinRel(0.9, 1e-9));
}

TEST_CASE("JFET netlists emit all compile-relevant parameters, probes, and fidelity markers", "[jfet]") {
    Core::JFET njf(Core::ComponentType::NJF);
    njf.SetName("J1");
    njf.SetModel(*Core::FindJFETModel(Core::ComponentType::NJF, "2N5457"));
    const NjfCommonSourceFixture real_fixture(njf, 12.0, -0.5);
    const std::string netlist = real_fixture.Circuit.ToSpiceNetlist(".op", true);

    CHECK(netlist.find("Vprobe-J1-D") != std::string::npos);
    CHECK(netlist.find("Vprobe-J1-G") != std::string::npos);
    CHECK(netlist.find("Vprobe-J1-S") != std::string::npos);
    CHECK(netlist.find("NJF(") != std::string::npos);
    for (const std::string_view key : {"VTO=", "BETA=", "LAMBDA=", "RD=", "RS=", "IS=", "CGS=", "CGD=", "PB="}) {
        CHECK(netlist.find(key) != std::string::npos);
    }

    CHECK(Core::GetCurrentNames(njf) == std::vector<std::string>{"J1.D", "J1.G", "J1.S"});

    njf.SetFidelity(Core::ComponentFidelity::IDEAL);
    const NjfCommonSourceFixture ideal_fixture(njf, 12.0, -0.5);
    const std::string ideal_netlist = ideal_fixture.Circuit.ToSpiceNetlist(".op", true);
    CHECK(ideal_netlist.find("JIDEAL_J1") != std::string::npos);
    CHECK(ideal_netlist.find("* J1 fidelity=IDEAL") != std::string::npos);
}

TEST_CASE("JFET rating checks report VDS, VGS, VGD, ID, and power only in Real mode", "[jfet]") {
    Core::JFET njf(Core::ComponentType::NJF);
    njf.SetName("J1");
    njf.SetCustom();
    Core::JFETParameters params = njf.GetParameters();
    params.MaxDrainSourceVoltage = 5.0;
    params.MaxGateSourceVoltage = 3.0;
    params.MaxDrainCurrent = 1e-4;
    params.MaxPower = 1e-4;
    njf.SetCustomParameters(params);

    NjfCommonSourceFixture fixture(njf, 10.0, -4.0);
    Core::OperatingPoint point;
    point.NodeVoltages = {0.0, 10.0, 10.0, -4.0, -4.0};
    point.Currents = {{"J1.D", 1e-3}, {"J1.G", 0.0}, {"J1.S", -1e-3}};
    Core::AddRatingWarnings(fixture.Circuit, point);
    REQUIRE(point.Warnings.size() == 5);

    njf.SetFidelity(Core::ComponentFidelity::IDEAL);
    NjfCommonSourceFixture ideal_fixture(njf, 10.0, -4.0);
    Core::OperatingPoint ideal_point;
    ideal_point.NodeVoltages = {0.0, 10.0, 10.0, -4.0, -4.0};
    ideal_point.Currents = {{"J1.D", 1e-3}, {"J1.G", 0.0}, {"J1.S", -1e-3}};
    Core::AddRatingWarnings(ideal_fixture.Circuit, ideal_point);
    CHECK(ideal_point.Warnings.empty());
}

TEST_CASE("JFET schematic persistence and symbol drawing preserve models, fidelity, and ANSI/IEC geometry", "[jfet]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::NJF, {0, 0}, GUI::Rotation::R0));
    auto &njf = static_cast<Core::JFET &>(elements.back()->GetComponent());
    njf.SetName("J1");
    njf.SetModel(*Core::FindJFETModel(Core::ComponentType::NJF, "2N5458"));
    njf.SetFidelity(Core::ComponentFidelity::IDEAL);

    elements.push_back(GUI::CreateElement(Core::ComponentType::PJF, {10, 0}, GUI::Rotation::R90));
    auto &pjf = static_cast<Core::JFET &>(elements.back()->GetComponent());
    pjf.SetName("J2");
    pjf.SetCustom();
    Core::JFETParameters custom = pjf.GetParameters();
    custom.ThresholdVoltage = -3.4;
    custom.Beta = 8e-4;
    custom.GateSourceCapacitance = 5e-12;
    pjf.SetCustomParameters(custom);

    const std::string json = GUI::SaveSchematic(elements, {}, {}, {});
    const auto loaded = GUI::LoadSchematic(json);
    REQUIRE(loaded.has_value());
    CHECK(loaded->Warnings.empty());
    REQUIRE(loaded->Elements.size() == 2);

    const auto &njf_copy = static_cast<const Core::JFET &>(loaded->Elements[0]->GetComponent());
    CHECK(std::string_view(njf_copy.GetModelName()) == "2N5458");
    CHECK(njf_copy.GetFidelity() == Core::ComponentFidelity::IDEAL);

    const auto &pjf_copy = static_cast<const Core::JFET &>(loaded->Elements[1]->GetComponent());
    CHECK(pjf_copy.IsCustom());
    CHECK_THAT(pjf_copy.GetParameters().ThresholdVoltage, WithinRel(-3.4, 1e-9));
    CHECK_THAT(pjf_copy.GetParameters().Beta, WithinRel(8e-4, 1e-9));
    CHECK_THAT(pjf_copy.GetParameters().GateSourceCapacitance, WithinRel(5e-12, 1e-9));

    // Symbol terminals match MOSFET grid, IEC adds an enclosing circle, and Ideal adds "(ideal)" label
    TestSupport::HeadlessImGui gui;
    GUI::UIJFET ui_njf(Core::ComponentType::NJF, {0, 0}, GUI::Rotation::R0);
    ui_njf.GetComponent().SetName("J1");
    const GUI::UIMOSFET ui_nmos(Core::ComponentType::NMOS, {0, 0}, GUI::Rotation::R0);
    CHECK(ui_njf.GetTerminals() == ui_nmos.GetTerminals());

    CountingCanvas ansi_canvas;
    CountingCanvas iec_canvas;
    const GUI::ViewTransform view({0.0f, 0.0f}, {100.0f, 100.0f}, 20.0f);
    ImGui::NewFrame();
    ui_njf.Draw(ansi_canvas, view, 0xFFFFFFFF, GUI::SymbolStyle::ANSI);
    ui_njf.GetComponent().SetFidelity(Core::ComponentFidelity::IDEAL);
    ui_njf.Draw(iec_canvas, view, 0xFFFFFFFF, GUI::SymbolStyle::IEC);
    gui.FinishFrame();
    CHECK(ansi_canvas.Circles == 0);
    CHECK(iec_canvas.Circles == 1);
    CHECK(ansi_canvas.FilledTriangles == 1);
    CHECK(iec_canvas.FilledTriangles == 1);
    CHECK(std::ranges::any_of(iec_canvas.Texts, [](const std::string &t) { return t.contains("(ideal)"); }));
}

TEST_CASE("NJF and PJF DC operating points agree between Nodalys and ngspice across regions", "[jfet]") {
    Core::NodalysBackend nodalys;
    Core::NgspiceBackend ngspice;

    SECTION("NJF saturation, linear/triode, and pinch-off") {
        Core::JFET njf(Core::ComponentType::NJF);
        njf.SetName("J1");
        njf.SetModel(*Core::FindJFETModel(Core::ComponentType::NJF, "2N5457"));

        // Saturation (VGS = -0.5 V), linear/triode (low VDD, VGS = 0 V), and pinch-off (VGS = -2.5 V < VTO)
        for (const auto &[vdd, vgs] : {std::pair{12.0, -0.5}, std::pair{0.5, 0.0}, std::pair{12.0, -2.5}}) {
            CAPTURE(vdd, vgs);
            const NjfCommonSourceFixture fixture(njf, vdd, vgs);
            const auto n_run = nodalys.RunOperatingPoint(fixture.Circuit, std::nullopt, false);
            const auto s_run = ngspice.RunOperatingPoint(fixture.Circuit, std::nullopt, false);
            REQUIRE(n_run.Result.has_value());
            REQUIRE(s_run.Result.has_value());
            CHECK_THAT(n_run.Result->NodeVoltages[2], WithinAbs(s_run.Result->NodeVoltages[2], 1e-3));
            CHECK_THAT(CurrentOf(*n_run.Result, "J1.D"), WithinAbs(CurrentOf(*s_run.Result, "J1.D"), 1e-6));
            CHECK_THAT(CurrentOf(*n_run.Result, "J1.S"), WithinAbs(CurrentOf(*s_run.Result, "J1.S"), 1e-6));
            CHECK_THAT(CurrentOf(*n_run.Result, "J1.G"), WithinAbs(CurrentOf(*s_run.Result, "J1.G"), 1e-9));
        }

        // Ideal mode removes LAMBDA/RD/RS and agrees across engines
        njf.SetFidelity(Core::ComponentFidelity::IDEAL);
        const NjfCommonSourceFixture ideal_fixture(njf, 12.0, -0.5);
        const auto n_ideal = nodalys.RunOperatingPoint(ideal_fixture.Circuit, std::nullopt, false);
        const auto s_ideal = ngspice.RunOperatingPoint(ideal_fixture.Circuit, std::nullopt, false);
        REQUIRE(n_ideal.Result.has_value());
        REQUIRE(s_ideal.Result.has_value());
        CHECK_THAT(CurrentOf(*n_ideal.Result, "J1.D"), WithinRel(CurrentOf(*s_ideal.Result, "J1.D"), 1e-3));
    }

    SECTION("PJF saturation and pinch-off verify SPICE negative VTO sign convention") {
        Core::JFET pjf(Core::ComponentType::PJF);
        pjf.SetName("J1");
        pjf.SetModel(*Core::FindJFETModel(Core::ComponentType::PJF, "2N5460"));

        // Source at +12 V (node 1), drain pulled to ground via 1 kOhm (node 2), gate driven relative to ground
        for (const double vg : {11.0, 12.0, 15.0}) {
            CAPTURE(vg);
            Core::VCC vss;
            vss.SetName("Vss");
            vss.SetValue(12.0);
            Core::VoltageSource vgate;
            vgate.SetName("Vg");
            vgate.SetValue(vg);
            Core::Resistor rd;
            rd.SetName("Rd");
            rd.SetValue(1e3);
            Core::Ground ground;

            Core::Circuit circuit;
            circuit.Add(vss, {1});
            circuit.Add(vgate, {3, 0});
            circuit.Add(rd, {2, 0});
            circuit.Add(pjf, {2, 3, 1});
            circuit.Add(ground, {0});

            const auto n_run = nodalys.RunOperatingPoint(circuit, std::nullopt, false);
            const auto s_run = ngspice.RunOperatingPoint(circuit, std::nullopt, false);
            REQUIRE(n_run.Result.has_value());
            REQUIRE(s_run.Result.has_value());
            CHECK_THAT(n_run.Result->NodeVoltages[2], WithinAbs(s_run.Result->NodeVoltages[2], 1e-3));
            CHECK_THAT(CurrentOf(*n_run.Result, "J1.D"), WithinAbs(CurrentOf(*s_run.Result, "J1.D"), 1e-6));
            if (vg == 15.0) {
                // VSG = 12 - 15 = -3 V < VTO (-2.2 V): pinched off
                CHECK(std::abs(CurrentOf(*n_run.Result, "J1.D")) < 1e-9);
            } else {
                // Conducting: current leaves drain (negative into D terminal)
                CHECK(CurrentOf(*n_run.Result, "J1.D") < -1e-4);
            }
        }
    }
}

TEST_CASE("JFET AC amplifiers, transient capacitance, noise, HB, and session cache agree", "[jfet]") {
    Core::NodalysBackend nodalys;
    Core::NgspiceBackend ngspice;

    Core::JFET njf(Core::ComponentType::NJF);
    njf.SetName("J1");
    njf.SetModel(*Core::FindJFETModel(Core::ComponentType::NJF, "2N5457"));

    SECTION("AC common-source amplifier agrees between engines") {
        const NjfCommonSourceFixture fixture(njf, 12.0, -0.4, 1.0);
        const Core::ACSweepSettings ac{.StartFrequency = 100.0, .StopFrequency = 100e6, .PointsPerDecade = 10};
        const auto n_run = nodalys.RunACSweep(fixture.Circuit, ac, std::nullopt, {}, false);
        const auto s_run = ngspice.RunACSweep(fixture.Circuit, ac, std::nullopt, {}, false);
        REQUIRE(n_run.Result.has_value());
        REQUIRE(s_run.Result.has_value());
        REQUIRE(n_run.Result->Frequencies.size() == s_run.Result->Frequencies.size());
        for (std::size_t index = 0; index < n_run.Result->Frequencies.size(); ++index) {
            CHECK_THAT(n_run.Result->NodeMagnitudesDecibels[2][index],
                       WithinAbs(s_run.Result->NodeMagnitudesDecibels[2][index], 0.2));
            CHECK_THAT(n_run.Result->NodePhasesDegrees[2][index],
                       WithinAbs(s_run.Result->NodePhasesDegrees[2][index], 1.0));
        }
    }

    SECTION("AC source follower agrees between engines") {
        Core::VCC supply;
        supply.SetName("Vdd");
        supply.SetValue(12.0);
        Core::VoltageSource vin;
        vin.SetName("Vin");
        vin.SetSourceType(Core::Source::SourceType::AC);
        vin.SetAC({.Amplitude = 0.0, .Frequency = 1e3, .Offset = 0.0, .Magnitude = 1.0});
        Core::Resistor rs;
        rs.SetName("Rs");
        rs.SetValue(1e3);
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(supply, {1});
        circuit.Add(vin, {2, 0});
        circuit.Add(rs, {3, 0});
        circuit.Add(njf, {1, 2, 3});
        circuit.Add(ground, {0});

        const Core::ACSweepSettings ac{.StartFrequency = 1e3, .StopFrequency = 10e6, .PointsPerDecade = 5};
        const auto n_run = nodalys.RunACSweep(circuit, ac, std::nullopt, {}, false);
        const auto s_run = ngspice.RunACSweep(circuit, ac, std::nullopt, {}, false);
        REQUIRE(n_run.Result.has_value());
        REQUIRE(s_run.Result.has_value());
        CHECK_THAT(n_run.Result->NodeMagnitudesDecibels[3].front(),
                   WithinAbs(s_run.Result->NodeMagnitudesDecibels[3].front(), 0.2));
    }

    SECTION("Transient response with gate capacitances agrees between engines") {
        Core::VCC supply;
        supply.SetName("Vdd");
        supply.SetValue(12.0);
        Core::VoltageSource gate;
        gate.SetName("Vg");
        gate.SetSourceType(Core::Source::SourceType::PULSE);
        gate.SetPulse({.Low = -1.0,
                       .High = 0.0,
                       .Delay = 100e-9,
                       .RiseTime = 10e-9,
                       .FallTime = 10e-9,
                       .Width = 500e-9,
                       .Period = 2e-6});
        Core::Resistor rg;
        rg.SetName("Rg");
        rg.SetValue(10e3);
        Core::Resistor rd;
        rd.SetName("Rd");
        rd.SetValue(1e3);
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(supply, {1});
        circuit.Add(rd, {1, 2});
        circuit.Add(gate, {3, 0});
        circuit.Add(rg, {3, 4});
        circuit.Add(njf, {2, 4, 0});
        circuit.Add(ground, {0});

        const Core::TransientSettings tran{.StopTime = 1e-6, .TimeStep = 5e-9};
        const auto n_run = nodalys.RunTransient(circuit, tran, std::nullopt, {}, false);
        const auto s_run = ngspice.RunTransient(circuit, tran, std::nullopt, {}, false);
        REQUIRE(n_run.Result.has_value());
        REQUIRE(s_run.Result.has_value());
        // Sample well past the Miller transition to confirm switching levels agree closely
        CHECK_THAT(ValueAt(n_run.Result->Times, n_run.Result->NodeVoltages[2], 50e-9),
                   WithinAbs(ValueAt(s_run.Result->Times, s_run.Result->NodeVoltages[2], 50e-9), 0.05));
        CHECK_THAT(ValueAt(n_run.Result->Times, n_run.Result->NodeVoltages[2], 450e-9),
                   WithinAbs(ValueAt(s_run.Result->Times, s_run.Result->NodeVoltages[2], 450e-9), 0.05));
        // Gate node lags drive step because of CGS/CGD charging through Rg
        const double vg_mid = ValueAt(n_run.Result->Times, n_run.Result->NodeVoltages[4], 150e-9);
        CHECK(vg_mid > -0.95);
        CHECK(vg_mid < -0.05);
    }

    SECTION("Noise runs cleanly on both engines and Harmonic Balance runs on Nodalys") {
        const NjfCommonSourceFixture fixture(njf, 12.0, -0.4, 1.0);
        const Core::NoiseSettings noise{.OutputNode = 2,
                                        .InputSource = "Vin",
                                        .StartFrequency = 1e3,
                                        .StopFrequency = 100e3,
                                        .PointsPerDecade = 5};
        const auto n_noise = nodalys.RunNoise(fixture.Circuit, noise);
        const auto s_noise = ngspice.RunNoise(fixture.Circuit, noise);
        REQUIRE(n_noise.Result.has_value());
        REQUIRE(s_noise.Result.has_value());
        REQUIRE_FALSE(n_noise.Result->OutputDensities.empty());
        CHECK(n_noise.Result->OutputDensities.front() > 0.0);

        Core::VCC supply;
        supply.SetName("Vdd");
        supply.SetValue(12.0);
        Core::VoltageSource gate;
        gate.SetName("Vin");
        gate.SetSourceType(Core::Source::SourceType::AC);
        gate.SetAC({.Amplitude = 0.2, .Frequency = 10e3, .Offset = -0.4, .Magnitude = 0.0});
        Core::Resistor rd;
        rd.SetName("Rd");
        rd.SetValue(1e3);
        Core::Ground ground;

        Core::Circuit hb_circuit;
        hb_circuit.Add(supply, {1});
        hb_circuit.Add(rd, {1, 2});
        hb_circuit.Add(gate, {3, 0});
        hb_circuit.Add(njf, {2, 3, 0});
        hb_circuit.Add(ground, {0});

        const Core::HarmonicBalanceSettings hb{.FundamentalFrequency = 10e3, .Harmonics = 5};
        const auto hb_run = nodalys.RunHarmonicBalance(hb_circuit, hb, nullptr);
        REQUIRE(hb_run.Result.has_value());
        CHECK_FALSE(hb_run.Result->NodePhasors.empty());
        CHECK_FALSE(ngspice.GetCapabilities().Analyses.contains(Core::AnalysisKind::HARMONIC_BALANCE));
    }

    SECTION("NodalysSessionCache reuses on identical JFET and invalidates on parameter and fidelity edits") {
        const NjfCommonSourceFixture fixture(njf, 12.0, -0.4);
        Core::NodalysSessionCache cache;
        REQUIRE(cache.Acquire(fixture.Circuit, std::nullopt).has_value());
        CHECK(cache.GetRebuildCount() == 1);

        // Identical circuit reuses
        REQUIRE(cache.Acquire(fixture.Circuit, std::nullopt).has_value());
        CHECK(cache.GetReuseCount() == 1);
        CHECK(cache.GetRebuildCount() == 1);

        // Parameter change invalidates cache
        njf.SetCustom();
        Core::JFETParameters custom = njf.GetParameters();
        custom.Beta *= 1.5;
        njf.SetCustomParameters(custom);
        const NjfCommonSourceFixture edited(njf, 12.0, -0.4);
        REQUIRE(cache.Acquire(edited.Circuit, std::nullopt).has_value());
        CHECK(cache.GetRebuildCount() == 2);

        // Fidelity toggle invalidates cache
        njf.SetFidelity(Core::ComponentFidelity::IDEAL);
        const NjfCommonSourceFixture ideal(njf, 12.0, -0.4);
        REQUIRE(cache.Acquire(ideal.Circuit, std::nullopt).has_value());
        CHECK(cache.GetRebuildCount() == 3);
    }
}
