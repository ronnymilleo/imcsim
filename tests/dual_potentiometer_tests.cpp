/**
 * @file    dual_potentiometer_tests.cpp
 * @brief   Tests for the dual-gang 6-terminal potentiometer: model, netlist, Nodalys/ngspice parity, live updates,
 *          session cache reuse, stepped sweep, sensitivity, diagnostics, persistence, BOM, catalog, and symbol.
 */

#include "analysis/analysis_inputs.h"
#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/nodalys_backend.h"
#include "backends/nodalys/session_cache.h"
#include "canvas/schematic_canvas.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/circuit_netlist.h"
#include "circuit/components/ground.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "headless_imgui.h"
#include "schematic/bom.h"
#include "schematic/element_factory.h"
#include "schematic/live_input.h"
#include "schematic/part_properties.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include "simulation/ac_sensitivity.h"
#include "simulation/live_change.h"
#include "simulation/sensitivity.h"
#include "simulation/stepped_circuit.h"
#include "simulation/structural_diagnostics.h"
#include "spice/spice_value.h"
#include "ui_elements/ui_dual_potentiometer.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

using Catch::Matchers::WithinAbs;

namespace {

/**
 * @class   RecordingCanvas
 * @brief   Test canvas that records emitted lines, polylines and labels for symbol assertions.
 */
class RecordingCanvas final : public GUI::SchematicCanvas {
public:
    int LineCount = 0;
    int PolylineCount = 0;
    std::vector<std::string> Texts;

    void AddLine(ImVec2, ImVec2, ImU32, float) override { ++LineCount; }

    void AddPolyline(const ImVec2 *, int, ImU32, ImDrawFlags, float) override { ++PolylineCount; }

    void AddTriangle(ImVec2, ImVec2, ImVec2, ImU32, float) override {}

    void AddTriangleFilled(ImVec2, ImVec2, ImVec2, ImU32) override {}

    void AddRectFilled(ImVec2, ImVec2, ImU32) override {}

    void AddCircle(ImVec2, float, ImU32, int, float) override {}

    void AddCircleFilled(ImVec2, float, ImU32) override {}

    void AddText(ImFont *, float, ImVec2, ImU32, const char *text) override { Texts.emplace_back(text); }

    void AddText(ImVec2, ImU32, const char *text) override { Texts.emplace_back(text); }
};

/**
 * @struct  DualPotLoadedFixture
 * @brief   Two independent voltage sources and unequal loads on the two gangs of a shared-wiper dual potentiometer.
 */
struct DualPotLoadedFixture {
    Core::VoltageSource Source1;
    Core::VoltageSource Source2;
    Core::Potentiometer Pot{Core::ComponentType::DUAL_POTENTIOMETER};
    Core::Resistor Load1;
    Core::Resistor Load2;
    Core::Ground Reference;

    explicit DualPotLoadedFixture(const Core::PotentiometerTaper taper = Core::PotentiometerTaper::LINEAR,
                                  const double wiper = 0.5) {
        Source1.SetName("V1");
        Source1.SetValue(10.0);
        Source2.SetName("V2");
        Source2.SetValue(6.0);
        Pot.SetName("RV1");
        Pot.SetValue(10e3);
        Pot.SetTaper(taper);
        Pot.SetWiper(wiper);
        Load1.SetName("RL1");
        Load1.SetValue(10e3);
        Load2.SetName("RL2");
        Load2.SetValue(2.2e3);
    }

