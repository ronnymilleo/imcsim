/**
 * @file    tone_stacks_tests.cpp
 * @brief   Tests for the classic guitar tone-stack ready blocks and comparison example across Nodalys and ngspice.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/nodalys_backend.h"
#include "circuit/components/net_label.h"
#include "circuit/components/subcircuit.h"
#include "schematic/examples.h"
#include "schematic/ready_blocks.h"
#include "schematic/schematic.h"
#include "simulation/simulation_backend.h"
#include "simulation/simulation_results.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

/**
 * @struct  ToneStackSpec
 * @brief   Expected title and subcircuit definition name of one tone-stack ready block.
 */
struct ToneStackSpec {
    std::string_view Title;
    std::string_view Definition;
};

constexpr auto TONE_STACK_SPECS = std::to_array<ToneStackSpec>({
    {.Title = "Fender Blackface tone stack", .Definition = "TONE_STACK_FENDER"},
    {.Title = "Marshall Plexi/JCM800 tone stack", .Definition = "TONE_STACK_MARSHALL"},
    {.Title = "Vox AC30 Top Boost tone stack", .Definition = "TONE_STACK_VOX"},
});

const GUI::ReadyBlock &FindToneStackBlock(const std::string_view title) {
    for (const GUI::ReadyBlock &block : GUI::GetReadyBlocks()) {
        if (block.Title == title) {
            return block;
        }
    }
    FAIL(std::string("Missing ready block: ") + std::string(title));
    return GUI::GetReadyBlocks().front();
}

std::size_t FindNetNode(GUI::Schematic &schematic, const std::string_view net_name) {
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

double MagnitudeAtClosestFrequency(const Core::ACSweep &sweep, const std::size_t node, const double target_hz) {
    REQUIRE(node < sweep.NodeMagnitudesDecibels.size());
    const std::vector<double> &magnitudes = sweep.NodeMagnitudesDecibels[node];
    REQUIRE(magnitudes.size() == sweep.Frequencies.size());
    std::size_t best = 0;
    double best_distance = std::abs(sweep.Frequencies[0] - target_hz);
    for (std::size_t index = 1; index < sweep.Frequencies.size(); ++index) {
        const double distance = std::abs(sweep.Frequencies[index] - target_hz);
        if (distance < best_distance) {
            best_distance = distance;
            best = index;
        }
    }
    return magnitudes[best];
}

double WrapAngleDifference(const double first_degrees, const double second_degrees) {
    double diff = std::fmod(first_degrees - second_degrees + 540.0, 360.0) - 180.0;
    if (diff < -180.0) {
        diff += 360.0;
    }
    return std::abs(diff);
}

} // namespace

TEST_CASE("Every guitar tone-stack ready block loads with IN, OUT, and GND pins on expected sides", "[tone_stacks]") {
    for (const ToneStackSpec &spec : TONE_STACK_SPECS) {
        CAPTURE(spec.Title);
        const GUI::ReadyBlock &block = FindToneStackBlock(spec.Title);
        CHECK(block.Name == spec.Definition);

        const auto group = GUI::MakeReadyBlock(block);
        REQUIRE(group.has_value());
        REQUIRE(group->Elements.size() == 1);
        REQUIRE(group->Subcircuits.size() == 1);
        CHECK(group->Subcircuits.front().Name == spec.Definition);

        const auto &instance = static_cast<const Core::SubcircuitInstance &>(group->Elements.front()->GetComponent());
        CHECK(instance.GetDefinitionName() == spec.Definition);
        CHECK(instance.GetPins() == std::vector<std::string>{"IN", "OUT", "GND"});
        CHECK(instance.GetPinSide("IN") == Core::PinSide::LEFT);
        CHECK(instance.GetPinSide("OUT") == Core::PinSide::RIGHT);
        CHECK(instance.GetPinSide("GND") == Core::PinSide::BOTTOM);
    }
}

