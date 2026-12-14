/**
 * @file    run_repeat_tests.cpp
 * @brief   Tests for how a run of an analysis repeats: once, once per value of a stepped parameter, or once per Monte
 *          Carlo draw.
 */

#include "analysis/run_repeat.h"

#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <variant>
#include <vector>

namespace {

/// A 5 V source across a 1k resistor, which a test gives a tolerance when Monte Carlo needs one.
struct Divider {
    Core::VoltageSource Supply;
    Core::Resistor Load;
    Core::Ground Reference;
    Core::Circuit Circuit;

    Divider() {
        Supply.SetName("V1");
        Supply.SetValue(5.0);
        Load.SetName("R1");
        Load.SetValue(1e3);
        Circuit.Add(Supply, {1, 0});
        Circuit.Add(Load, {1, 0});
        Circuit.Add(Reference, {0});
    }
};

/// R1 from 1k to 3k in steps of 1k, three runs.
const GUI::ParameterStepSettings RESISTANCE_STEP =
    {.Enabled = true, .Part = "R1", .UsesList = false, .Start = 1e3, .Stop = 3e3, .Step = 1e3, .List = ""};

/// A 5 V source across two resistors in series, so two parameters can be stepped at once.
struct TwoResistors {
    Core::VoltageSource Supply;
    Core::Resistor First;
    Core::Resistor Second;
    Core::Ground Reference;
    Core::Circuit Circuit;

    TwoResistors() {
        Supply.SetName("V1");
        Supply.SetValue(5.0);
        First.SetName("R1");
        First.SetValue(1e3);
        Second.SetName("R2");
        Second.SetValue(2e3);
        Circuit.Add(Supply, {1, 0});
        Circuit.Add(First, {1, 2});
        Circuit.Add(Second, {2, 0});
        Circuit.Add(Reference, {0});
    }
};

/// R2 from 1k to 2k in steps of 1k, two runs.
const GUI::ParameterStepSettings SECOND_STEP =
    {.Enabled = true, .Part = "R2", .UsesList = false, .Start = 1e3, .Stop = 2e3, .Step = 1e3, .List = ""};

GUI::SimulationSettings MakeSettings(const GUI::Analysis analysis) {
    GUI::SimulationSettings settings;
    settings.Selected = analysis;
    return settings;
}

} // namespace

TEST_CASE("An analysis runs once when neither the step nor Monte Carlo is on", "[run_repeat]") {
    const Divider divider;
    const auto repeat = GUI::PlanRunRepeat(MakeSettings(GUI::Analysis::TRANSIENT), divider.Circuit);
    REQUIRE(repeat.has_value());
    CHECK(GUI::IsSingleRun(*repeat));
}

TEST_CASE("An analysis that never repeats runs once whatever the step and Monte Carlo say", "[run_repeat]") {
    const Divider divider;
    GUI::SimulationSettings settings = MakeSettings(GUI::Analysis::NOISE);
    settings.ParameterStep = RESISTANCE_STEP;
    settings.MonteCarlo.Enabled = true;
    const auto repeat = GUI::PlanRunRepeat(settings, divider.Circuit);
    REQUIRE(repeat.has_value());
    CHECK(GUI::IsSingleRun(*repeat));
}

TEST_CASE("A stepped analysis gets the values of the step and the unit of the part", "[run_repeat]") {
    const Divider divider;
    GUI::SimulationSettings settings = MakeSettings(GUI::Analysis::AC_SWEEP);
    settings.ParameterStep = RESISTANCE_STEP;
    const auto repeat = GUI::PlanRunRepeat(settings, divider.Circuit);
    REQUIRE(repeat.has_value());
    const auto *plan = std::get_if<GUI::StepPlan>(&*repeat);
    REQUIRE(plan != nullptr);
    CHECK(plan->Values == std::vector<double>{1e3, 2e3, 3e3});
    CHECK(plan->Unit == "Ohm");
    CHECK(plan->Settings == RESISTANCE_STEP);
}

TEST_CASE("A step without valid values says why instead of running", "[run_repeat]") {
    const Divider divider;
    GUI::SimulationSettings settings = MakeSettings(GUI::Analysis::TRANSIENT);
    settings.ParameterStep = RESISTANCE_STEP;
    settings.ParameterStep.UsesList = true;
    settings.ParameterStep.List = "abc";
    const auto repeat = GUI::PlanRunRepeat(settings, divider.Circuit);
    REQUIRE_FALSE(repeat.has_value());
    CHECK_FALSE(repeat.error().empty());
}

