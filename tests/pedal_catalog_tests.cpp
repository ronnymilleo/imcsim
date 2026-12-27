/**
 * @file    pedal_catalog_tests.cpp
 * @brief   Tests for the guitar-pedal op-amp, BJT, JFET, and diode catalog models added for analog chorus/delay runs.
 */

#include "backends/nodalys/nodalys_backend.h"
#include "circuit/circuit.h"
#include "circuit/components/bjt.h"
#include "circuit/components/diode.h"
#include "circuit/components/ground.h"
#include "circuit/components/jfet.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/resistor.h"
#include "circuit/components/vcc.h"
#include "circuit/components/voltage_source.h"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <optional>
#include <string_view>

namespace {

using Catch::Matchers::WithinAbs;

constexpr auto PEDAL_OP_AMPS = std::to_array<std::string_view>({"OPA2134", "JRC4558", "TL062", "TL022"});
constexpr auto PEDAL_BJTS =
    std::to_array<std::string_view>({"2N5088", "BC549C", "2SC732", "2SC945", "2SC2240", "2SC1815"});
constexpr auto PEDAL_PNP_BJTS = std::to_array<std::string_view>({"2SA733", "2SA1015"});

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