    Core::Circuit BuildCircuit() const {
        Core::Circuit circuit;
        circuit.Add(Source1, {1, 0});
        circuit.Add(Source2, {3, 0});
        // Terminal order: A1(1), A2(0), W1(2), B1(3), B2(0), W2(4)
        circuit.Add(Pot, {1, 0, 2, 3, 0, 4});
        circuit.Add(Load1, {2, 0});
        circuit.Add(Load2, {4, 0});
        circuit.Add(Reference, {0});
        return circuit;
    }
};

std::optional<double> FindCurrent(const Core::OperatingPoint &point, const std::string_view name) {
    const auto found = std::ranges::find(point.Currents, name, &Core::ComponentCurrent::Name);
    if (found == point.Currents.end()) {
        return std::nullopt;
    }
    return found->Current;
}

bool NetlistLineMatches(const std::string &netlist, const std::string &element, const double value) {
    const std::string expected_value = Core::FormatSpiceValue(value);
    std::size_t line_start = 0;
    while (line_start < netlist.size()) {
        const std::size_t line_end = netlist.find('\n', line_start);
        const std::string line = netlist.substr(line_start, line_end - line_start);
        if (line.starts_with(element + " ")) {
            return line.ends_with(" " + expected_value);
        }
        line_start = line_end == std::string::npos ? netlist.size() : line_end + 1;
    }
    return false;
}

} // namespace

TEST_CASE("Dual-gang potentiometer shares wiper and taper across both gangs and clones cleanly", "[dual_pot]") {
    Core::Potentiometer single;
    Core::Potentiometer dual(Core::ComponentType::DUAL_POTENTIOMETER);
    CHECK(Core::IsPotentiometer(single.GetType()));
    CHECK_FALSE(Core::IsDualPotentiometer(single.GetType()));
    CHECK(Core::IsPotentiometer(dual.GetType()));
    CHECK(Core::IsDualPotentiometer(dual.GetType()));
    CHECK(std::string_view(dual.GetTypeName()) == "DualPotentiometer");
    CHECK(std::string_view(dual.GetNamePrefix()) == "RV");
    CHECK(std::string_view(dual.GetUnit()) == "Ohm");
    CHECK(dual.HasValue());

    dual.SetName("RV1");
    dual.SetValue(20e3);
    dual.SetTaper(Core::PotentiometerTaper::LOGARITHMIC);
    dual.SetWiper(0.5);

    // Midpoint of A-taper is 0.10: 2k first half, 18k second half on both gangs
    CHECK_THAT(dual.GetFirstTrackResistance(), WithinAbs(2e3, 1e-6));
    CHECK_THAT(dual.GetSecondTrackResistance(), WithinAbs(18e3, 1e-6));

    const std::unique_ptr<Core::Component> cloned = dual.Clone();
    REQUIRE(cloned != nullptr);
    CHECK(cloned->GetType() == Core::ComponentType::DUAL_POTENTIOMETER);
    const auto &cloned_pot = static_cast<const Core::Potentiometer &>(*cloned);
    CHECK(cloned_pot.GetWiper() == 0.5);
    CHECK(cloned_pot.GetTaper() == Core::PotentiometerTaper::LOGARITHMIC);
    CHECK(cloned_pot.GetValue() == 20e3);

    const std::vector<std::string> names = Core::GetElementNames(dual);
    CHECK(names == std::vector<std::string>{"R-RV11a", "R-RV11b", "R-RV12a", "R-RV12b"});

    const std::vector<Core::CurrentProbe> probes = Core::GetCurrentProbes(dual);
    REQUIRE(probes.size() == 6);
    CHECK(std::string_view(probes[0].Label) == "A1");
    CHECK(std::string_view(probes[1].Label) == "A2");
    CHECK(std::string_view(probes[2].Label) == "W1");
    CHECK(std::string_view(probes[3].Label) == "B1");
    CHECK(std::string_view(probes[4].Label) == "B2");
    CHECK(std::string_view(probes[5].Label) == "W2");
}

