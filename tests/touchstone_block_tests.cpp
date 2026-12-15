/**
 * @file    touchstone_block_tests.cpp
 * @brief   Tests for the Touchstone block: the component, its symbol and schematic file fields, the netlist and current
 *          probes, loading a file from the part editor, and what Nodalys and ngspice do with it.
 */

#include "circuit/components/touchstone_block.h"

#include "backends/ngspice/ngspice_backend.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/circuit_netlist.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "nodalys_in_use.h"
#include "schematic/element_factory.h"
#include "schematic/schematic_file.h"
#include "simulation/simulation_backend.h"
#include "windows/part_editor_touchstone.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cmath>
#include <complex>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory>
#include <numbers>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;

namespace {

constexpr double REFERENCE_OHMS = 50.0;

std::complex<double> Polar(const double magnitude, const double degrees) {
    return std::polar(magnitude, degrees * std::numbers::pi / 180.0);
}

/**
 * @brief   A two-port that passes half of the wave with a lag that grows with frequency, matched at both ports.
 */
Core::TouchstoneData MakeAttenuator() {
    Core::TouchstoneData data{.ReferenceOhms = REFERENCE_OHMS, .Points = {}};
    for (const auto &[frequency, degrees] : {std::pair{1e6, -10.0}, std::pair{2e6, -20.0}, std::pair{4e6, -40.0}}) {
        const std::complex<double> transmission = Polar(0.5, degrees);
        data.Points.push_back({.FrequencyHz = frequency, .Matrix = {0.0, transmission, transmission, 0.0}});
    }
    return data;
}

/**
 * @class   TempFile
 * @brief   A file in the system temporary folder with the given contents, removed when the scope ends.
 */
class TempFile {
public:
    TempFile(const std::string &filename, const std::string &contents)
        : m_Path(std::filesystem::temp_directory_path() / filename) {
        std::ofstream(m_Path, std::ios::binary) << contents;
    }

    ~TempFile() {
        std::error_code error;
        std::filesystem::remove(m_Path, error);
    }

    TempFile(const TempFile &) = delete;
    TempFile &operator=(const TempFile &) = delete;

    const std::filesystem::path &Path() const { return m_Path; }

private:
    std::filesystem::path m_Path;
};

} // namespace

TEST_CASE("A Touchstone block has the ports of its kind and takes only S-parameters that fit them",
          "[touchstone_block]") {
    Core::TouchstoneBlock block(Core::ComponentType::TOUCHSTONE_TWO_PORT);
    CHECK(block.GetPortCount() == 2);
    CHECK(std::string(block.GetNamePrefix()) == "SNP");
    CHECK(std::string(block.GetTypeName()) == "TouchstoneTwoPort");
    CHECK_FALSE(block.HasValue());
    CHECK_FALSE(block.HasData());
    CHECK(Core::IsTouchstoneBlock(Core::ComponentType::TOUCHSTONE_ONE_PORT));
    CHECK_FALSE(Core::IsTouchstoneBlock(Core::ComponentType::TRANSMISSION_LINE));

    const Core::TouchstoneData valid = MakeAttenuator();
    CHECK(block.IsValidData(valid));

    Core::TouchstoneData one_port_matrix = valid;
    one_port_matrix.Points[0].Matrix = {0.5};
    CHECK_FALSE(block.IsValidData(one_port_matrix));
    Core::TouchstoneData unordered = valid;
    std::swap(unordered.Points[0], unordered.Points[1]);
    CHECK_FALSE(block.IsValidData(unordered));
    Core::TouchstoneData no_reference = valid;
    no_reference.ReferenceOhms = 0.0;
    CHECK_FALSE(block.IsValidData(no_reference));
    CHECK_FALSE(block.IsValidData({.ReferenceOhms = REFERENCE_OHMS, .Points = {}}));

    // Data that does not fit leaves the block as it was
    block.SetNetwork("bad.s2p", one_port_matrix);
    CHECK_FALSE(block.HasData());
    block.SetNetwork("attenuator.s2p", valid);
    CHECK(block.HasData());
    CHECK(block.GetFileName() == "attenuator.s2p");
    CHECK(block.GetData() == valid);
}

