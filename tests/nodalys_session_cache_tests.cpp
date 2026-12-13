/**
 * @file    nodalys_session_cache_tests.cpp
 * @brief   Tests that the Nodalys backend keeps its compiled model across runs, reusing it on value-only changes and
 *          rebuilding it on anything else, and that a warm re-run reports the warm start.
 */

#include "backends/nodalys/nodalys_backend.h"
#include "backends/nodalys/session_cache.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/switch.h"
#include "circuit/components/voltage_source.h"
#include "simulation/simulation_backend.h"
#include "test_printers.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cstddef>
#include <optional>
#include <string>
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

TEST_CASE("The session cache rebuilds when a value the model cannot take changes", "[session_cache]") {
    Core::VoltageSource supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    Core::Resistor series;
    series.SetName("R1");
    series.SetValue(1e3);
    Core::Capacitor shunt;
    shunt.SetName("C1");
    shunt.SetValue(1e-6);
    Core::Ground reference;
    Core::Circuit circuit;
    circuit.Add(supply, {1, 0});
    circuit.Add(series, {1, 2});
    circuit.Add(shunt, {2, 0});
    circuit.Add(reference, {0});

    Core::NodalysSessionCache cache;
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    shunt.SetValue(2e-6);
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 2);
    CHECK(cache.GetReuseCount() == 0);

    supply.SetValue(6.0);
    REQUIRE(cache.Acquire(circuit, std::nullopt).has_value());
    CHECK(cache.GetRebuildCount() == 3);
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
