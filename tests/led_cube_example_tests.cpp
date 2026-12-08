/**
 * @file    led_cube_example_tests.cpp
 * @brief   Verifies the multiplexed LED cube driver slice example (cascaded 74HC595s, physical buses, VDMOS arrays,
 *          and animated LED currents) on Nodalys.
 */

#include "backends/nodalys/nodalys_backend.h"
#include "circuit/circuit.h"
#include "circuit/components/component.h"
#include "circuit/components/net_label.h"
#include "schematic/examples.h"
#include "schematic/schematic.h"
#include "simulation/simulation_results.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

/// Coordinates on L0_RAIL / L1_RAIL / COL_G* / LAYER_G* nets in led_cube_driver_slice.imcsim.
constexpr GUI::GridPoint L0_RAIL_POINT = {76, 8};
constexpr GUI::GridPoint L1_RAIL_POINT = {76, 22};

void OpenLedCubeExample(GUI::Schematic &schematic) {
    const auto example = std::ranges::find(GUI::GetExamples(),
                                           std::string_view("led_cube_driver_slice.imcsim"),
                                           &GUI::Example::FileName);
    REQUIRE(example != GUI::GetExamples().end());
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
    CHECK(schematic.GetConnectivity().GetBusDiagnostics().empty());
}

std::size_t NodeOfNet(GUI::Schematic &schematic, const std::string_view net_name) {
    for (const auto &element : schematic.GetElements()) {
        if (element->GetComponent().GetType() != Core::ComponentType::NET_LABEL) {
            continue;
        }
        if (static_cast<const Core::NetLabel &>(element->GetComponent()).GetNet() == net_name) {
            const std::optional<int> node = schematic.GetConnectivity().GetNode(element->GetTerminals().front());
            REQUIRE(node);
            return static_cast<std::size_t>(*node);
        }
    }
    FAIL(std::string("Missing net label: ") + std::string(net_name));
    return 0;
}

std::size_t NodeAtPoint(GUI::Schematic &schematic, const GUI::GridPoint point) {
    const std::optional<int> node = schematic.GetConnectivity().GetNode(point);
    REQUIRE(node);
    return static_cast<std::size_t>(*node);
}

const std::vector<double> &CurrentTrace(const Core::Transient &transient, const std::string_view name) {
    const auto found = std::ranges::find(transient.Currents, name, &Core::ComponentTrace::Name);
    REQUIRE(found != transient.Currents.end());
    return found->Values;
}

double SampleAt(const Core::Transient &transient, const std::vector<double> &values, const double time) {
    std::size_t index = 0;
    while (index + 1 < transient.Times.size() && transient.Times[index] < time) {
        ++index;
    }
    return values[index];
}

double PeakInWindow(const Core::Transient &transient,
                    const std::vector<double> &values,
                    const double start_time,
                    const double end_time) {
    double peak = 0.0;
    for (std::size_t i = 0; i < transient.Times.size(); ++i) {
        if (transient.Times[i] >= start_time && transient.Times[i] <= end_time) {
            peak = std::max(peak, values[i]);
        }
    }
    return peak;
}

double AverageInWindow(const Core::Transient &transient,
                       const std::vector<double> &values,
                       const double start_time,
                       const double end_time) {
    double integral = 0.0;
    double duration = 0.0;
    for (std::size_t i = 1; i < transient.Times.size(); ++i) {
        const double t0 = std::max(transient.Times[i - 1], start_time);
        const double t1 = std::min(transient.Times[i], end_time);
        if (t1 <= t0) {
            continue;
        }
        integral += 0.5 * (values[i - 1] + values[i]) * (t1 - t0);
        duration += t1 - t0;
    }
    REQUIRE(duration > 0.0);
    return integral / duration;
}

Core::Transient RunLedCubeTransient(GUI::Schematic &schematic) {
    Core::NodalysBackend nodalys;
    const Core::Circuit circuit = schematic.GetCircuit();
    REQUIRE_FALSE(Core::FindUnsupported(nodalys, circuit, Core::AnalysisKind::TRANSIENT).has_value());
    const Core::TransientRun run =
        nodalys.RunTransient(circuit, schematic.GetSimulationSettings().Transient, std::nullopt, {});
    INFO((run.Result ? std::string{} : run.Result.error()));
    REQUIRE(run.Result.has_value());
    for (const std::string &warning : run.Result->Warnings) {
        INFO(warning);
        CHECK_FALSE(warning.contains("exceeds its"));
    }
    return *run.Result;
}

} // namespace

