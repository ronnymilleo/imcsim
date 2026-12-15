/**
 * @file    nodalys_session_cache_tests.cpp
 * @brief   Tests that the Nodalys backend keeps its compiled model across runs, reusing it on value-only changes and
 *          rebuilding it on anything else, and that a warm re-run reports the warm start.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/nodalys_backend.h"
#include "backends/nodalys/session_cache.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/diode.h"
#include "circuit/components/ground.h"
#include "circuit/components/igbt.h"
#include "circuit/components/inductor.h"
#include "circuit/components/logic_input.h"
#include "circuit/components/logic_part.h"
#include "circuit/components/mosfet.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/resistor.h"
#include "circuit/components/switch.h"
#include "circuit/components/voltage_source.h"
#include "simulation/live_change.h"
#include "simulation/simulation_backend.h"
#include "test_printers.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cstddef>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace {

/// A source driving two resistors to ground, the simplest circuit with a value to change.
struct Divider {
    Core::VoltageSource Supply;
    Core::Resistor Top;
    Core::Resistor Bottom;
    Core::Ground Reference;
    Core::Circuit Circuit;

    Divider() {
        Supply.SetName("V1");
        Supply.SetValue(10.0);
        Top.SetName("R1");
        Top.SetValue(1e3);
        Bottom.SetName("R2");
        Bottom.SetValue(3e3);
        Circuit.Add(Supply, {1, 0});
        Circuit.Add(Top, {1, 2});
        Circuit.Add(Bottom, {2, 0});
        Circuit.Add(Reference, {0});
    }
};

bool HasMessage(const std::vector<Core::SimulatorMessage> &messages, const std::string &text) {
    for (const Core::SimulatorMessage &message : messages) {
        if (message.Text == text) {
            return true;
        }
    }
    return false;
}

} // namespace

TEST_CASE("The session cache reuses the kept model when only a resistor value changes", "[session_cache]") {
    Divider divider;
    Core::NodalysSessionCache cache;
    const auto first = cache.Acquire(divider.Circuit, std::nullopt);
    REQUIRE(first.has_value());
    CHECK(cache.GetRebuildCount() == 1);

    divider.Top.SetValue(2e3);
    const auto second = cache.Acquire(divider.Circuit, std::nullopt);
    REQUIRE(second.has_value());
    CHECK(*second == *first);
    CHECK(cache.GetReuseCount() == 1);
    CHECK(cache.GetRebuildCount() == 1);

    // The reused model carries the new value: the operating point follows it
    const auto point = (*second)->ComputeOperatingPoint();
    REQUIRE(point.has_value());
    CHECK_THAT(point->NodeVoltages[2], Catch::Matchers::WithinAbs(10.0 * 3e3 / (2e3 + 3e3), 1e-6));
}

TEST_CASE("The session cache reuses the kept model when a switch changes state", "[session_cache]") {
    Core::VoltageSource supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    Core::Switch contact(Core::ComponentType::SWITCH);
    contact.SetName("SW1");
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(1e3);
    Core::Ground reference;
    Core::Circuit circuit;
    circuit.Add(supply, {1, 0});
    circuit.Add(contact, {1, 2});
    circuit.Add(load, {2, 0});
    circuit.Add(reference, {0});

    Core::NodalysSessionCache cache;
    const auto first = cache.Acquire(circuit, std::nullopt);
    REQUIRE(first.has_value());
    contact.SetClosed(true);
    const auto second = cache.Acquire(circuit, std::nullopt);
    REQUIRE(second.has_value());
    CHECK(*second == *first);
    CHECK(cache.GetReuseCount() == 1);
    const auto point = (*second)->ComputeOperatingPoint();
    REQUIRE(point.has_value());
    CHECK_THAT(point->NodeVoltages[2], Catch::Matchers::WithinAbs(5.0, 1e-3));
}

TEST_CASE("The session cache rebuilds when the topology changes", "[session_cache]") {
    Divider divider;
    Core::NodalysSessionCache cache;
    const auto first = cache.Acquire(divider.Circuit, std::nullopt);
    REQUIRE(first.has_value());

    Core::Resistor extra;
    extra.SetName("R3");
    extra.SetValue(1e3);
    divider.Circuit.Add(extra, {2, 0});
    const auto second = cache.Acquire(divider.Circuit, std::nullopt);
    REQUIRE(second.has_value());
    CHECK(cache.GetRebuildCount() == 2);
    CHECK(cache.GetReuseCount() == 0);
}

TEST_CASE("The session cache reuses the kept model when a capacitor, inductor or DC source value changes",
          "[session_cache]") {
    Core::VoltageSource supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    Core::Resistor series;
    series.SetName("R1");
    series.SetValue(1e3);
    Core::Capacitor shunt;
    shunt.SetName("C1");
    shunt.SetValue(1e-6);
    Core::Inductor coil;
    coil.SetName("L1");
    coil.SetValue(1e-3);
    Core::Ground reference;
    Core::Circuit circuit;
    circuit.Add(supply, {1, 0});
    circuit.Add(series, {1, 2});
    circuit.Add(shunt, {2, 0});
    circuit.Add(coil, {2, 0});
    circuit.Add(reference, {0});

    Core::NodalysSessionCache cache;
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    shunt.SetValue(2e-6);
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    coil.SetValue(2e-3);
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    supply.SetValue(6.0);
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 1);
    CHECK(cache.GetReuseCount() == 3);
}

TEST_CASE("The session cache rebuilds when a value the model cannot take changes", "[session_cache]") {
    Core::VoltageSource supply;
    supply.SetName("V1");
    supply.SetSourceType(Core::Source::SourceType::AC);
    supply.SetAC({.Amplitude = 1.0, .Frequency = 1e3, .Offset = 0.0, .Magnitude = 1.0});
    Core::Resistor series;
    series.SetName("R1");
    series.SetValue(1e3);
    Core::Ground reference;
    Core::Circuit circuit;
    circuit.Add(supply, {1, 0});
    circuit.Add(series, {1, 0});
    circuit.Add(reference, {0});

    Core::NodalysSessionCache cache;
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    // The AC magnitude is not the DC value the model can take, so the session rebuilds
    supply.SetAC({.Amplitude = 1.0, .Frequency = 1e3, .Offset = 0.0, .Magnitude = 2.0});
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 2);
    CHECK(cache.GetReuseCount() == 0);
}

TEST_CASE("The session cache rebuilds when a reusable part is rewired", "[session_cache]") {
    Divider divider;
    Core::NodalysSessionCache cache;
    REQUIRE(cache.Acquire(divider.Circuit, std::nullopt).has_value());

    // R2 keeps its name, value and line position but moves to another node: only a non-value token differs
    Core::Circuit rewired;
    rewired.Add(divider.Supply, {1, 0});
    rewired.Add(divider.Top, {1, 2});
    rewired.Add(divider.Bottom, {1, 0});
    rewired.Add(divider.Reference, {0});
    const auto second = cache.Acquire(rewired, std::nullopt);
    REQUIRE(second.has_value());
    CHECK(cache.GetRebuildCount() == 2);
    CHECK(cache.GetReuseCount() == 0);
}

TEST_CASE("The session cache rebuilds when the run temperature changes", "[session_cache]") {
    Divider divider;
    Core::NodalysSessionCache cache;
    REQUIRE(cache.Acquire(divider.Circuit, std::nullopt).has_value());
    REQUIRE(cache.Acquire(divider.Circuit, 50.0).has_value());
    CHECK(cache.GetRebuildCount() == 2);
    CHECK(cache.GetReuseCount() == 0);
}

TEST_CASE("A warm operating point re-run through the backend reports the warm start", "[session_cache]") {
    Divider divider;
    Core::NodalysBackend backend;
    const Core::OperatingPointRun first = backend.RunOperatingPoint(divider.Circuit, std::nullopt, true);
    REQUIRE(first.Result.has_value());
    CHECK_FALSE(HasMessage(first.Messages, "nodalys: live session warm-started from the previous solution"));

    divider.Top.SetValue(2e3);
    const Core::OperatingPointRun second = backend.RunOperatingPoint(divider.Circuit, std::nullopt, true);
    REQUIRE(second.Result.has_value());
    CHECK(HasMessage(second.Messages, "nodalys: live session warm-started from the previous solution"));
    CHECK_THAT(second.Result->NodeVoltages[2], Catch::Matchers::WithinAbs(10.0 * 3e3 / (2e3 + 3e3), 1e-6));
}

TEST_CASE("The backend's DC and AC re-runs seed from the kept solution", "[session_cache]") {
    Divider divider;
    Core::NodalysBackend backend;
    REQUIRE(backend.RunOperatingPoint(divider.Circuit, std::nullopt, true).Result.has_value());
    const Core::DCSweepSettings dc{.Swept = {.Source = "V1", .Start = 0.0, .Stop = 5.0, .Step = 1.0}};
    REQUIRE(backend.RunDCSweep(divider.Circuit, dc, std::nullopt, {}, true).Result.has_value());
    divider.Top.SetValue(2e3);
    const Core::DCSweepRun warm_dc = backend.RunDCSweep(divider.Circuit, dc, std::nullopt, {}, true);
    REQUIRE(warm_dc.Result.has_value());
    CHECK(HasMessage(warm_dc.Messages, "nodalys: live session seeded the DC sweep from the previous solution"));
    // The sweep brought the source back: the operating point still matches the circuit as it stands
    const Core::OperatingPointRun after = backend.RunOperatingPoint(divider.Circuit, std::nullopt, true);
    REQUIRE(after.Result.has_value());
    CHECK_THAT(after.Result->NodeVoltages[1], Catch::Matchers::WithinAbs(10.0, 1e-6));

    Core::VoltageSource ac_supply;
    ac_supply.SetName("V1");
    ac_supply.SetSourceType(Core::Source::SourceType::AC);
    ac_supply.SetAC({.Amplitude = 1.0, .Frequency = 1e3, .Offset = 0.0, .Magnitude = 1.0});
    Core::Resistor top;
    top.SetName("R1");
    top.SetValue(1e3);
    Core::Capacitor shunt;
    shunt.SetName("C1");
    shunt.SetValue(1e-6);
    Core::Ground reference;
    Core::Circuit ac_circuit;
    ac_circuit.Add(ac_supply, {1, 0});
    ac_circuit.Add(top, {1, 2});
    ac_circuit.Add(shunt, {2, 0});
    ac_circuit.Add(reference, {0});
    const Core::ACSweepSettings ac{.StartFrequency = 10.0, .StopFrequency = 100e3, .PointsPerDecade = 10};
    REQUIRE(backend.RunOperatingPoint(ac_circuit, std::nullopt, true).Result.has_value());
    REQUIRE(backend.RunACSweep(ac_circuit, ac, std::nullopt, {}, true).Result.has_value());
    top.SetValue(2e3);
    const Core::ACSweepRun warm_ac = backend.RunACSweep(ac_circuit, ac, std::nullopt, {}, true);
    REQUIRE(warm_ac.Result.has_value());
    CHECK(HasMessage(warm_ac.Messages, "nodalys: live session seeded the AC sweep from the previous solution"));
}

TEST_CASE("Default runs stay cold, so batch draws never depend on the order they run in", "[session_cache]") {
    Divider divider;
    Core::NodalysBackend backend;
    const Core::OperatingPointRun first = backend.RunOperatingPoint(divider.Circuit, std::nullopt, false);
    REQUIRE(first.Result.has_value());
    CHECK_FALSE(HasMessage(first.Messages, "nodalys: live session warm-started from the previous solution"));

    divider.Top.SetValue(2e3);
    const Core::OperatingPointRun second = backend.RunOperatingPoint(divider.Circuit, std::nullopt, false);
    REQUIRE(second.Result.has_value());
    CHECK_FALSE(HasMessage(second.Messages, "nodalys: live session warm-started from the previous solution"));
    CHECK_THAT(second.Result->NodeVoltages[2], Catch::Matchers::WithinAbs(10.0 * 3e3 / (2e3 + 3e3), 1e-6));
}

TEST_CASE("A cold re-run on the kept model is bitwise the one a fresh compile finds", "[session_cache]") {
    Divider divider;
    Core::NodalysBackend backend;
    REQUIRE(backend.RunOperatingPoint(divider.Circuit, std::nullopt, false).Result.has_value());
    divider.Top.SetValue(2.2e3);
    const Core::OperatingPointRun reused = backend.RunOperatingPoint(divider.Circuit, std::nullopt, false);
    REQUIRE(reused.Result.has_value());
    CHECK_FALSE(HasMessage(reused.Messages, "nodalys: live session warm-started from the previous solution"));

    // A fresh thread keeps no model, so it compiles the same circuit from scratch
    Core::OperatingPointRun fresh;
    std::thread worker([&] { fresh = backend.RunOperatingPoint(divider.Circuit, std::nullopt, false); });
    worker.join();
    REQUIRE(fresh.Result.has_value());
    CHECK(reused.Result->NodeVoltages == fresh.Result->NodeVoltages);
    REQUIRE(reused.Result->Currents.size() == fresh.Result->Currents.size());
    for (std::size_t index = 0; index < reused.Result->Currents.size(); ++index) {
        CHECK(reused.Result->Currents[index].Name == fresh.Result->Currents[index].Name);
        CHECK(reused.Result->Currents[index].Current == fresh.Result->Currents[index].Current);
    }
}

TEST_CASE("Cold runs of one thread reuse its kept model, and the counts tell reuse from rebuild", "[session_cache]") {
    Divider divider;
    Core::NodalysBackend backend;
    const std::size_t reuses_before = backend.GetColdReuseCount();
    const std::size_t rebuilds_before = backend.GetColdRebuildCount();
    for (int step = 0; step < 4; ++step) {
        divider.Top.SetValue(1e3 + 100.0 * step);
        REQUIRE(backend.RunOperatingPoint(divider.Circuit, std::nullopt, false).Result.has_value());
    }
    // The first run may reuse a model an earlier test left on this thread, since only a value changes; at most one
    // run compiles, and the rest reuse
    const std::size_t rebuilds = backend.GetColdRebuildCount() - rebuilds_before;
    const std::size_t reuses = backend.GetColdReuseCount() - reuses_before;
    CHECK(rebuilds + reuses == 4);
    CHECK(reuses >= 3);
}

TEST_CASE("A cache reuses a circuit with a diode when only a value changes, and rebuilds on a model edit",
          "[session_cache]") {
    Core::VoltageSource supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    Core::Resistor series;
    series.SetName("R1");
    series.SetValue(1e3);
    Core::Diode shunt(Core::ComponentType::DIODE);
    shunt.SetName("D1");
    Core::Ground reference;
    Core::Circuit circuit;
    circuit.Add(supply, {1, 0});
    circuit.Add(series, {1, 2});
    circuit.Add(shunt, {2, 0});
    circuit.Add(reference, {0});

    // The netlist carries the whole diode model, so a value-only change reuses even with a model part present
    Core::NodalysSessionCache cache;
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    series.SetValue(2e3);
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetReuseCount() == 1);
    CHECK(cache.GetRebuildCount() == 1);

    // A figure of the diode model is compile-relevant, so editing it rebuilds instead of serving a stale model
    Core::DiodeParameters figures = shunt.GetParameters();
    figures.SaturationCurrent *= 10.0;
    shunt.SetCustomParameters(figures);
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 2);
    CHECK(cache.GetReuseCount() == 1);
}

TEST_CASE("Cold runs of a circuit with a diode reuse the kept model when only a value changes", "[session_cache]") {
    Core::VoltageSource supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    Core::Resistor series;
    series.SetName("R1");
    series.SetValue(1e3);
    Core::Diode shunt(Core::ComponentType::DIODE);
    shunt.SetName("D1");
    Core::Ground reference;
    Core::Circuit circuit;
    circuit.Add(supply, {1, 0});
    circuit.Add(series, {1, 2});
    circuit.Add(shunt, {2, 0});
    circuit.Add(reference, {0});

    Core::NodalysBackend backend;
    const std::size_t rebuilds_before = backend.GetColdRebuildCount();
    const std::size_t reuses_before = backend.GetColdReuseCount();
    REQUIRE(backend.RunOperatingPoint(circuit, std::nullopt, false).Result.has_value());
    REQUIRE(backend.RunOperatingPoint(circuit, std::nullopt, false).Result.has_value());
    series.SetValue(2e3);
    REQUIRE(backend.RunOperatingPoint(circuit, std::nullopt, false).Result.has_value());
    // The first run may reuse a model an earlier test left on this thread; at most one run compiles, the rest reuse
    const std::size_t rebuilds = backend.GetColdRebuildCount() - rebuilds_before;
    const std::size_t reuses = backend.GetColdReuseCount() - reuses_before;
    CHECK(rebuilds + reuses == 3);
    CHECK(reuses >= 2);
}

TEST_CASE("An IGBT co-packaged diode forward-voltage edit rebuilds the session instead of serving a stale model",
          "[session_cache]") {
    Core::VoltageSource supply;
    supply.SetName("V1");
    supply.SetValue(20.0);
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(1.27);
    Core::IGBT part;
    part.SetName("Q1");
    Core::VoltageSource gate;
    gate.SetName("Vg");
    gate.SetValue(15.0);
    Core::Ground reference;
    Core::Circuit circuit;
    circuit.Add(supply, {1, 0});
    circuit.Add(load, {1, 2});
    circuit.Add(part, {2, 3, 0});
    circuit.Add(gate, {3, 0});
    circuit.Add(reference, {0});

    Core::NodalysSessionCache cache;
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 1);

    // The forward voltage of the co-packaged diode is a figure the netlist now carries, so an edit rebuilds
    Core::IGBTParameters figures = part.GetParameters();
    figures.DiodeForwardVoltage = 2.5;
    part.SetCustomParameters(figures);
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 2);
    CHECK(cache.GetReuseCount() == 0);

    // A value-only edit on the same circuit still reuses
    load.SetValue(2.0);
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetReuseCount() == 1);
    CHECK(cache.GetRebuildCount() == 2);
}

TEST_CASE("A MOSFET body-diode edit rebuilds the session instead of serving a stale model", "[session_cache]") {
    Core::VoltageSource supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(1e3);
    Core::MOSFET part(Core::ComponentType::NMOS);
    part.SetName("M1");
    Core::Ground reference;
    Core::Circuit circuit;
    circuit.Add(supply, {1, 0});
    circuit.Add(load, {1, 2});
    circuit.Add(part, {2, 1, 0});
    circuit.Add(reference, {0});

    Core::NodalysSessionCache cache;
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 1);

    // The emission coefficient of the body diode has no level 1 parameter, but the netlist now carries it
    Core::MOSFETParameters figures = part.GetParameters();
    figures.BodyEmissionCoefficient = 1.3;
    part.SetCustomParameters(figures);
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 2);
    CHECK(cache.GetReuseCount() == 0);

    // A value-only edit on the same circuit still reuses
    load.SetValue(2e3);
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetReuseCount() == 1);
    CHECK(cache.GetRebuildCount() == 2);
}

TEST_CASE("A potentiometer wiper edit near the track end reuses the session and matches a cold run",
          "[session_cache]") {
    Core::VoltageSource supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    Core::Potentiometer pot;
    pot.SetName("RV1");
    pot.SetValue(100.0);
    pot.SetWiper(1e-6);
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(1e3);
    Core::Ground reference;
    Core::Circuit circuit;
    circuit.Add(supply, {1, 0});
    circuit.Add(pot, {1, 0, 2});
    circuit.Add(load, {2, 0});
    circuit.Add(reference, {0});

    Core::NodalysSessionCache cache;
    const auto first = cache.Acquire(circuit, std::nullopt);
    REQUIRE(first.has_value());
    CHECK(cache.GetRebuildCount() == 1);

    // Both track resistances clamp to 1 mOhm in the SPICE netlist, so only the metadata comment changes
    pot.SetWiper(5e-6);
    const auto second = cache.Acquire(circuit, std::nullopt);
    REQUIRE(second.has_value());
    CHECK(*second == *first);
    CHECK(cache.GetRebuildCount() == 1);
    CHECK(cache.GetReuseCount() == 1);

    const auto reused_op = (*second)->ComputeOperatingPoint();
    REQUIRE(reused_op.has_value());
    Core::NodalysSessionCache cold_cache;
    const auto cold_session = cold_cache.Acquire(circuit, std::nullopt);
    REQUIRE(cold_session.has_value());
    const auto cold_op = (*cold_session)->ComputeOperatingPoint();
    REQUIRE(cold_op.has_value());
    CHECK_THAT(reused_op->NodeVoltages[2], Catch::Matchers::WithinAbs(cold_op->NodeVoltages[2], 1e-12));
}

TEST_CASE("Potentiometer wiper and resistance edits reuse the kept session, while rewiring rebuilds",
          "[session_cache]") {
    Core::VoltageSource supply;
    supply.SetName("V1");
    supply.SetValue(10.0);
    Core::Potentiometer pot;
    pot.SetName("RV1");
    pot.SetValue(10e3);
    pot.SetWiper(0.5);
    Core::Ground reference;
    Core::Circuit circuit;
    circuit.Add(supply, {1, 0});
    circuit.Add(pot, {1, 0, 2});
    circuit.Add(reference, {0});

    Core::NodalysSessionCache cache;
    const auto first = cache.Acquire(circuit, std::nullopt);
    REQUIRE(first.has_value());
    CHECK(cache.GetRebuildCount() == 1);

    pot.SetWiper(0.25);
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 1);
    CHECK(cache.GetReuseCount() == 1);

    const auto wiper_op = (*first)->ComputeOperatingPoint();
    REQUIRE(wiper_op.has_value());
    CHECK_THAT(wiper_op->NodeVoltages[2], Catch::Matchers::WithinAbs(7.5, 1e-6));

    pot.SetValue(20e3);
    pot.SetWiper(0.8);
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 1);
    CHECK(cache.GetReuseCount() == 2);

    const auto value_op = (*first)->ComputeOperatingPoint();
    REQUIRE(value_op.has_value());
    CHECK_THAT(value_op->NodeVoltages[2], Catch::Matchers::WithinAbs(2.0, 1e-6));

    // Rewiring the potentiometer flips terminals 1 and 2 and must rebuild the session
    Core::Circuit rewired;
    rewired.Add(supply, {1, 0});
    rewired.Add(pot, {0, 1, 2});
    rewired.Add(reference, {0});
    REQUIRE(cache.Acquire(rewired, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 2);
    CHECK(cache.GetReuseCount() == 2);
}

TEST_CASE("A logic gate output-stage edit rebuilds the session", "[session_cache]") {
    Core::LogicInput input;
    input.SetName("VIN");
    input.SetHigh(true);
    Core::LogicPart gate(Core::ComponentType::NOT);
    gate.SetName("U1");
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(1e3);
    Core::Ground reference;
    Core::Circuit circuit;
    circuit.Add(input, {1});
    circuit.Add(gate, {1, 2});
    circuit.Add(load, {2, 0});
    circuit.Add(reference, {0});

    Core::NodalysSessionCache cache;
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 1);

    // The output stage is a figure the netlist now carries, so switching to open-drain rebuilds
    Core::LogicParameters parameters = gate.GetParameters();
    parameters.OutputMode = Core::LogicOutputMode::OPEN_DRAIN;
    gate.SetParameters(parameters);
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 2);
    CHECK(cache.GetReuseCount() == 0);
}

TEST_CASE("A native operating point carries its Newton trace, and ngspice carries none", "[session_cache]") {
    Divider divider;
    Core::NodalysBackend nodalys;
    const Core::OperatingPointRun native = nodalys.RunOperatingPoint(divider.Circuit, std::nullopt, false);
    REQUIRE(native.Result.has_value());
    CHECK_FALSE(native.Result->NewtonTrace.empty());
    CHECK(native.Result->NewtonTrace.back().Residual <= 1.0);

    Core::NgspiceBackend ngspice;
    const Core::OperatingPointRun spice = ngspice.RunOperatingPoint(divider.Circuit, std::nullopt, false);
    REQUIRE(spice.Result.has_value());
    CHECK(spice.Result->NewtonTrace.empty());
}

TEST_CASE("NodalysBackend::RunTransient warm-reuses its kept model and cold-reuses per-thread models",
          "[session_cache]") {
    Core::VoltageSource supply;
    supply.SetName("V1");
    supply.SetValue(10.0);
    Core::Potentiometer pot;
    pot.SetName("RV1");
    pot.SetValue(10e3);
    pot.SetWiper(0.5);
    Core::Capacitor shunt;
    shunt.SetName("C1");
    shunt.SetValue(0.1e-6);
    Core::Ground reference;
    Core::Circuit circuit;
    circuit.Add(supply, {1, 0});
    circuit.Add(pot, {1, 0, 2});
    circuit.Add(shunt, {2, 0});
    circuit.Add(reference, {0});

    const Core::TransientSettings settings{.StopTime = 10e-3, .TimeStep = 50e-6};
    Core::NodalysBackend backend;

    // Warm interactive transient seeds from kept OP without leaving LastSolution dirty
    REQUIRE(backend.RunOperatingPoint(circuit, std::nullopt, true).Result.has_value());
    pot.SetWiper(0.2);
    const Core::TransientRun warm_run = backend.RunTransient(circuit, settings, std::nullopt, {}, true);
    REQUIRE(warm_run.Result.has_value());
    CHECK(HasMessage(warm_run.Messages, "nodalys: live session seeded the transient from the previous solution"));
    CHECK_THAT(warm_run.Result->NodeVoltages[2].back(), Catch::Matchers::WithinAbs(8.0, 1e-2));

    // Mid-run live changes during a warm transient take effect and restore the kept model for the next run
    Core::RunControl control;
    bool sent = false;
    Core::RunMonitor monitor{.Control = &control,
                             .OnChunk =
                                 [&](const Core::Transient &chunk) {
                                     if (!sent && chunk.Times.back() > 2e-3) {
                                         sent = true;
                                         pot.SetWiper(0.8);
                                         control.SendChanges(Core::DescribeLiveChange(pot));
                                     }
                                 },
                             .LivePace = settings.StopTime / 0.3};
    pot.SetWiper(0.5);
    const Core::TransientRun live_run = backend.RunTransient(circuit, settings, std::nullopt, monitor, true);
    REQUIRE(live_run.Result.has_value());
    REQUIRE(sent);
    CHECK_THAT(live_run.Result->NodeVoltages[2].back(), Catch::Matchers::WithinAbs(2.0, 0.05));

    // Reverting circuit wiper to 0.5 runs cleanly against the restored kept session
    pot.SetWiper(0.5);
    const Core::TransientRun restored_run = backend.RunTransient(circuit, settings, std::nullopt, {}, true);
    REQUIRE(restored_run.Result.has_value());
    CHECK_THAT(restored_run.Result->NodeVoltages[2].back(), Catch::Matchers::WithinAbs(5.0, 1e-2));

    // Cold batch transients reuse the thread-local ColdSessionCache without warm-seeding
    const std::size_t cold_rebuilds_before = backend.GetColdRebuildCount();
    const std::size_t cold_reuses_before = backend.GetColdReuseCount();
    const Core::TransientRun cold_first = backend.RunTransient(circuit, settings, std::nullopt, {}, false);
    pot.SetWiper(0.3);
    const Core::TransientRun cold_second = backend.RunTransient(circuit, settings, std::nullopt, {}, false);
    REQUIRE(cold_first.Result.has_value());
    REQUIRE(cold_second.Result.has_value());
    CHECK_FALSE(
        HasMessage(cold_first.Messages, "nodalys: live session seeded the transient from the previous solution"));
    CHECK_FALSE(
        HasMessage(cold_second.Messages, "nodalys: live session seeded the transient from the previous solution"));
    const std::size_t cold_rebuilds = backend.GetColdRebuildCount() - cold_rebuilds_before;
    const std::size_t cold_reuses = backend.GetColdReuseCount() - cold_reuses_before;
    CHECK(cold_rebuilds + cold_reuses == 2);
    CHECK(cold_reuses >= 1);
}

TEST_CASE("Switching a diode between Real and Ideal rebuilds the session cache", "[session_cache][fidelity]") {
    Core::VoltageSource supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    Core::Resistor series;
    series.SetName("R1");
    series.SetValue(1e3);
    Core::Diode diode(Core::ComponentType::DIODE);
    diode.SetName("D1");
    diode.SetCustomParameters({.EmissionCoefficient = 0.05, .BreakdownVoltage = 1e6});
    Core::Ground reference;
    Core::Circuit circuit;
    circuit.Add(supply, {1, 0});
    circuit.Add(series, {1, 2});
    circuit.Add(diode, {2, 0});
    circuit.Add(reference, {0});

    Core::NodalysSessionCache cache;
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 1);

    // Even when custom parameters match the idealized parameters, toggling Ideal rebuilds the session
    diode.SetFidelity(Core::ComponentFidelity::IDEAL);
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 2);
    CHECK(cache.GetReuseCount() == 0);

    diode.SetFidelity(Core::ComponentFidelity::REAL);
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 3);
    CHECK(cache.GetReuseCount() == 0);
}
