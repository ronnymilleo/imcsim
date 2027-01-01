/**
 * @file    tube_guitar_example_tests.cpp
 * @brief   Checks the packaged tube amplifier's bias and loaded output.
 */

#include "circuit/circuit.h"
#include "circuit/components/component.h"
#include "nodalys_in_use.h"
#include "schematic/examples.h"
#include "schematic/schematic.h"
#include "simulation/simulation_results.h"
#include "simulation/simulator.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cstddef>
#include <string_view>
#include <vector>

namespace {

constexpr std::string_view EXAMPLE_FILE = "tube_guitar_amplifier.imcsim";
constexpr double LOAD_OHMS = 8.0;
constexpr double SETTLED_FROM_SECONDS = 10e-3;

void OpenTubeExample(GUI::Schematic &schematic) {
    const auto examples = GUI::GetExamples();
    const auto example = std::ranges::find(examples, EXAMPLE_FILE, &GUI::Example::FileName);
    REQUIRE(example != examples.end());
    auto loaded = GUI::LoadExample(*example);
    if (!loaded) {
        FAIL(loaded.error());
    }
    CHECK(loaded->Warnings.empty());
    schematic.Replace(std::move(loaded->Elements),
                      std::move(loaded->Wires),
                      std::move(loaded->Settings),
                      std::move(loaded->Subcircuits),
                      std::move(loaded->Models));
    schematic.RestoreMeasurements(loaded->Measurements);
    CHECK(schematic.SaveMeasurements() == loaded->Measurements);
}

double CurrentAt(const Core::OperatingPoint &op, const std::string_view name) {
    const auto current = std::ranges::find(op.Currents, name, &Core::ComponentCurrent::Name);
    REQUIRE(current != op.Currents.end());
    return current->Current;
}

double MeanSquareAfterSettling(const std::vector<double> &times, const std::vector<double> &volts) {
    REQUIRE(times.size() == volts.size());
    const auto first = std::ranges::lower_bound(times, SETTLED_FROM_SECONDS);
    REQUIRE(first != times.end());
    REQUIRE(first + 1 != times.end());
    const auto begin = static_cast<std::size_t>(first - times.begin());
    double integral = 0.0;
    for (std::size_t index = begin + 1; index < times.size(); ++index) {
        const double left = volts[index - 1];
        const double right = volts[index];
        // Integrate voltage squared under linear interpolation on the solver's time grid
        integral += (times[index] - times[index - 1]) * (left * left + left * right + right * right) / 3.0;
    }
    return integral / (times.back() - *first);
}

} // namespace

TEST_CASE("The tube amplifier starts at cathode bias and delivers power to its grounded speaker load",
          "[examples][tube_guitar]") {
    const TestSupport::NodalysInUse nodalys;
    GUI::Schematic schematic;
    OpenTubeExample(schematic);
    const Core::Circuit &circuit = schematic.GetCircuit();
    const auto output_node = circuit.FindNodeOfNet("OUT");
    REQUIRE(output_node);
    const auto load = std::ranges::find_if(circuit.GetEntries(), [](const Core::CircuitEntry &entry) {
        return entry.Part->GetName() == "R8";
    });
    REQUIRE(load != circuit.GetEntries().end());
    const std::vector<int> load_nodes{*output_node, 0};
    CHECK(load->Nodes == load_nodes);
    CHECK(load->Part->GetValue() == LOAD_OHMS);

    const Core::OperatingPointRun op = Core::RunOperatingPoint(circuit);
    REQUIRE(op.Result);
    CHECK_THAT(CurrentAt(*op.Result, "VT1.P"), Catch::Matchers::WithinAbs(0.88e-3, 0.07e-3));
    CHECK_THAT(CurrentAt(*op.Result, "VT2.P"), Catch::Matchers::WithinAbs(47e-3, 4e-3));
    CHECK_THAT(CurrentAt(*op.Result, "VT2.G2"), Catch::Matchers::WithinAbs(5.4e-3, 0.6e-3));
    CHECK_THAT(CurrentAt(*op.Result, "R8"), Catch::Matchers::WithinAbs(0.0, 1e-6));

    const Core::TransientRun run = Core::RunTransient(circuit, schematic.GetSimulationSettings().Transient);
    REQUIRE(run.Result);
    REQUIRE(run.Result->IsComplete);
    const auto &output = run.Result->NodeVoltages.at(static_cast<std::size_t>(*output_node));
    REQUIRE_FALSE(output.empty());
    CHECK_THAT(output.front(), Catch::Matchers::WithinAbs(0.0, 1e-3));
    const double power_watts = MeanSquareAfterSettling(run.Result->Times, output) / LOAD_OHMS;
    // The modeled load line at the shipped drive gives about 5 V RMS, with under one percent step sensitivity
    CHECK_THAT(power_watts, Catch::Matchers::WithinRel(3.2, 0.08));
}
