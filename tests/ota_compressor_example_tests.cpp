/**
 * @file    ota_compressor_example_tests.cpp
 * @brief   Checks bias, blend response, and saved controls in the bundled OTA compressor.
 */

#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/components/ota.h"
#include "circuit/components/ota_buffer.h"
#include "circuit/components/potentiometer.h"
#include "nodalys_in_use.h"
#include "schematic/examples.h"
#include "schematic/schematic.h"
#include "simulation/simulator.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <complex>
#include <numbers>

using Catch::Matchers::WithinAbs;

namespace {

constexpr std::string_view EXAMPLE_FILE = "guitar_ota_compressor_pedal.imcsim";
constexpr std::array PROBE_NETS{"IN", "VREF", "I_ABC", "OUT"};
constexpr std::array CONTROL_LABELS{"Sustain", "Attack", "Level", "Blend"};
constexpr double OUTPUT_DC_TOLERANCE_VOLTS = 1e-3;
constexpr double MIDPOINT_RELATIVE_ERROR = 1e-3;
constexpr double ENDPOINT_LEAKAGE_FRACTION = 1e-5;
constexpr double MIDBAND_FREQUENCY_HZ = 440.0;
constexpr std::array BLEND_FREQUENCIES_HZ{100.0, MIDBAND_FREQUENCY_HZ, 4000.0, 20000.0};
constexpr double OUTPUT_TRANSFER_RELATIVE_ERROR = 0.03;

GUI::LoadedSchematic LoadCompressor() {
    const auto examples = GUI::GetExamples();
    const auto found = std::ranges::find(examples, EXAMPLE_FILE, &GUI::Example::FileName);
    REQUIRE(found != examples.end());
    auto loaded = GUI::LoadExample(*found);
    INFO((loaded ? std::string{} : loaded.error()));
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->Warnings.empty());
    return std::move(*loaded);
}

void RestoreCompressor(GUI::Schematic &schematic, GUI::LoadedSchematic loaded) {
    schematic.Replace(std::move(loaded.Elements),
                      std::move(loaded.Wires),
                      std::move(loaded.Settings),
                      std::move(loaded.Subcircuits),
                      std::move(loaded.Models),
                      std::move(loaded.Annotations),
                      std::move(loaded.EasyControl));
    schematic.RestoreMeasurements(loaded.Measurements);
}

std::string EncodeCompressor(const GUI::LoadedSchematic &loaded) {
    return GUI::SaveSchematic(loaded.Elements,
                              loaded.Wires,
                              loaded.Settings,
                              loaded.Measurements,
                              loaded.Subcircuits,
                              loaded.Models,
                              loaded.Annotations,
                              loaded.EasyControl);
}

const Core::CircuitEntry &FindPart(const Core::Circuit &circuit, const std::string_view name) {
    const auto &entries = circuit.GetEntries();
    const auto found = std::ranges::find_if(entries, [name](const Core::CircuitEntry &entry) {
        return entry.Part->GetName() == name;
    });
    REQUIRE(found != entries.end());
    return *found;
}

Core::Potentiometer &BlendControl(GUI::Schematic &schematic) {
    const auto &elements = schematic.GetElements();
    const auto found =
        std::ranges::find_if(elements, [](const auto &element) { return element->GetComponent().GetName() == "RV4"; });
    REQUIRE(found != elements.end());
    REQUIRE((*found)->GetComponent().GetType() == Core::ComponentType::POTENTIOMETER);
    return static_cast<Core::Potentiometer &>((*found)->GetComponent());
}

std::size_t FindNode(const Core::Circuit &circuit, const std::string_view name) {
    const std::optional<int> found = circuit.FindNodeOfNet(name);
    REQUIRE(found.has_value());
    return static_cast<std::size_t>(*found);
}

std::size_t FindTerminal(const Core::CircuitEntry &entry, const std::string_view name) {
    const std::vector<Core::CurrentProbe> probes = Core::GetCurrentProbes(*entry.Part);
    const auto found = std::ranges::find(probes, name, &Core::CurrentProbe::Label);
    REQUIRE(found != probes.end());
    return static_cast<std::size_t>(entry.Nodes.at(static_cast<std::size_t>(found->Terminal)));
}

