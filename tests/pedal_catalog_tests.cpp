/**
 * @file    pedal_catalog_tests.cpp
 * @brief   Tests for the guitar-pedal op-amp, BJT, JFET, and diode catalog models added for analog chorus/delay runs.
 */

#include "backends/nodalys/nodalys_backend.h"
#include "circuit/circuit.h"
#include "circuit/components/bjt.h"
#include "circuit/components/current_source.h"
#include "circuit/components/diode.h"
#include "circuit/components/ground.h"
#include "circuit/components/jfet.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/resistor.h"
#include "circuit/components/vcc.h"
#include "circuit/components/voltage_source.h"
#include "schematic/element_factory.h"
#include "schematic/schematic_file.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Catch::Matchers::WithinAbs;

constexpr auto PEDAL_OP_AMPS = std::to_array<std::string_view>({"OPA2134", "JRC4558", "TL062", "TL022"});
constexpr auto PEDAL_BJTS =
    std::to_array<std::string_view>({"2N5088", "2N5089", "BC549C", "2SC732", "2SC945", "2SC2240", "2SC1815"});
constexpr auto PEDAL_PNP_BJTS = std::to_array<std::string_view>({"2N5087", "2SA733", "2SA1015"});

double CurrentOf(const Core::OperatingPoint &point, const std::string_view name) {
    const auto found = std::ranges::find(point.Currents, name, &Core::ComponentCurrent::Name);
    REQUIRE(found != point.Currents.end());
    return found->Current;
}

double
MeasureDiodeForwardVoltage(Core::NodalysBackend &backend, const Core::DiodeModel &model, const double current_amps) {
    Core::CurrentSource source;
    source.SetName("I1");
    source.SetValue(current_amps);
    Core::Diode diode(model.Type);
    diode.SetName("D1");
    diode.SetModel(model);
    Core::Ground ground;

    Core::Circuit circuit;
    // Current flows from node 0 to node 1 inside the source, pushing current into the diode anode at node 1
    circuit.Add(source, {0, 1});
    circuit.Add(diode, {1, 0});
    circuit.Add(ground, {0});

    const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(run.Result.has_value());
    return run.Result->NodeVoltages[1];
}

} // namespace

TEST_CASE("Pedal op-amp models are present, valid, and solve a unity follower in Nodalys", "[pedal_catalog]") {
    Core::NodalysBackend backend;
    for (const std::string_view name : PEDAL_OP_AMPS) {
        const Core::OpAmpModel *model = Core::FindOpAmpModel(Core::ComponentType::OP_AMP, name);
        REQUIRE(model != nullptr);
        CHECK(Core::OpAmp::IsValidParameters(model->Parameters));

        Core::VoltageSource input;
        input.SetName("Vin1");
        input.SetValue(0.5);
        Core::OpAmp amplifier;
        amplifier.SetName("U1");
        amplifier.SetModel(*model);
        Core::VCC positive;
        positive.SetName("Vpos");
        positive.SetValue(9.0);
        Core::VCC negative;
        negative.SetName("Vneg");
        negative.SetValue(-9.0);
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(input, {1, 0});
        // OpAmp terminal order: out, in+, in-, V+, V-
        circuit.Add(amplifier, {2, 1, 2, 3, 4});
        circuit.Add(positive, {3});
        circuit.Add(negative, {4});
        circuit.Add(ground, {0});

        const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
        REQUIRE(run.Result.has_value());
        CHECK_THAT(run.Result->NodeVoltages[2], WithinAbs(0.5, 0.05));
    }
}