TEST_CASE("Monte Carlo wins over the step, and needs a part with a tolerance", "[run_repeat]") {
    Divider divider;
    GUI::SimulationSettings settings = MakeSettings(GUI::Analysis::DC_SWEEP);
    settings.ParameterStep = RESISTANCE_STEP;
    settings.MonteCarlo = {.Enabled = true, .Runs = 10, .Seed = 1234};

    // No part has a tolerance yet, so there is nothing to draw
    const auto refused = GUI::PlanRunRepeat(settings, divider.Circuit);
    REQUIRE_FALSE(refused.has_value());
    CHECK_FALSE(refused.error().empty());

    divider.Load.SetTolerance(5.0);
    const auto repeat = GUI::PlanRunRepeat(settings, divider.Circuit);
    REQUIRE(repeat.has_value());
    const auto *monte_carlo = std::get_if<Core::MonteCarloSettings>(&*repeat);
    REQUIRE(monte_carlo != nullptr);
    CHECK(*monte_carlo == settings.MonteCarlo);
}

TEST_CASE("Two stepped parameters plan a grid, the outer one changing slowest", "[run_repeat]") {
    const TwoResistors circuit;
    GUI::SimulationSettings settings = MakeSettings(GUI::Analysis::AC_SWEEP);
    settings.ParameterStep = RESISTANCE_STEP;
    settings.ParameterStep2 = SECOND_STEP;
    const auto repeat = GUI::PlanRunRepeat(settings, circuit.Circuit);
    REQUIRE(repeat.has_value());
    const auto *grid = std::get_if<GUI::StepGridPlan>(&*repeat);
    REQUIRE(grid != nullptr);
    CHECK(grid->Outer.Values == std::vector<double>{1e3, 2e3, 3e3});
    CHECK(grid->Outer.Unit == "Ohm");
    CHECK(grid->Inner.Values == std::vector<double>{1e3, 2e3});
    CHECK(grid->Inner.Settings == SECOND_STEP);
}

TEST_CASE("The second dimension alone leaves the run single, and Monte Carlo wins over the grid", "[run_repeat]") {
    const TwoResistors circuit;
    GUI::SimulationSettings settings = MakeSettings(GUI::Analysis::TRANSIENT);
    settings.ParameterStep2 = SECOND_STEP;
    const auto single = GUI::PlanRunRepeat(settings, circuit.Circuit);
    REQUIRE(single.has_value());
    CHECK(GUI::IsSingleRun(*single));

    settings.ParameterStep = RESISTANCE_STEP;
    settings.MonteCarlo = {.Enabled = true, .Runs = 10, .Seed = 1234};
    const auto draws = GUI::PlanRunRepeat(settings, circuit.Circuit);
    // Without a tolerance there is nothing to draw, and the grid never gets planned
    REQUIRE_FALSE(draws.has_value());
}

TEST_CASE("Both dimensions stepping the same parameter says why instead of running", "[run_repeat]") {
    const TwoResistors circuit;
    GUI::SimulationSettings settings = MakeSettings(GUI::Analysis::TRANSIENT);
    settings.ParameterStep = RESISTANCE_STEP;
    settings.ParameterStep2 = RESISTANCE_STEP;
    const auto repeat = GUI::PlanRunRepeat(settings, circuit.Circuit);
    REQUIRE_FALSE(repeat.has_value());
    CHECK(repeat.error().find("must differ") != std::string::npos);

    // Temperature twice is the same parameter as well
    settings.ParameterStep = {.Enabled = true, .Part = "", .Start = 0.0, .Stop = 50.0, .Step = 25.0};
    settings.ParameterStep2 = settings.ParameterStep;
    const auto hot = GUI::PlanRunRepeat(settings, circuit.Circuit);
    REQUIRE_FALSE(hot.has_value());
}

TEST_CASE("A second dimension without valid values says why instead of running", "[run_repeat]") {
    const TwoResistors circuit;
    GUI::SimulationSettings settings = MakeSettings(GUI::Analysis::TRANSIENT);
    settings.ParameterStep = RESISTANCE_STEP;
    settings.ParameterStep2 = SECOND_STEP;
    settings.ParameterStep2.UsesList = true;
    settings.ParameterStep2.List = "abc";
    const auto repeat = GUI::PlanRunRepeat(settings, circuit.Circuit);
    REQUIRE_FALSE(repeat.has_value());
    CHECK_FALSE(repeat.error().empty());
}