TEST_CASE("The LED cube driver slice switches layer and column VDMOS arrays via physical buses on Nodalys",
          "[examples][led_cube]") {
    GUI::Schematic schematic;
    OpenLedCubeExample(schematic);
    const Core::Transient transient = RunLedCubeTransient(schematic);

    const std::size_t l0_rail = NodeAtPoint(schematic, L0_RAIL_POINT);
    const std::size_t l1_rail = NodeAtPoint(schematic, L1_RAIL_POINT);
    const std::size_t lg0 = NodeOfNet(schematic, "LAYER_G0");
    const std::size_t lg1 = NodeOfNet(schematic, "LAYER_G1");
    const std::size_t cg0 = NodeOfNet(schematic, "COL_G0");
    const std::size_t cg1 = NodeOfNet(schematic, "COL_G1");
    const std::size_t cg2 = NodeOfNet(schematic, "COL_G2");
    const std::size_t cg3 = NodeOfNet(schematic, "COL_G3");

    // Frame 1 active (~300 us): Layer 0 PMOS ON (LG0=0 -> L0_RAIL~5 V), Layer 1 OFF (LG1=5 -> L1_RAIL~0 V); cols 0 & 2
    // ON
    CHECK(SampleAt(transient, transient.NodeVoltages[lg0], 300e-6) < 0.3);
    CHECK(SampleAt(transient, transient.NodeVoltages[lg1], 300e-6) > 4.6);
    CHECK(SampleAt(transient, transient.NodeVoltages[l0_rail], 300e-6) > 4.7);
    CHECK(SampleAt(transient, transient.NodeVoltages[l1_rail], 300e-6) < 0.3);
    CHECK(SampleAt(transient, transient.NodeVoltages[cg0], 300e-6) > 4.6);
    CHECK(SampleAt(transient, transient.NodeVoltages[cg1], 300e-6) < 0.3);
    CHECK(SampleAt(transient, transient.NodeVoltages[cg2], 300e-6) > 4.6);
    CHECK(SampleAt(transient, transient.NodeVoltages[cg3], 300e-6) < 0.3);

    // Frame 2 active (~700 us): Layer 1 PMOS ON (LG1=0 -> L1_RAIL~5 V), Layer 0 OFF (LG0=5 -> L0_RAIL~0 V); cols 1 & 3
    // ON
    CHECK(SampleAt(transient, transient.NodeVoltages[lg0], 700e-6) > 4.6);
    CHECK(SampleAt(transient, transient.NodeVoltages[lg1], 700e-6) < 0.3);
    CHECK(SampleAt(transient, transient.NodeVoltages[l0_rail], 700e-6) < 0.3);
    CHECK(SampleAt(transient, transient.NodeVoltages[l1_rail], 700e-6) > 4.7);
    CHECK(SampleAt(transient, transient.NodeVoltages[cg0], 700e-6) < 0.3);
    CHECK(SampleAt(transient, transient.NodeVoltages[cg1], 700e-6) > 4.6);
    CHECK(SampleAt(transient, transient.NodeVoltages[cg2], 700e-6) < 0.3);
    CHECK(SampleAt(transient, transient.NodeVoltages[cg3], 700e-6) > 4.6);
}

TEST_CASE("The LED cube driver slice achieves expected peak and multiplexed average LED currents without ghosting",
          "[examples][led_cube]") {
    GUI::Schematic schematic;
    OpenLedCubeExample(schematic);
    const Core::Transient transient = RunLedCubeTransient(schematic);

    const std::size_t lg0 = NodeOfNet(schematic, "LAYER_G0");
    const std::size_t cg0 = NodeOfNet(schematic, "COL_G0");

    // Blanking window (485..525 us): OE_N high forces all VDMOS gates OFF before RCLK latches Frame 2
    CHECK(SampleAt(transient, transient.NodeVoltages[lg0], 502e-6) > 4.7);
    CHECK(SampleAt(transient, transient.NodeVoltages[cg0], 502e-6) < 0.3);

    // Active LEDs: D1 (L0,C0), D3 (L0,C2), D6 (L1,C1), D8 (L1,C3) -> ~20 mA peak, ~40% duty average (~8 mA)
    for (const std::string_view led : {"D1", "D3", "D6", "D8"}) {
        CAPTURE(led);
        const auto &values = CurrentTrace(transient, led);
        const double peak = PeakInWindow(transient, values, 0.0, 1.0e-3);
        const double average = AverageInWindow(transient, values, 0.0, 1.0e-3);
        CHECK(peak > 0.015);
        CHECK(peak < 0.025);
        CHECK(average > 0.25 * peak);
        CHECK(average < 0.55 * peak);
    }

    // Off LEDs D2 (L0,C1), D4 (L0,C3), D5 (L1,C0), D7 (L1,C2): blanking keeps layer-transition ghosting negligible
    for (const std::string_view led : {"D2", "D4", "D5", "D7"}) {
        CAPTURE(led);
        const auto &values = CurrentTrace(transient, led);
        const double transition_peak = PeakInWindow(transient, values, 470e-6, 540e-6);
        const double total_average = AverageInWindow(transient, values, 0.0, 1.0e-3);
        CHECK(transition_peak < 1.0e-3);
        CHECK(total_average < 0.05e-3);
    }
}