TEST_CASE("Pedal NPN BJT models are present, valid, and conduct as emitter followers in Nodalys", "[pedal_catalog]") {
    Core::NodalysBackend backend;
    for (const std::string_view name : PEDAL_BJTS) {
        const Core::BJTModel *model = Core::FindBJTModel(Core::ComponentType::NPN, name);
        REQUIRE(model != nullptr);
        CHECK(Core::BJT::IsValidParameters(model->Parameters));

        Core::VCC supply;
        supply.SetName("Vcc");
        supply.SetValue(9.0);
        Core::VoltageSource base_bias;
        base_bias.SetName("Vb");
        base_bias.SetValue(4.5);
        Core::BJT transistor(Core::ComponentType::NPN);
        transistor.SetName("Q1");
        transistor.SetModel(*model);
        Core::Resistor emitter_load;
        emitter_load.SetName("Re");
        emitter_load.SetValue(10e3);
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(supply, {1});
        circuit.Add(base_bias, {2, 0});
        circuit.Add(transistor, {1, 2, 3});
        circuit.Add(emitter_load, {3, 0});
        circuit.Add(ground, {0});

        const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
        REQUIRE(run.Result.has_value());
        // Emitter sits roughly one Vbe below the 4.5 V base bias
        CHECK(run.Result->NodeVoltages[3] > 3.5);
        CHECK(run.Result->NodeVoltages[3] < 4.2);
    }
}

TEST_CASE("Pedal PNP BJT models are present, valid, refuse cross-type lookup, and conduct as emitter followers in "
          "Nodalys",
          "[pedal_catalog]") {
    Core::NodalysBackend backend;
    CHECK(Core::FindBJTModel(Core::ComponentType::PNP, "2SC2240") == nullptr);
    CHECK(Core::FindBJTModel(Core::ComponentType::PNP, "2SC1815") == nullptr);
    for (const std::string_view name : PEDAL_PNP_BJTS) {
        CAPTURE(name);
        CHECK(Core::FindBJTModel(Core::ComponentType::NPN, name) == nullptr);
        const Core::BJTModel *model = Core::FindBJTModel(Core::ComponentType::PNP, name);
        REQUIRE(model != nullptr);
        CHECK(Core::BJT::IsValidParameters(model->Parameters));

        Core::VCC supply;
        supply.SetName("Vcc");
        supply.SetValue(9.0);
        Core::VoltageSource base_bias;
        base_bias.SetName("Vb");
        base_bias.SetValue(4.5);
        Core::BJT transistor(Core::ComponentType::PNP);
        transistor.SetName("Q1");
        transistor.SetModel(*model);
        Core::Resistor emitter_load;
        emitter_load.SetName("Re");
        emitter_load.SetValue(10e3);
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(supply, {1});
        circuit.Add(base_bias, {2, 0});
        circuit.Add(emitter_load, {1, 3});
        // BJT terminal order: collector, base, emitter
        circuit.Add(transistor, {0, 2, 3});
        circuit.Add(ground, {0});

        const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
        REQUIRE(run.Result.has_value());
        // Emitter sits roughly one Vbe above the 4.5 V base bias
        CHECK(run.Result->NodeVoltages[3] > 4.8);
        CHECK(run.Result->NodeVoltages[3] < 5.5);
    }
}

