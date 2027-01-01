/**
 * @file    check_transient_tests.cpp
 * @brief   Tests for the checks of the settings of a transient, with the steps its noise and random sources add.
 */

#include "check_fixtures.h"
#include "circuit/components/bbd.h"
#include "circuit/components/resistor.h"
#include "circuit/components/subcircuit.h"
#include "circuit/components/voltage_source.h"
#include "circuit/subcircuit.h"
#include "simulation/check_transient.h"
#include "simulation/circuit_checks.h"
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <memory>

TEST_CASE("The clock bleed advisory uses the fastest enabled internal VCO in instantiated blocks",
          "[check_transient][bbd]") {
    constexpr Core::TransientSettings SETTINGS{.StopTime = 1e-3, .TimeStep = 10e-6};
    Core::Bbd slower;
    slower.SetName("Uslow");
    Core::Bbd faster;
    faster.SetName("Ufast");
    Core::BbdParameters parameters = faster.GetParameters();
    parameters.MinClockHz = 40e3;
    parameters.MaxClockHz = 400e3;
    parameters.ClockFeedthroughVolts = 6e-3;
    faster.SetCustomParameters(parameters);
    auto block = std::make_shared<Core::SubcircuitDefinition>();
    block->Name = "delay";
    block->Pins = {{"IN", 1}, {"CV", 2}, {"VDD", 3}, {"OUT1", 4}, {"OUT2", 5}};
    block->Body.Add(faster, {1, 2, 3, 0, 4, 5});
    Core::SubcircuitInstance instance("delay", {"IN", "CV", "VDD", "OUT1", "OUT2"});
    instance.SetName("X1");
    Core::Circuit circuit;
    circuit.Add(slower, {1, 2, 3, 0, 4, 5});
    circuit.AddSubcircuit(block);

    CHECK(Core::FindBbdClockResolutionWarning(circuit, SETTINGS).value_or("").contains("Uslow"));
    circuit.Add(instance, {1, 2, 3, 6, 7});
    const std::string warning = Core::FindBbdClockResolutionWarning(circuit, SETTINGS).value_or("");
    CHECK(warning.contains("Ufast"));
    CHECK(warning.contains("40kHz to 400kHz"));
    CHECK(warning.contains("6mV"));
    CHECK(warning.contains("625ns"));
    CHECK_FALSE(warning.contains("Uslow"));
    CHECK(Core::FindBbdClockResolutionWarning(circuit, {.StopTime = 1e-3, .TimeStep = 1.25e-6}).has_value());
    CHECK_FALSE(Core::FindBbdClockResolutionWarning(circuit, {.StopTime = 1e-3, .TimeStep = 1e-6}).has_value());
}

TEST_CASE("Disabled feedthrough and external clocking skip the internal VCO clock bleed advisory",
          "[check_transient][bbd]") {
    constexpr Core::TransientSettings SETTINGS{.StopTime = 1e-3, .TimeStep = 10e-6};
    Core::Bbd part;
    part.SetName("U1");
    Core::Circuit circuit;
    circuit.Add(part, {1, 2, 3, 0, 4, 5});
    REQUIRE(Core::FindBbdClockResolutionWarning(circuit, SETTINGS).has_value());

    Core::BbdParameters parameters = part.GetParameters();
    SECTION("Disabled clock bleed") {
        parameters.ClockFeedthroughVolts = 0.0;
    }
    SECTION("External clock with clock bleed enabled") {
        parameters.ClockMode = Core::BbdClockMode::EXTERNAL_CLOCK;
    }
    part.SetCustomParameters(parameters);
    CHECK_FALSE(Core::FindBbdClockResolutionWarning(circuit, SETTINGS).has_value());
}

TEST_CASE("Transient settings need a positive span and step, and not too many points", "[check_transient]") {
    CHECK_FALSE(Core::CheckTransientSettings({.StopTime = 1e-3, .TimeStep = 1e-6}).has_value());
    CHECK(Core::CheckTransientSettings({.StopTime = 0.0, .TimeStep = 1e-6}).has_value());
    CHECK(Core::CheckTransientSettings({.StopTime = 1e-3, .TimeStep = 0.0}).has_value());
    CHECK(Core::CheckTransientSettings({.StopTime = 1e-3, .TimeStep = 2e-3}).value_or("").contains("longer"));
    CHECK(Core::CheckTransientSettings({.StopTime = 1.0, .TimeStep = 1e-9}).value_or("").contains("too small"));
}