TEST_CASE("Dual-gang potentiometer matches between Nodalys and ngspice across tapers and independent loads",
          "[dual_pot]") {
    Core::NodalysBackend nodalys;
    Core::NgspiceBackend ngspice;

    for (const Core::PotentiometerTaper taper : {Core::PotentiometerTaper::LINEAR,
                                                 Core::PotentiometerTaper::LOGARITHMIC,
                                                 Core::PotentiometerTaper::REVERSE_LOG,
                                                 Core::PotentiometerTaper::W_TAPER}) {
        for (const double wiper : {0.0, 0.25, 0.5, 0.75, 1.0}) {
            CAPTURE(Core::GetPotentiometerTaperName(taper), wiper);
            DualPotLoadedFixture fixture(taper, wiper);
            const Core::Circuit circuit = fixture.BuildCircuit();

            const Core::OperatingPointRun nodalys_run = nodalys.RunOperatingPoint(circuit, std::nullopt, false);
            const Core::OperatingPointRun ngspice_run = ngspice.RunOperatingPoint(circuit, std::nullopt, false);
            REQUIRE(nodalys_run.Result.has_value());
            REQUIRE(ngspice_run.Result.has_value());
            const Core::OperatingPoint &nodalys_op = *nodalys_run.Result;
            const Core::OperatingPoint &ngspice_op = *ngspice_run.Result;
            REQUIRE(nodalys_op.NodeVoltages.size() == ngspice_op.NodeVoltages.size());

            for (std::size_t node = 0; node < nodalys_op.NodeVoltages.size(); ++node) {
                CHECK_THAT(nodalys_op.NodeVoltages[node], WithinAbs(ngspice_op.NodeVoltages[node], 1e-4));
            }

            // Analytical loaded divider checks on gang 1 (V1=10 V, RL1=10 kOhm) and gang 2 (V2=6 V, RL2=2.2 kOhm)
            const double r_a = fixture.Pot.GetFirstTrackResistance();
            const double r_b = fixture.Pot.GetSecondTrackResistance();
            const double r_p1 = (r_b * 10e3) / (r_b + 10e3);
            const double r_p2 = (r_b * 2.2e3) / (r_b + 2.2e3);
            const double expected_w1 = 10.0 * r_p1 / (r_a + r_p1);
            const double expected_w2 = 6.0 * r_p2 / (r_a + r_p2);
            CHECK_THAT(nodalys_op.NodeVoltages[2], WithinAbs(expected_w1, 1e-4));
            CHECK_THAT(nodalys_op.NodeVoltages[4], WithinAbs(expected_w2, 1e-4));

            for (const std::string_view pin : {"RV1.A1", "RV1.A2", "RV1.W1", "RV1.B1", "RV1.B2", "RV1.W2"}) {
                CAPTURE(pin);
                const std::optional<double> n_current = FindCurrent(nodalys_op, pin);
                const std::optional<double> s_current = FindCurrent(ngspice_op, pin);
                REQUIRE(n_current.has_value());
                REQUIRE(s_current.has_value());
                CHECK_THAT(*n_current, WithinAbs(*s_current, 1e-6));
            }
        }
    }
}