TEST_CASE("The 2SK30A JFET and 1N5817 Schottky models are present, valid, and simulate in Nodalys", "[pedal_catalog]") {
    const Core::JFETModel *jfet_model = Core::FindJFETModel(Core::ComponentType::NJF, "2SK30A");
    REQUIRE(jfet_model != nullptr);
    CHECK(Core::JFET::IsValidParameters(jfet_model->Parameters));

    const Core::DiodeModel *diode_model = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N5817");
    REQUIRE(diode_model != nullptr);
    CHECK(Core::Diode::IsValidParameters(diode_model->Parameters));

    Core::NodalysBackend backend;
    // Reverse-polarity protection style series 1N5817 on a 9 V supply feeding a 1 kOhm load
    Core::VoltageSource supply;
    supply.SetName("Vbat");
    supply.SetValue(9.0);
    Core::Diode protection(Core::ComponentType::DIODE);
    protection.SetName("D1");
    protection.SetModel(*diode_model);
    Core::Resistor load;
    load.SetName("Rload");
    load.SetValue(1e3);
    Core::Ground ground;

    Core::Circuit diode_circuit;
    diode_circuit.Add(supply, {1, 0});
    diode_circuit.Add(protection, {1, 2});
    diode_circuit.Add(load, {2, 0});
    diode_circuit.Add(ground, {0});

    const Core::OperatingPointRun diode_run = backend.RunOperatingPoint(diode_circuit, std::nullopt, false);
    REQUIRE(diode_run.Result.has_value());
    CHECK(diode_run.Result->NodeVoltages[2] > 8.5);
    CHECK(diode_run.Result->NodeVoltages[2] < 8.9);

    // Self-biased 2SK30A stage on 9 V
    Core::VCC vcc;
    vcc.SetName("Vcc");
    vcc.SetValue(9.0);
    Core::JFET jfet(Core::ComponentType::NJF);
    jfet.SetName("Q1");
    jfet.SetModel(*jfet_model);
    Core::Resistor drain_res;
    drain_res.SetName("Rd");
    drain_res.SetValue(2.2e3);
    Core::Resistor source_res;
    source_res.SetName("Rs");
    source_res.SetValue(1e3);
    Core::Resistor gate_res;
    gate_res.SetName("Rg");
    gate_res.SetValue(1e6);

    Core::Circuit jfet_circuit;
    jfet_circuit.Add(vcc, {1});
    jfet_circuit.Add(drain_res, {1, 2});
    jfet_circuit.Add(jfet, {2, 3, 4});
    jfet_circuit.Add(source_res, {4, 0});
    jfet_circuit.Add(gate_res, {3, 0});
    jfet_circuit.Add(ground, {0});

    const Core::OperatingPointRun jfet_run = backend.RunOperatingPoint(jfet_circuit, std::nullopt, false);
    REQUIRE(jfet_run.Result.has_value());
    CHECK(jfet_run.Result->NodeVoltages[2] > jfet_run.Result->NodeVoltages[4]);
    CHECK(jfet_run.Result->NodeVoltages[4] > 0.2);
}