TEST_CASE("A Touchstone block symbol puts its ports at the sides and its reference below, and its S-parameters "
          "round-trip through the schematic file",
          "[touchstone_block][schematic_file][ui_element]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::TOUCHSTONE_TWO_PORT, {4, 6}, GUI::Rotation::R0));
    elements.push_back(GUI::CreateElement(Core::ComponentType::TOUCHSTONE_ONE_PORT, {12, 6}, GUI::Rotation::R0));
    CHECK(elements[0]->GetTerminals() == std::vector<GUI::GridPoint>{{2, 6}, {6, 6}, {4, 8}});
    CHECK(elements[1]->GetTerminals() == std::vector<GUI::GridPoint>{{10, 6}, {12, 8}});

    auto &two_port = static_cast<Core::TouchstoneBlock &>(elements[0]->GetComponent());
    two_port.SetName("SNP1");
    two_port.SetNetwork("attenuator.s2p", MakeAttenuator());
    elements[1]->GetComponent().SetName("SNP2");

    const auto loaded = GUI::LoadSchematic(GUI::SaveSchematic(elements, {}, {}, {}));
    REQUIRE(loaded.has_value());
    CHECK(loaded->Warnings.empty());
    REQUIRE(loaded->Elements.size() == 2);
    const auto &copy = static_cast<const Core::TouchstoneBlock &>(loaded->Elements[0]->GetComponent());
    CHECK(copy.GetType() == Core::ComponentType::TOUCHSTONE_TWO_PORT);
    CHECK(copy.GetFileName() == "attenuator.s2p");
    CHECK(copy.GetData() == MakeAttenuator());
    // A block saved before a file was loaded opens empty
    const auto &empty = static_cast<const Core::TouchstoneBlock &>(loaded->Elements[1]->GetComponent());
    CHECK(empty.GetType() == Core::ComponentType::TOUCHSTONE_ONE_PORT);
    CHECK_FALSE(empty.HasData());

    // Frequencies that go back are skipped with a warning
    const auto invalid = GUI::LoadSchematic(
        R"({"format": "imcsim-schematic", "version": 1, "elements": [)"
        R"({"type": "TouchstoneOnePort", "name": "SNP1", "x": 0, "y": 0, "rotation": 0, "touchstone": )"
        R"({"file": "a.s1p", "z0": 50, "points": [[2e6, 0.1, 0], [1e6, 0.2, 0]]}}], "wires": []})");
    REQUIRE(invalid.has_value());
    CHECK(invalid->Elements.empty());
    REQUIRE(invalid->Warnings.size() == 1);
    CHECK_THAT(invalid->Warnings[0], ContainsSubstring("Touchstone"));
}

TEST_CASE("The netlist names a Touchstone block in a comment, and its ports are probed",
          "[touchstone_block][netlist][currents]") {
    Core::TouchstoneBlock block(Core::ComponentType::TOUCHSTONE_TWO_PORT);
    block.SetName("SNP1");
    block.SetNetwork("attenuator.s2p", MakeAttenuator());
    Core::Resistor load;
    load.SetName("RL");
    load.SetValue(REFERENCE_OHMS);
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(block, {1, 2, 0});
    circuit.Add(load, {2, 0});
    circuit.Add(ground, {0});

    const std::string touchstone_netlist = Core::WriteSpiceNetlist(circuit);
    CHECK_THAT(
        touchstone_netlist,
        ContainsSubstring("* SNP1 1 2 0 Touchstone block \"attenuator.s2p\": S-parameters simulated by Nodalys"));
    // The network itself is carried as comments, so editing the S-parameters changes the netlist
    CHECK_THAT(touchstone_netlist, ContainsSubstring("* SNP1 Z0=50"));
    CHECK_THAT(touchstone_netlist, ContainsSubstring("* SNP1 S 1e+06"));
    CHECK_THAT(touchstone_netlist, ContainsSubstring("* SNP1 S 4e+06"));

    const std::vector<Core::CurrentProbe> probes = Core::GetCurrentProbes(block);
    REQUIRE(probes.size() == 2);
    CHECK(probes[0].Terminal == 0);
    CHECK(std::string(probes[0].Label) == "P1");
    CHECK(probes[1].Terminal == 1);
    CHECK(std::string(probes[1].Label) == "P2");
}

TEST_CASE("The part editor loads a Touchstone file into a block, and refuses one with other ports or bad data",
          "[touchstone_block][part_editor]") {
    Core::TouchstoneBlock block(Core::ComponentType::TOUCHSTONE_ONE_PORT);
    const TempFile good("imcsim_touchstone_block_test.s1p", "# MHz S RI R 75\n1 0.2 0\n2 0.3 0.1\n");
    REQUIRE(GUI::LoadTouchstoneFile(block, good.Path()).has_value());
    CHECK(block.GetFileName() == "imcsim_touchstone_block_test.s1p");
    CHECK(block.GetData().ReferenceOhms == 75.0);
    CHECK(block.GetData().Points.size() == 2);

    const TempFile two_port("imcsim_touchstone_block_test.s2p", "# MHz S RI R 50\n1 0 0 1 0 1 0 0 0\n");
    const auto wrong_ports = GUI::LoadTouchstoneFile(block, two_port.Path());
    REQUIRE_FALSE(wrong_ports.has_value());
    CHECK_THAT(wrong_ports.error(), ContainsSubstring("this block reads .s1p files"));

    const TempFile damaged("imcsim_touchstone_block_damaged.s1p", "# MHz S RI R 50\n1 0.2\n");
    const auto bad_data = GUI::LoadTouchstoneFile(block, damaged.Path());
    REQUIRE_FALSE(bad_data.has_value());
    CHECK_THAT(bad_data.error(), ContainsSubstring("imcsim_touchstone_block_damaged.s1p: Line 2"));
    // The block keeps the data it had
    CHECK(block.GetData().ReferenceOhms == 75.0);
}