TEST_CASE("Transient memory budget clamps to 1-16 GB and scales with circuit size", "[check_transient]") {
    const std::size_t saved_budget = Core::GetTransientMemoryBudgetBytes();
    Core::SetTransientMemoryBudgetBytes(0);
    CHECK(Core::GetTransientMemoryBudgetBytes() == Core::MIN_TRANSIENT_MEMORY_BUDGET_BYTES);
    Core::SetTransientMemoryBudgetBytes(64 * Core::TRANSIENT_GIBIBYTE);
    CHECK(Core::GetTransientMemoryBudgetBytes() == Core::MAX_TRANSIENT_MEMORY_BUDGET_BYTES);
    Core::SetTransientMemoryBudgetBytes(Core::DEFAULT_TRANSIENT_MEMORY_BUDGET_BYTES);
    CHECK(Core::GetTransientMemoryBudgetBytes() == 4 * Core::TRANSIENT_GIBIBYTE);
    Core::SetTransientMemoryBudgetBytes(saved_budget);

    const SourceAndResistor small_setup;
    Core::Circuit larger_circuit;
    Core::Ground ground;
    larger_circuit.Add(ground, {0});
    constexpr int EXTRA_RESISTORS = 40;
    std::vector<Core::Resistor> resistors(EXTRA_RESISTORS);
    for (int index = 0; index < EXTRA_RESISTORS; ++index) {
        resistors[static_cast<std::size_t>(index)].SetName("R" + std::to_string(index + 1));
        larger_circuit.Add(resistors[static_cast<std::size_t>(index)], {index + 1, 0});
    }

    const std::size_t small_max_1gb =
        Core::MaxTransientPointsForBudget(small_setup.Circuit, Core::MIN_TRANSIENT_MEMORY_BUDGET_BYTES);
    const std::size_t small_max_4gb =
        Core::MaxTransientPointsForBudget(small_setup.Circuit, Core::DEFAULT_TRANSIENT_MEMORY_BUDGET_BYTES);
    const std::size_t large_max_4gb =
        Core::MaxTransientPointsForBudget(larger_circuit, Core::DEFAULT_TRANSIENT_MEMORY_BUDGET_BYTES);
    CHECK(small_max_4gb > small_max_1gb);
    CHECK(small_max_4gb > large_max_4gb);

    // Exactly at the budget limit passes; exceeding it fails with a message mentioning the budget
    const double step_at_limit = 1.0 / static_cast<double>(large_max_4gb);
    CHECK_FALSE(Core::CheckTransientSettings(larger_circuit,
                                             {.StopTime = 1.0, .TimeStep = step_at_limit},
                                             Core::DEFAULT_TRANSIENT_MEMORY_BUDGET_BYTES)
                    .has_value());
    const std::optional<std::string> over =
        Core::CheckTransientSettings(larger_circuit,
                                     {.StopTime = 1.0, .TimeStep = step_at_limit * 0.5},
                                     Core::DEFAULT_TRANSIENT_MEMORY_BUDGET_BYTES);
    REQUIRE(over.has_value());
    CHECK(over->contains("too small"));
    CHECK(over->contains("4 GB"));
}

TEST_CASE("A noise with a negative step is refused before any backend sees it", "[check_transient]") {
    SourceAndResistor setup;
    setup.Source.SetSourceType(Core::VoltageSource::SourceType::NOISE);
    setup.Source.SetNoise({.WhiteAmplitude = 1e-3, .TimeStep = 10e-6});
    CHECK_FALSE(Core::CheckCircuit(setup.Circuit).has_value());

    // ngspice never returns from a negative noise step, and it runs inside this process
    Core::NoiseParameters negative = setup.Source.GetNoise();
    negative.TimeStep = -10e-6;
    setup.Source.SetNoise(negative);
    CHECK(Core::CheckCircuit(setup.Circuit).value_or("").contains("Vin1"));

    // The same holds for a source inside a block
    Core::VoltageSource inside = setup.Source;
    auto block = std::make_shared<Core::SubcircuitDefinition>();
    block->Name = "noisy";
    block->Pins = {{"A", 1}};
    block->Body.Add(inside, {1, 0});
    Core::SubcircuitInstance instance("noisy", {"A"});
    instance.SetName("X1");
    Core::Circuit with_block;
    with_block.Add(setup.Load, {1, 0});
    with_block.Add(setup.Reference, {0});
    with_block.Add(instance, {1});
    with_block.AddSubcircuit(block);
    CHECK(Core::CheckCircuit(with_block).value_or("").contains("noise"));
}

TEST_CASE("Random values with a step that is not positive are refused", "[check_transient]") {
    SourceAndResistor setup;
    setup.Source.SetSourceType(Core::VoltageSource::SourceType::RANDOM);
    setup.Source.SetRandom({.TimeStep = 0.0});
    CHECK(Core::CheckCircuit(setup.Circuit).value_or("").contains("random"));
    setup.Source.SetRandom({.TimeStep = 1e-6});
    CHECK_FALSE(Core::CheckCircuit(setup.Circuit).has_value());
}

TEST_CASE("The finest step of the noise and random sources counts in the points of a transient", "[check_transient]") {
    SourceAndResistor setup;
    const Core::TransientSettings settings{.StopTime = 1.0, .TimeStep = 1e-3};
    CHECK_FALSE(Core::FindFinestSignalStep(setup.Circuit));
    CHECK_FALSE(Core::CheckSourceSteps(setup.Circuit, settings).has_value());

    // The memory budget determines the finest step a noise source may span over the stop time
    const std::size_t max_points =
        Core::MaxTransientPointsForBudget(setup.Circuit, Core::DEFAULT_TRANSIENT_MEMORY_BUDGET_BYTES);
    const double step_at_limit = 1.0 / static_cast<double>(max_points);
    setup.Source.SetSourceType(Core::VoltageSource::SourceType::NOISE);
    setup.Source.SetNoise({.WhiteAmplitude = 1e-3, .TimeStep = step_at_limit});
    CHECK(Core::FindFinestSignalStep(setup.Circuit) == step_at_limit);
    CHECK_FALSE(
        Core::CheckSourceSteps(setup.Circuit, settings, Core::DEFAULT_TRANSIENT_MEMORY_BUDGET_BYTES).has_value());
    setup.Source.SetNoise({.WhiteAmplitude = 1e-3, .TimeStep = step_at_limit * 0.5});
    CHECK(Core::CheckSourceSteps(setup.Circuit, settings, Core::DEFAULT_TRANSIENT_MEMORY_BUDGET_BYTES)
              .value_or("")
              .contains("too small"));

    // A second source with a coarser step does not hide the finer one
    Core::VoltageSource coarse;
    coarse.SetName("Vin2");
    coarse.SetSourceType(Core::VoltageSource::SourceType::RANDOM);
    coarse.SetRandom({.TimeStep = 1e-3});
    setup.Circuit.Add(coarse, {2, 0});
    CHECK(Core::FindFinestSignalStep(setup.Circuit) == step_at_limit * 0.5);
}