TEST_CASE("Dual-gang potentiometer supports live updates, input turning, and Nodalys session cache reuse",
          "[dual_pot][live_change][live_input]") {
    CHECK(Core::IsLiveChangeable(Core::ComponentType::DUAL_POTENTIOMETER));
    CHECK(GUI::GetLiveAction(Core::ComponentType::DUAL_POTENTIOMETER) == GUI::LiveAction::TURN);
    CHECK(std::string(GUI::GetLiveEditNote(Core::ComponentType::DUAL_POTENTIOMETER)).contains("resistance ends"));

    DualPotLoadedFixture fixture(Core::PotentiometerTaper::LINEAR, 0.3);
    const Core::Circuit circuit = fixture.BuildCircuit();
    const std::string netlist = circuit.ToSpiceNetlist();

    const std::vector<Core::LiveChange> changes = Core::DescribeLiveChange(fixture.Pot);
    REQUIRE(changes.size() == 4);
    CHECK(changes[0].Element == "R-RV11a");
    CHECK(changes[1].Element == "R-RV11b");
    CHECK(changes[2].Element == "R-RV12a");
    CHECK(changes[3].Element == "R-RV12b");
    for (const Core::LiveChange &change : changes) {
        CHECK(change.Quantity == Core::LiveQuantity::RESISTANCE);
        CHECK(NetlistLineMatches(netlist, change.Element, change.Value));
    }

    CHECK(GUI::Turn(fixture.Pot, 2.0f));
    CHECK_THAT(fixture.Pot.GetWiper(), WithinAbs(0.3 + 2.0 * GUI::WIPER_STEP, 1e-9));

    Core::NodalysSessionCache cache;
    const auto first_session = cache.Acquire(fixture.BuildCircuit(), std::nullopt);
    REQUIRE(first_session.has_value());

    fixture.Pot.SetTaper(Core::PotentiometerTaper::LOGARITHMIC);
    fixture.Pot.SetWiper(0.6);
    const Core::Circuit edited_circuit = fixture.BuildCircuit();
    const auto second_session = cache.Acquire(edited_circuit, std::nullopt);
    REQUIRE(second_session.has_value());
    CHECK(*second_session == *first_session);
    CHECK(cache.GetRebuildCount() == 1);
    CHECK(cache.GetReuseCount() == 1);

    const auto reused_op = (*second_session)->ComputeOperatingPoint();
    REQUIRE(reused_op.has_value());
    Core::NodalysBackend nodalys;
    const Core::OperatingPointRun cold_run = nodalys.RunOperatingPoint(edited_circuit, std::nullopt, false);
    REQUIRE(cold_run.Result.has_value());
    CHECK_THAT(reused_op->NodeVoltages[2], WithinAbs(cold_run.Result->NodeVoltages[2], 1e-6));
    CHECK_THAT(reused_op->NodeVoltages[4], WithinAbs(cold_run.Result->NodeVoltages[4], 1e-6));
}

TEST_CASE("Dual-gang potentiometer supports stepped wiper sweeps and sensitivity summation across all four halves",
          "[dual_pot][stepped_circuit][sensitivity][ac_sensitivity]") {
    DualPotLoadedFixture fixture(Core::PotentiometerTaper::LOGARITHMIC, 0.5);
    const Core::Circuit circuit = fixture.BuildCircuit();

    CHECK(GUI::GetParameterUnit(circuit, "RV1").empty());
    const std::vector<std::string> steppable = Core::GetSteppableParts(circuit);
    CHECK(std::ranges::contains(steppable, "RV1"));

    const auto stepped = Core::ApplyParameter(circuit, Core::ParameterValue{.Part = "RV1", .Value = 0.25});
    REQUIRE(stepped.has_value());
    const auto &stepped_pot = static_cast<const Core::Potentiometer &>(*stepped->Simulated.GetEntries()[2].Part);
    CHECK(stepped_pot.GetType() == Core::ComponentType::DUAL_POTENTIOMETER);
    CHECK(stepped_pot.GetWiper() == 0.25);
    CHECK(stepped_pot.GetTaper() == Core::PotentiometerTaper::LOGARITHMIC);

    const auto out_of_range = Core::ApplyParameter(circuit, Core::ParameterValue{.Part = "RV1", .Value = 1.2});
    CHECK_FALSE(out_of_range.has_value());

    const Core::SensitivityVectors vectors = {
        {"r-rv11a_scale", 0.1},
        {"r-rv11b_scale", 0.2},
        {"r-rv12a_scale", 0.3},
        {"r-rv12b_scale", 0.4},
    };
    const Core::Sensitivity dc_sens = Core::BuildSensitivity(circuit, 2, vectors);
    const auto dc_part = std::ranges::find(dc_sens.Parts, "RV1", &Core::PartSensitivity::Name);
    REQUIRE(dc_part != dc_sens.Parts.end());
    CHECK_THAT(dc_part->Normalized, WithinAbs(1.0, 1e-9));

    const Core::ACElementFiguresByName ac_elements = {
        {"r-rv11a", {.Value = 1e3, .MagnitudeDecibelsPerPercent = {0.1}, .PhaseDegreesPerPercent = {1.0}}},
        {"r-rv11b", {.Value = 9e3, .MagnitudeDecibelsPerPercent = {0.2}, .PhaseDegreesPerPercent = {2.0}}},
        {"r-rv12a", {.Value = 1e3, .MagnitudeDecibelsPerPercent = {0.3}, .PhaseDegreesPerPercent = {3.0}}},
        {"r-rv12b", {.Value = 9e3, .MagnitudeDecibelsPerPercent = {0.4}, .PhaseDegreesPerPercent = {4.0}}},
    };
    const Core::ACSensitivity ac_sens = Core::BuildACSensitivity(circuit, {}, ac_elements);
    const auto ac_part = std::ranges::find(ac_sens.Parts, "RV1", &Core::ACPartSensitivity::Name);
    REQUIRE(ac_part != ac_sens.Parts.end());
    REQUIRE(ac_part->MagnitudeDecibelsPerPercent.size() == 1);
    REQUIRE(ac_part->MagnitudeDecibelsPerPercent[0].has_value());
    CHECK_THAT(*ac_part->MagnitudeDecibelsPerPercent[0], WithinAbs(1.0, 1e-9));
    REQUIRE(ac_part->PhaseDegreesPerPercent[0].has_value());
    CHECK_THAT(*ac_part->PhaseDegreesPerPercent[0], WithinAbs(10.0, 1e-9));
}