double ReadCurrent(const Core::OperatingPoint &point, const std::string_view name) {
    const auto found = std::ranges::find(point.Currents, name, &Core::ComponentCurrent::Name);
    REQUIRE(found != point.Currents.end());
    return found->Current;
}

std::size_t FindFrequency(const Core::ACSweep &sweep, const double frequency_hz) {
    const auto closest = std::ranges::min_element(sweep.Frequencies, {}, [frequency_hz](const double candidate_hz) {
        return std::abs(candidate_hz - frequency_hz);
    });
    REQUIRE(closest != sweep.Frequencies.end());
    return static_cast<std::size_t>(closest - sweep.Frequencies.begin());
}

std::complex<double> ReadPhasor(const Core::ACSweep &sweep, const std::size_t node, const std::size_t index) {
    const double magnitude = std::pow(10.0, sweep.NodeMagnitudesDecibels[node][index] / 20.0);
    const double phase_radians = sweep.NodePhasesDegrees[node][index] * std::numbers::pi / 180.0;
    return std::polar(magnitude, phase_radians);
}

void CheckBlendAtFrequencies(GUI::Schematic &schematic, const double position) {
    BlendControl(schematic).SetWiper(position);
    const Core::Circuit &circuit = schematic.GetCircuit();
    const std::vector<int> &nodes = FindPart(circuit, "RV4").Nodes;
    const std::size_t output_node = FindNode(circuit, "OUT");
    const Core::ACSweepRun run = Core::RunACSweep(circuit, schematic.GetSimulationSettings().ACSweep);
    INFO((run.Result ? std::string{} : run.Result.error()));
    REQUIRE(run.Result.has_value());
    for (const double frequency_hz : BLEND_FREQUENCIES_HZ) {
        CAPTURE(position, frequency_hz);
        const std::size_t index = FindFrequency(*run.Result, frequency_hz);
        const auto dry = ReadPhasor(*run.Result, static_cast<std::size_t>(nodes[0]), index);
        const auto wet = ReadPhasor(*run.Result, static_cast<std::size_t>(nodes[1]), index);
        const auto wiper = ReadPhasor(*run.Result, static_cast<std::size_t>(nodes[2]), index);
        const auto output = ReadPhasor(*run.Result, output_node, index);

        // A linear track drives the high-impedance follower. The endpoint clamp leaves a 1 ppm crossfeed
        const std::complex<double> expected = (1.0 - position) * dry + position * wet;
        const double tolerance = position == 0.5 ? MIDPOINT_RELATIVE_ERROR : ENDPOINT_LEAKAGE_FRACTION;
        CHECK(std::abs(wiper - expected) < tolerance * std::abs(wet - dry));
        CHECK((wet * std::conj(dry)).real() > 0.0);
        CHECK(std::abs(output - wiper) < OUTPUT_TRANSFER_RELATIVE_ERROR * std::abs(wiper));
        if (frequency_hz == MIDBAND_FREQUENCY_HZ) {
            CHECK_THAT(std::abs(dry), WithinAbs(1.0, 0.05));
            CHECK(std::abs(wet) > 5.0);
        }
        if (position == 0.5) {
            CHECK(std::abs(wiper) > 0.97 * (std::abs(dry) + std::abs(wet)) / 2.0);
        }
    }
}

} // namespace

TEST_CASE("The OTA compressor preserves its schematic, probes, and controls on round-trip",
          "[ota_compressor_example]") {
    const GUI::LoadedSchematic original = LoadCompressor();
    const std::string encoded = EncodeCompressor(original);
    auto decoded = GUI::LoadSchematic(encoded);
    INFO((decoded ? std::string{} : decoded.error()));
    REQUIRE(decoded.has_value());
    CHECK(decoded->Warnings.empty());
    CHECK(EncodeCompressor(*decoded) == encoded);

    GUI::Schematic schematic;
    RestoreCompressor(schematic, std::move(*decoded));
    const GUI::SavedMeasurements measurements = schematic.SaveMeasurements();
    CHECK(measurements == original.Measurements);
    REQUIRE(measurements.Voltages.size() == PROBE_NETS.size());
    for (std::size_t index = 0; index < PROBE_NETS.size(); ++index) {
        CHECK(schematic.GetConnectivity().GetNode(measurements.Voltages[index])
              == schematic.GetCircuit().FindNodeOfNet(PROBE_NETS[index]));
    }

    CHECK(schematic.GetEasyControl() == original.EasyControl);
    const std::vector<GUI::EasyControlItem> controls =
        GUI::BuildEasyControlItems(schematic.GetElements(), schematic.GetEasyControl());
    REQUIRE(controls.size() == CONTROL_LABELS.size());
    for (std::size_t index = 0; index < CONTROL_LABELS.size(); ++index) {
        CHECK(controls[index].DisplayLabel == CONTROL_LABELS[index]);
    }
}