TEST_CASE("Pedal diode, Zener, BJT, and JFET models preserve catalog ratings and JSON round-trip", "[pedal_catalog]") {
    const Core::DiodeModel *d1n34a = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N34A");
    const Core::DiodeModel *bat41 = Core::FindDiodeModel(Core::ComponentType::DIODE, "BAT41");
    const Core::DiodeModel *z18v = Core::FindDiodeModel(Core::ComponentType::ZENER_DIODE, "18V");
    const Core::BJTModel *q2n5089 = Core::FindBJTModel(Core::ComponentType::NPN, "2N5089");
    const Core::BJTModel *q2n5087 = Core::FindBJTModel(Core::ComponentType::PNP, "2N5087");
    const Core::JFETModel *j2n5952 = Core::FindJFETModel(Core::ComponentType::NJF, "2N5952");
    REQUIRE(d1n34a != nullptr);
    REQUIRE(bat41 != nullptr);
    REQUIRE(z18v != nullptr);
    REQUIRE(q2n5089 != nullptr);
    REQUIRE(q2n5087 != nullptr);
    REQUIRE(j2n5952 != nullptr);

    // Cross-type lookup rejects mismatched parts
    CHECK(Core::FindDiodeModel(Core::ComponentType::ZENER_DIODE, "1N34A") == nullptr);
    CHECK(Core::FindDiodeModel(Core::ComponentType::DIODE, "18V") == nullptr);
    CHECK(Core::FindBJTModel(Core::ComponentType::PNP, "2N5089") == nullptr);
    CHECK(Core::FindBJTModel(Core::ComponentType::NPN, "2N5087") == nullptr);
    CHECK(Core::FindJFETModel(Core::ComponentType::PJF, "2N5952") == nullptr);

    // Datasheet validity and ratings
    CHECK(Core::Diode::IsValidParameters(d1n34a->Parameters));
    CHECK(d1n34a->Parameters.BreakdownVoltage == 60.0);
    CHECK(d1n34a->Parameters.MaxForwardCurrent == 0.05);
    CHECK(d1n34a->Parameters.MaxPower == 0.08);
    CHECK(Core::Diode::IsValidParameters(bat41->Parameters));
    CHECK(bat41->Parameters.BreakdownVoltage == 100.0);
    CHECK(bat41->Parameters.MaxForwardCurrent == 0.1);
    CHECK(bat41->Parameters.MaxPower == 0.4);
    CHECK(Core::Diode::IsValidParameters(z18v->Parameters));
    CHECK(z18v->Parameters.BreakdownVoltage == 18.0);
    CHECK(z18v->Parameters.MaxPower == 1.0);
    CHECK(Core::BJT::IsValidParameters(q2n5089->Parameters));
    CHECK(q2n5089->Parameters.MaxCollectorEmitterVoltage == 25.0);
    CHECK(q2n5089->Parameters.MaxCollectorCurrent == 0.05);
    CHECK(q2n5089->Parameters.MaxPower == 0.625);
    CHECK(Core::BJT::IsValidParameters(q2n5087->Parameters));
    CHECK(q2n5087->Parameters.MaxCollectorEmitterVoltage == 50.0);
    CHECK(q2n5087->Parameters.MaxCollectorCurrent == 0.05);
    CHECK(q2n5087->Parameters.MaxPower == 0.625);
    CHECK(Core::JFET::IsValidParameters(j2n5952->Parameters));
    CHECK(j2n5952->Parameters.MaxDrainSourceVoltage == 25.0);
    CHECK(j2n5952->Parameters.MaxPower == 0.31);

    // Schematic JSON round-trip preserves all six model selections
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::DIODE, {0, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("D1");
    static_cast<Core::Diode &>(elements.back()->GetComponent()).SetModel(*d1n34a);
    elements.push_back(GUI::CreateElement(Core::ComponentType::DIODE, {4, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("D2");
    static_cast<Core::Diode &>(elements.back()->GetComponent()).SetModel(*bat41);
    elements.push_back(GUI::CreateElement(Core::ComponentType::ZENER_DIODE, {8, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("DZ1");
    static_cast<Core::Diode &>(elements.back()->GetComponent()).SetModel(*z18v);
    elements.push_back(GUI::CreateElement(Core::ComponentType::NPN, {12, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("Q1");
    static_cast<Core::BJT &>(elements.back()->GetComponent()).SetModel(*q2n5089);
    elements.push_back(GUI::CreateElement(Core::ComponentType::PNP, {16, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("Q2");
    static_cast<Core::BJT &>(elements.back()->GetComponent()).SetModel(*q2n5087);
    elements.push_back(GUI::CreateElement(Core::ComponentType::NJF, {20, 0}, GUI::Rotation::R0));
    elements.back()->GetComponent().SetName("J1");
    static_cast<Core::JFET &>(elements.back()->GetComponent()).SetModel(*j2n5952);

    const std::string json = GUI::SaveSchematic(elements, {}, {}, {});
    const auto loaded = GUI::LoadSchematic(json);
    REQUIRE(loaded.has_value());
    CAPTURE(loaded->Warnings);
    CHECK(loaded->Warnings.empty());
    REQUIRE(loaded->Elements.size() == 6);
    CHECK(std::string_view(static_cast<const Core::Diode &>(loaded->Elements[0]->GetComponent()).GetModelName())
          == "1N34A");
    CHECK(std::string_view(static_cast<const Core::Diode &>(loaded->Elements[1]->GetComponent()).GetModelName())
          == "BAT41");
    CHECK(std::string_view(static_cast<const Core::Diode &>(loaded->Elements[2]->GetComponent()).GetModelName())
          == "18V");
    CHECK(std::string_view(static_cast<const Core::BJT &>(loaded->Elements[3]->GetComponent()).GetModelName())
          == "2N5089");
    CHECK(std::string_view(static_cast<const Core::BJT &>(loaded->Elements[4]->GetComponent()).GetModelName())
          == "2N5087");
    CHECK(std::string_view(static_cast<const Core::JFET &>(loaded->Elements[5]->GetComponent()).GetModelName())
          == "2N5952");
}

TEST_CASE("1N34A, BAT41, and 18V Zener match datasheet forward drops and breakdown voltage in Nodalys",
          "[pedal_catalog]") {
    Core::NodalysBackend backend;
    const Core::DiodeModel *d1n4148 = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N4148");
    const Core::DiodeModel *d1n34a = Core::FindDiodeModel(Core::ComponentType::DIODE, "1N34A");
    const Core::DiodeModel *bat41 = Core::FindDiodeModel(Core::ComponentType::DIODE, "BAT41");
    const Core::DiodeModel *z18v = Core::FindDiodeModel(Core::ComponentType::ZENER_DIODE, "18V");
    REQUIRE(d1n4148 != nullptr);
    REQUIRE(d1n34a != nullptr);
    REQUIRE(bat41 != nullptr);
    REQUIRE(z18v != nullptr);

    const double vf_1n4148_1ma = MeasureDiodeForwardVoltage(backend, *d1n4148, 1e-3);
    const double vf_1n34a_1ma = MeasureDiodeForwardVoltage(backend, *d1n34a, 1e-3);
    const double vf_1n34a_5ma = MeasureDiodeForwardVoltage(backend, *d1n34a, 5e-3);
    const double vf_bat41_1ma = MeasureDiodeForwardVoltage(backend, *bat41, 1e-3);
    const double vf_bat41_200ma = MeasureDiodeForwardVoltage(backend, *bat41, 0.2);

    CAPTURE(vf_1n4148_1ma, vf_1n34a_1ma, vf_1n34a_5ma, vf_bat41_1ma, vf_bat41_200ma);
    CHECK(vf_1n34a_1ma > 0.25);
    CHECK(vf_1n34a_1ma < 0.38);
    CHECK(vf_1n34a_1ma < vf_1n4148_1ma);
    CHECK(vf_1n34a_5ma > 0.50);
    CHECK(vf_1n34a_5ma < 0.70);

    CHECK(vf_bat41_1ma > 0.25);
    CHECK(vf_bat41_1ma < 0.45);
    CHECK(vf_bat41_1ma < vf_1n4148_1ma);
    CHECK(vf_bat41_200ma < 1.0);

    // 18V Zener driven in reverse breakdown at 5 mA regulates cleanly around 18 V
    Core::CurrentSource iz_source;
    iz_source.SetName("Iz");
    iz_source.SetValue(5e-3);
    Core::Diode zener(Core::ComponentType::ZENER_DIODE);
    zener.SetName("DZ1");
    zener.SetModel(*z18v);
    Core::Ground ground;

    Core::Circuit zener_circuit;
    zener_circuit.Add(iz_source, {0, 1});
    // Anode at ground, cathode at node 1 so positive source current reverse-biases the Zener
    zener_circuit.Add(zener, {0, 1});
    zener_circuit.Add(ground, {0});

    const Core::OperatingPointRun zener_run = backend.RunOperatingPoint(zener_circuit, std::nullopt, false);
    REQUIRE(zener_run.Result.has_value());
    const double vz_5ma = zener_run.Result->NodeVoltages[1];
    CAPTURE(vz_5ma);
    CHECK_THAT(vz_5ma, WithinAbs(18.0, 0.25));
}

TEST_CASE("2N5089, 2N5087, and 2N5952 match datasheet gain, IDSS, and pinch-off in Nodalys", "[pedal_catalog]") {
    Core::NodalysBackend backend;
    const Core::BJTModel *q2n5089 = Core::FindBJTModel(Core::ComponentType::NPN, "2N5089");
    const Core::BJTModel *q2n5087 = Core::FindBJTModel(Core::ComponentType::PNP, "2N5087");
    const Core::JFETModel *j2n5952 = Core::FindJFETModel(Core::ComponentType::NJF, "2N5952");
    REQUIRE(q2n5089 != nullptr);
    REQUIRE(q2n5087 != nullptr);
    REQUIRE(j2n5952 != nullptr);

    // 2N5089 NPN at IC ~ 1 mA, VCE = 5 V via a 1.35 uA base current source
    {
        Core::VoltageSource vce;
        vce.SetName("Vce");
        vce.SetValue(5.0);
        Core::CurrentSource ib;
        ib.SetName("Ib");
        ib.SetValue(1.35e-6);
        Core::BJT q1(Core::ComponentType::NPN);
        q1.SetName("Q1");
        q1.SetModel(*q2n5089);
        Core::Ground ground;

        Core::Circuit circuit;
        circuit.Add(vce, {1, 0});
        circuit.Add(ib, {0, 2});
        circuit.Add(q1, {1, 2, 0});
        circuit.Add(ground, {0});

        const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
        REQUIRE(run.Result.has_value());
        const double ic = CurrentOf(*run.Result, "Q1.C");
        const double hfe = ic / 1.35e-6;
        CAPTURE(ic, hfe);
        CHECK(ic > 0.5e-3);
        CHECK(ic < 2.0e-3);
        CHECK(hfe >= 450.0);
        CHECK(hfe <= 1800.0);
    }

    // 2N5087 PNP at IC ~ 1 mA, VCE = -5 V via a 2.2 uA base current drawn out of the base
    {
        Core::VoltageSource vce;
        vce.SetName("Vce");
        vce.SetValue(5.0);
        Core::CurrentSource ib;
        ib.SetName("Ib");
        ib.SetValue(2.2e-6);
        Core::BJT q1(Core::ComponentType::PNP);
        q1.SetName("Q1");
        q1.SetModel(*q2n5087);
        Core::Ground ground;

        Core::Circuit circuit;
        // Emitter at +5 V (node 1), collector at ground (node 0), current pulled from base (node 2) to ground
        circuit.Add(vce, {1, 0});
        circuit.Add(ib, {2, 0});
        circuit.Add(q1, {0, 2, 1});
        circuit.Add(ground, {0});

        const Core::OperatingPointRun run = backend.RunOperatingPoint(circuit, std::nullopt, false);
        REQUIRE(run.Result.has_value());
        const double ic = -CurrentOf(*run.Result, "Q1.C");
        const double hfe = ic / 2.2e-6;
        CAPTURE(ic, hfe);
        CHECK(ic > 0.5e-3);
        CHECK(ic < 2.0e-3);
        CHECK(hfe >= 250.0);
        CHECK(hfe <= 800.0);
    }

    // 2N5952 IDSS at VGS = 0 V, VDS = 10 V and pinch-off at VGS = -3.0 V < VTO (-2.3 V)
    {
        Core::VoltageSource vdd;
        vdd.SetName("Vdd");
        vdd.SetValue(10.0);
        Core::JFET jfet(Core::ComponentType::NJF);
        jfet.SetName("J1");
        jfet.SetModel(*j2n5952);
        Core::Ground ground;

        Core::Circuit idss_circuit;
        idss_circuit.Add(vdd, {1, 0});
        idss_circuit.Add(jfet, {1, 0, 0});
        idss_circuit.Add(ground, {0});

        const Core::OperatingPointRun idss_run = backend.RunOperatingPoint(idss_circuit, std::nullopt, false);
        REQUIRE(idss_run.Result.has_value());
        const double idss = CurrentOf(*idss_run.Result, "J1.D");
        CAPTURE(idss);
        CHECK(idss > 4.0e-3);
        CHECK(idss < 8.0e-3);

        Core::VoltageSource vgs;
        vgs.SetName("Vgs");
        vgs.SetValue(-3.0);
        Core::Circuit pinchoff_circuit;
        pinchoff_circuit.Add(vdd, {1, 0});
        pinchoff_circuit.Add(vgs, {2, 0});
        pinchoff_circuit.Add(jfet, {1, 2, 0});
        pinchoff_circuit.Add(ground, {0});

        const Core::OperatingPointRun pinchoff_run = backend.RunOperatingPoint(pinchoff_circuit, std::nullopt, false);
        REQUIRE(pinchoff_run.Result.has_value());
        const double id_off = CurrentOf(*pinchoff_run.Result, "J1.D");
        CAPTURE(id_off);
        CHECK(std::abs(id_off) < 1e-9);
    }
}