TEST_CASE("Structural diagnostics keep the two gangs of a dual potentiometer galvanically isolated", "[dual_pot]") {
    Core::VoltageSource source1;
    source1.SetName("V1");
    source1.SetValue(5.0);
    Core::Potentiometer pot(Core::ComponentType::DUAL_POTENTIOMETER);
    pot.SetName("RV1");
    Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(source1, {1, 0});
    // Gang 1 is grounded via node 0; gang 2 (nodes 3, 4, 5) floats entirely
    circuit.Add(pot, {1, 0, 2, 3, 4, 5});
    circuit.Add(ground, {0});

    const std::vector<Core::StructuralDiagnostic> diagnostics = Core::DiagnoseCircuitStructure(circuit);
    const bool has_gang2_diagnostic = std::ranges::any_of(diagnostics, [](const Core::StructuralDiagnostic &item) {
        return item.Kind == Core::StructuralDiagnosticKind::NO_DC_PATH_TO_GROUND;
    });
    CHECK(has_gang2_diagnostic);
}

TEST_CASE("Dual-gang potentiometer persists in JSON, appears in BOM, and draws cleanly in IEC and ANSI styles",
          "[dual_pot][bom][schematic_file][part_properties]") {
    GUI::Schematic schematic;
    std::unique_ptr<GUI::UIElement> element =
        GUI::CreateElement(Core::ComponentType::DUAL_POTENTIOMETER, {10, 10}, GUI::Rotation::R0);
    REQUIRE(element != nullptr);
    auto &pot = static_cast<Core::Potentiometer &>(element->GetComponent());
    pot.SetName("RV1");
    pot.SetValue(50e3);
    pot.SetWiper(0.35);
    pot.SetTaper(Core::PotentiometerTaper::REVERSE_LOG);
    CHECK(GUI::HasPropertyFields(pot));

    const std::vector<GUI::GridPoint> terminals = element->GetTerminals();
    REQUIRE(terminals.size() == 6);
    std::set<std::pair<int, int>> unique_terminals;
    for (const GUI::GridPoint point : terminals) {
        unique_terminals.emplace(point.X, point.Y);
    }
    CHECK(unique_terminals.size() == 6);

    schematic.AddElement(std::move(element));

    const std::vector<GUI::BomRow> bom = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(bom.size() == 1);
    CHECK(bom[0].Type == "Dual-gang potentiometer");
    CHECK(bom[0].ValueOrModel == "50k Reverse-log (C)");

    const std::string json = GUI::SaveSchematic(schematic.GetElements(), {}, {}, {});
    const auto loaded = GUI::LoadSchematic(json);
    REQUIRE(loaded.has_value());
    REQUIRE(loaded->Elements.size() == 1);
    const auto &loaded_pot = static_cast<const Core::Potentiometer &>(loaded->Elements[0]->GetComponent());
    CHECK(loaded_pot.GetType() == Core::ComponentType::DUAL_POTENTIOMETER);
    CHECK(loaded_pot.GetValue() == 50e3);
    CHECK(loaded_pot.GetWiper() == 0.35);
    CHECK(loaded_pot.GetTaper() == Core::PotentiometerTaper::REVERSE_LOG);

    TestSupport::HeadlessImGui imgui;
    ImGui::NewFrame();
    GUI::UIDualPotentiometer symbol({0, 0}, GUI::Rotation::R0);
    auto &symbol_pot = static_cast<Core::Potentiometer &>(symbol.GetComponent());
    symbol_pot.SetName("RV1");
    symbol_pot.SetValue(50e3);
    symbol_pot.SetWiper(0.35);
    symbol_pot.SetTaper(Core::PotentiometerTaper::REVERSE_LOG);
    const GUI::ViewTransform view({200.0f, 200.0f}, {0.0f, 0.0f}, 20.0f);
    for (const GUI::SymbolStyle style : {GUI::SymbolStyle::IEC, GUI::SymbolStyle::ANSI}) {
        RecordingCanvas canvas;
        symbol.Draw(canvas, view, 0xFFFFFFFF, style);
        CHECK(canvas.LineCount > 4);
        CHECK(canvas.PolylineCount == 2);
        CHECK(std::ranges::contains(canvas.Texts, "RV1"));
        CHECK(std::ranges::contains(canvas.Texts, "50k C 35%"));
    }

    // W-taper dual potentiometer BOM label, JSON round-trip, and canvas code
    symbol_pot.SetTaper(Core::PotentiometerTaper::W_TAPER);
    RecordingCanvas w_canvas;
    symbol.Draw(w_canvas, view, 0xFFFFFFFF, GUI::SymbolStyle::IEC);
    CHECK(std::ranges::contains(w_canvas.Texts, "50k W 35%"));

    GUI::Schematic w_schematic;
    std::unique_ptr<GUI::UIElement> w_element =
        GUI::CreateElement(Core::ComponentType::DUAL_POTENTIOMETER, {10, 10}, GUI::Rotation::R0);
    auto &w_pot = static_cast<Core::Potentiometer &>(w_element->GetComponent());
    w_pot.SetName("RV2");
    w_pot.SetValue(25e3);
    w_pot.SetWiper(0.25);
    w_pot.SetTaper(Core::PotentiometerTaper::W_TAPER);
    w_schematic.AddElement(std::move(w_element));
    const std::vector<GUI::BomRow> w_bom = GUI::BuildBillOfMaterials(w_schematic);
    REQUIRE(w_bom.size() == 1);
    CHECK(w_bom[0].ValueOrModel == "25k S-curve (W)");
    const auto w_loaded = GUI::LoadSchematic(GUI::SaveSchematic(w_schematic.GetElements(), {}, {}, {}));
    REQUIRE(w_loaded.has_value());
    REQUIRE(w_loaded->Elements.size() == 1);
    const auto &w_loaded_pot = static_cast<const Core::Potentiometer &>(w_loaded->Elements[0]->GetComponent());
    CHECK(w_loaded_pot.GetTaper() == Core::PotentiometerTaper::W_TAPER);
    CHECK(w_loaded_pot.GetWiper() == 0.25);
    imgui.FinishFrame();
}