TEST_CASE("The OTA compressor biases the LM13700 output buffer and leaves the output DC-free",
          "[ota_compressor_example]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    RestoreCompressor(schematic, LoadCompressor());
    const Core::Circuit &circuit = schematic.GetCircuit();
    const Core::CircuitEntry &ota = FindPart(circuit, "U1");
    const Core::CircuitEntry &buffer = FindPart(circuit, "U1B");
    REQUIRE(ota.Part->GetType() == Core::ComponentType::OTA);
    REQUIRE(buffer.Part->GetType() == Core::ComponentType::OTA_BUFFER);
    CHECK(std::string_view(static_cast<const Core::Ota &>(*ota.Part).GetModelName()) == "LM13700");
    CHECK(std::string_view(static_cast<const Core::OtaBuffer &>(*buffer.Part).GetModelName()) == "LM13700");
    CHECK(FindTerminal(ota, "IABC") == FindNode(circuit, "I_ABC"));
    CHECK(FindTerminal(buffer, "OUT") == FindNode(circuit, "COMP_RAW"));

    const Core::OperatingPointRun run = Core::RunOperatingPoint(circuit);
    INFO((run.Result ? std::string{} : run.Result.error()));
    REQUIRE(run.Result.has_value());
    const Core::OperatingPoint &point = *run.Result;
    const std::vector<double> &volts = point.NodeVoltages;
    const double reference = volts[FindNode(circuit, "VREF")];
    const double buffer_input = volts[FindTerminal(buffer, "IN")];
    const double buffer_output = volts[FindTerminal(buffer, "OUT")];

    CHECK_THAT(volts[FindTerminal(ota, "INP")], WithinAbs(reference, OUTPUT_DC_TOLERANCE_VOLTS));
    CHECK_THAT(volts[FindTerminal(ota, "INN")], WithinAbs(reference, OUTPUT_DC_TOLERANCE_VOLTS));
    CHECK_THAT(volts[FindTerminal(ota, "OUT")], WithinAbs(reference, OUTPUT_DC_TOLERANCE_VOLTS));
    CHECK_THAT(buffer_input, WithinAbs(reference, 0.05));
    CHECK_THAT(buffer_input - buffer_output, WithinAbs(1.2, 0.2));
    CHECK_THAT(volts[FindNode(circuit, "ENV")], WithinAbs(0.0, OUTPUT_DC_TOLERANCE_VOLTS));
    CHECK_THAT(volts[FindNode(circuit, "OUT")], WithinAbs(0.0, OUTPUT_DC_TOLERANCE_VOLTS));

    CHECK_THAT(ReadCurrent(point, "U1.IABC"), WithinAbs(400e-6, 40e-6));
    CHECK_THAT(ReadCurrent(point, "U1.IABC"), WithinAbs(ReadCurrent(point, "R16") + ReadCurrent(point, "R17"), 1e-9));
    const double input_current = ReadCurrent(point, "U1B.IN");
    CHECK(input_current > 0.0);
    CHECK(input_current < 1e-6);
    CHECK_THAT(ReadCurrent(point, "U1B.OUT"), WithinAbs(-ReadCurrent(point, "R13"), 1e-9));
}

TEST_CASE("The OTA compressor blend preserves polarity and interpolates from dry to wet", "[ota_compressor_example]") {
    const TestSupport::NodalysInUse guard;
    GUI::Schematic schematic;
    RestoreCompressor(schematic, LoadCompressor());
    for (const double position : {0.0, 0.5, 1.0}) {
        CheckBlendAtFrequencies(schematic, position);
    }
}