TEST_CASE("The guitar tone stacks example matches between Nodalys and ngspice and shows expected voicings",
          "[tone_stacks]") {
    const auto example =
        std::ranges::find(GUI::GetExamples(), std::string_view("guitar_tone_stacks.imcsim"), &GUI::Example::FileName);
    REQUIRE(example != GUI::GetExamples().end());

    auto loaded = GUI::LoadExample(*example);
    REQUIRE(loaded.has_value());
    CHECK(loaded->Warnings.empty());

    GUI::Schematic schematic;
    schematic.Replace(std::move(loaded->Elements),
                      std::move(loaded->Wires),
                      std::move(loaded->Settings),
                      std::move(loaded->Subcircuits),
                      std::move(loaded->Models));
    schematic.RestoreMeasurements(loaded->Measurements);
    CHECK(schematic.SaveMeasurements() == loaded->Measurements);

    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    REQUIRE(settings.Selected == GUI::Analysis::AC_SWEEP);
    CHECK(settings.ACSweep.StartFrequency == 20.0);
    CHECK(settings.ACSweep.StopFrequency == 20000.0);

    const std::size_t fender_node = FindNetNode(schematic, "OUT_FENDER");
    const std::size_t marshall_node = FindNetNode(schematic, "OUT_MARSHALL");
    const std::size_t vox_node = FindNetNode(schematic, "OUT_VOX");

    const Core::Circuit circuit = schematic.GetCircuit();
    Core::NgspiceBackend ngspice;
    Core::NodalysBackend nodalys;
    const Core::ACSweepRun ngspice_run = ngspice.RunACSweep(circuit, settings.ACSweep, std::nullopt, {}, false);
    const Core::ACSweepRun nodalys_run = nodalys.RunACSweep(circuit, settings.ACSweep, std::nullopt, {}, false);
    REQUIRE(ngspice_run.Result.has_value());
    REQUIRE(nodalys_run.Result.has_value());

    const Core::ACSweep &ng = *ngspice_run.Result;
    const Core::ACSweep &nd = *nodalys_run.Result;
    REQUIRE(ng.Frequencies.size() == nd.Frequencies.size());
    REQUIRE_FALSE(ng.Frequencies.empty());

    for (const std::size_t node : {fender_node, marshall_node, vox_node}) {
        CAPTURE(node);
        for (std::size_t i = 0; i < ng.Frequencies.size(); ++i) {
            REQUIRE(std::isfinite(ng.NodeMagnitudesDecibels[node][i]));
            REQUIRE(std::isfinite(nd.NodeMagnitudesDecibels[node][i]));
            REQUIRE(std::isfinite(ng.NodePhasesDegrees[node][i]));
            REQUIRE(std::isfinite(nd.NodePhasesDegrees[node][i]));
            // Passive linear RC networks must stay below unity gain and agree closely across engines
            CHECK(ng.NodeMagnitudesDecibels[node][i] < 0.0);
            CHECK_THAT(nd.NodeMagnitudesDecibels[node][i],
                       Catch::Matchers::WithinAbs(ng.NodeMagnitudesDecibels[node][i], 0.05));
            CHECK(WrapAngleDifference(nd.NodePhasesDegrees[node][i], ng.NodePhasesDegrees[node][i]) < 0.5);
        }
    }

    // Classic voicing checks on the AC response (all pots at 50%):
    // 1. Fender Blackface exhibits a clear mid-scoop around 400 Hz compared to 80 Hz lows and 5 kHz highs
    const double fender_low = MagnitudeAtClosestFrequency(nd, fender_node, 80.0);
    const double fender_mid = MagnitudeAtClosestFrequency(nd, fender_node, 400.0);
    const double fender_high = MagnitudeAtClosestFrequency(nd, fender_node, 5000.0);
    INFO("Fender 80/400/5000 Hz (dB): " << fender_low << " / " << fender_mid << " / " << fender_high);
    CHECK(fender_mid < fender_low - 1.5);
    CHECK(fender_mid < fender_high - 1.5);

    // 2. Marshall (33k slope) passes stronger mid-band level than Fender (100k slope) at 1 kHz
    const double marshall_mid = MagnitudeAtClosestFrequency(nd, marshall_node, 1000.0);
    const double fender_1k = MagnitudeAtClosestFrequency(nd, fender_node, 1000.0);
    INFO("1 kHz (dB): Marshall " << marshall_mid << " vs Fender " << fender_1k);
    CHECK(marshall_mid > fender_1k + 1.0);

    // 3. Vox Top Boost shows a deep mid scoop near 700 Hz and bright Top Boost lift at 8 kHz
    const double vox_mid = MagnitudeAtClosestFrequency(nd, vox_node, 700.0);
    const double vox_high = MagnitudeAtClosestFrequency(nd, vox_node, 8000.0);
    INFO("Vox 700/8000 Hz (dB): " << vox_mid << " / " << vox_high);
    CHECK(vox_high > vox_mid + 3.0);
}