TEST_CASE("ngspice refuses Touchstone blocks, and Nodalys runs them in the frequency domain only once they have a file",
          "[touchstone_block][nodalys_backend][simulation_backend]") {
    Core::NgspiceBackend ngspice;
    const auto ngspice_reason =
        Core::FindUnsupported(ngspice, {Core::ComponentType::TOUCHSTONE_TWO_PORT}, Core::AnalysisKind::AC_SWEEP);
    REQUIRE(ngspice_reason.has_value());
    CHECK_THAT(*ngspice_reason, ContainsSubstring("simulated natively by Nodalys"));

    const TestSupport::NodalysInUse guard;
    Core::SimulationBackend &backend = Core::GetBackend();

    Core::VoltageSource source;
    source.SetName("Vin1");
    source.SetSourceType(Core::Source::SourceType::AC);
    source.SetAC({.Amplitude = 1.0, .Frequency = 1e6, .Offset = 0.0, .Magnitude = 2.0});
    Core::Resistor source_resistor;
    source_resistor.SetName("RS");
    source_resistor.SetValue(REFERENCE_OHMS);
    Core::TouchstoneBlock block(Core::ComponentType::TOUCHSTONE_TWO_PORT);
    block.SetName("SNP1");
    Core::Resistor load;
    load.SetName("RL");
    load.SetValue(REFERENCE_OHMS);
    Core::Ground ground;
    const auto make_circuit = [&]() {
        Core::Circuit circuit;
        circuit.Add(source, {1, 0});
        circuit.Add(source_resistor, {1, 2});
        circuit.Add(block, {2, 3, 0});
        circuit.Add(load, {3, 0});
        circuit.Add(ground, {0});
        return circuit;
    };

    // Without a file there is nothing to simulate
    const auto no_file = Core::FindUnsupported(backend, make_circuit(), Core::AnalysisKind::AC_SWEEP);
    REQUIRE(no_file.has_value());
    CHECK_THAT(*no_file, ContainsSubstring("SNP1 has no S-parameters yet: load a .s2p file"));

    block.SetNetwork("attenuator.s2p", MakeAttenuator());
    const Core::Circuit circuit = make_circuit();
    CHECK_FALSE(Core::FindUnsupported(backend, circuit, Core::AnalysisKind::AC_SWEEP).has_value());
    CHECK_FALSE(Core::FindUnsupported(backend, circuit, Core::AnalysisKind::OPERATING_POINT).has_value());
    CHECK_FALSE(Core::FindUnsupported(backend, circuit, Core::AnalysisKind::HARMONIC_BALANCE).has_value());
    const auto transient = Core::FindUnsupported(backend, circuit, Core::AnalysisKind::TRANSIENT);
    REQUIRE(transient.has_value());
    CHECK_THAT(*transient, ContainsSubstring("A transient cannot run Touchstone blocks"));
    CHECK(Core::FindUnsupported(backend, circuit, Core::AnalysisKind::POLE_ZERO).has_value());

    // The matched source of 2 V sends 1 V into port 1, of which the matched load takes S21; between the points the
    // phase moves in a straight line with frequency
    const Core::ACSweepRun run =
        backend.RunACSweep(circuit, {.StartFrequency = 1e6, .StopFrequency = 4e6}, {}, {}, false);
    REQUIRE(run.Result.has_value());
    const Core::ACSweep &sweep = *run.Result;
    REQUIRE_FALSE(sweep.Frequencies.empty());
    for (std::size_t index = 0; index < sweep.Frequencies.size(); ++index) {
        const double frequency = sweep.Frequencies[index];
        const double expected_degrees =
            frequency <= 2e6 ? -10.0 * frequency / 1e6 : -20.0 - 20.0 * (frequency - 2e6) / 2e6;
        CHECK_THAT(sweep.NodeMagnitudesDecibels[3][index], WithinAbs(20.0 * std::log10(0.5), 1e-6));
        CHECK_THAT(sweep.NodePhasesDegrees[3][index], WithinAbs(expected_degrees, 1e-6));
    }
}
