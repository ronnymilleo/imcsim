/**
 * @file    text_annotation_tests.cpp
 * @brief   Tests for free-form text annotations on the schematic canvas.
 */

#include "headless_imgui.h"
#include "nlohmann/json.hpp"
#include "schematic/block_session.h"
#include "schematic/clipboard.h"
#include "schematic/editor_mode.h"
#include "schematic/element_factory.h"
#include "schematic/placement_editing.h"
#include "schematic/schematic.h"
#include "schematic/schematic_drawing.h"
#include "schematic/schematic_file.h"
#include "schematic/selection.h"
#include "schematic/selection_editing.h"
#include "schematic/text_annotation.h"
#include "test_printers.h"
#include "ui_elements/ui_element.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace {

using Catch::Matchers::ContainsSubstring;

GUI::Schematic MakeDividerSchematic() {
    GUI::Schematic schematic;
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::RESISTOR, {0, 0}, GUI::Rotation::R0));
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::GROUND, {2, 2}, GUI::Rotation::R0));
    schematic.AddWire({2, 0}, {2, 2});
    schematic.CommitUndoStep();
    return schematic;
}

} // namespace

TEST_CASE("Annotations clamp invalid font scales and split multiline text cleanly", "[text_annotation]") {
    CHECK(GUI::ClampAnnotationFontScale(0.1f) == Catch::Approx(GUI::MIN_ANNOTATION_FONT_SCALE));
    CHECK(GUI::ClampAnnotationFontScale(10.0f) == Catch::Approx(GUI::MAX_ANNOTATION_FONT_SCALE));
    CHECK(GUI::ClampAnnotationFontScale(0.0f) == Catch::Approx(1.0f));
    CHECK(GUI::ClampAnnotationFontScale(-2.0f) == Catch::Approx(1.0f));
    CHECK(GUI::ClampAnnotationFontScale(std::numeric_limits<float>::quiet_NaN()) == Catch::Approx(1.0f));
    CHECK(GUI::ClampAnnotationFontScale(std::numeric_limits<float>::infinity()) == Catch::Approx(1.0f));
    CHECK(GUI::ClampAnnotationFontScale(1.5f) == Catch::Approx(1.5f));

    const auto lines = GUI::SplitAnnotationLines("First line\r\nSecond line\n\nFourth");
    REQUIRE(lines.size() == 4);
    CHECK(lines[0] == "First line");
    CHECK(lines[1] == "Second line");
    CHECK(lines[2].empty());
    CHECK(lines[3] == "Fourth");

    const auto empty_lines = GUI::SplitAnnotationLines("");
    REQUIRE(empty_lines.size() == 1);
    CHECK(empty_lines[0].empty());
}

TEST_CASE("Annotations can be added, edited, moved, deleted, undone and redone", "[text_annotation]") {
    GUI::Schematic schematic;
    const std::size_t initial_circuit_version = schematic.GetCircuitVersion();

    schematic.AddAnnotation({.Position = {4, 6}, .Text = "Input stage", .FontScale = 1.25f});
    schematic.CommitUndoStep();
    REQUIRE(schematic.GetAnnotations().size() == 1);
    CHECK(schematic.GetAnnotation(0) == GUI::TextAnnotation{{4, 6}, "Input stage", 1.25f});
    CHECK(schematic.IsModified());
    CHECK(schematic.GetCircuitVersion() == initial_circuit_version);

    schematic.UpdateAnnotation(0, {.Position = {4, 6}, .Text = "Buffer\nstage", .FontScale = 1.5f});
    schematic.CommitUndoStep();
    CHECK(schematic.GetAnnotation(0).Text == "Buffer\nstage");
    CHECK(schematic.GetAnnotation(0).FontScale == Catch::Approx(1.5f));

    // Drag moves the note on the grid without disturbing derived circuit data
    GUI::EditorMode mode = GUI::SelectingMode{};
    schematic.SelectAnnotation(0);
    std::get<GUI::SelectingMode>(mode).Drag = GUI::MakeDrag(schematic, {4, 6}, std::nullopt);
    GUI::UpdateDrag(schematic, mode, {10, 9});
    GUI::EndDrag(schematic, mode);
    schematic.CommitUndoStep();
    CHECK(schematic.GetAnnotation(0).Position == GUI::GridPoint{10, 9});
    CHECK(schematic.GetCircuitVersion() == initial_circuit_version);

    // Undo move, edit and add
    schematic.Undo();
    REQUIRE(schematic.GetAnnotations().size() == 1);
    CHECK(schematic.GetAnnotation(0).Position == GUI::GridPoint{4, 6});
    CHECK(schematic.GetAnnotation(0).Text == "Buffer\nstage");

    schematic.Undo();
    REQUIRE(schematic.GetAnnotations().size() == 1);
    CHECK(schematic.GetAnnotation(0).Text == "Input stage");

    schematic.Undo();
    CHECK(schematic.GetAnnotations().empty());

    // Redo back to the moved note
    schematic.Redo();
    schematic.Redo();
    schematic.Redo();
    REQUIRE(schematic.GetAnnotations().size() == 1);
    CHECK(schematic.GetAnnotation(0) == GUI::TextAnnotation{{10, 9}, "Buffer\nstage", 1.5f});

    // Delete via selection and undo
    schematic.SelectAnnotation(0);
    schematic.DeleteSelection();
    schematic.CommitUndoStep();
    CHECK(schematic.GetAnnotations().empty());
    schematic.Undo();
    REQUIRE(schematic.GetAnnotations().size() == 1);

    // Delete by index adjusts remaining selection
    schematic.AddAnnotation({.Position = {0, 0}, .Text = "Second"});
    schematic.SelectAnnotation(1);
    schematic.DeleteAnnotation(0);
    REQUIRE(schematic.GetAnnotations().size() == 1);
    CHECK(schematic.GetAnnotation(0).Text == "Second");
    CHECK(schematic.IsAnnotationSelected(0));

    schematic.Clear();
    CHECK(schematic.GetAnnotations().empty());
}

TEST_CASE("Annotation selection, hit-testing and box selection follow editor priority", "[text_annotation]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::RESISTOR, {0, 0}, GUI::Rotation::R0));
    const std::vector<GUI::UIWire> wires = {{{10, 0}, {20, 0}}};
    const std::vector<GUI::TextAnnotation> annotations = {
        {.Position = {12, 0}, .Text = "On wire"},
        {.Position = {0, 0}, .Text = "Under part"},
    };

    // Element wins over annotation at (0, 0)
    CHECK(GUI::PickAt(elements, wires, {0.0f, 0.0f}, 0.2f, annotations) == GUI::Selection{.Elements = {0}});
    // Annotation wins over wire at (12, 0)
    CHECK(GUI::PickAt(elements, wires, {12.5f, 0.2f}, 0.2f, annotations) == GUI::Selection{.Annotations = {0}});
    // Wire is picked outside the note bounds
    CHECK(GUI::PickAt(elements, wires, {19.5f, 0.0f}, 0.2f, annotations) == GUI::Selection{.Wires = {0}});

    // Box selection includes notes
    const GUI::Selection box = GUI::PickInRectangle(elements, wires, {11.0f, -1.0f}, {14.0f, 1.0f}, annotations);
    CHECK(box.Annotations == std::set<std::size_t>{0});
    CHECK(box.Wires == std::set<std::size_t>{0});

    // PickAll includes every element, wire and annotation
    CHECK(GUI::PickAll(elements, wires, annotations)
          == GUI::Selection{.Elements = {0}, .Wires = {0}, .Annotations = {0, 1}});

    // Toggle and join handle annotation indices
    const GUI::Selection current = {.Annotations = {0}};
    const GUI::Selection picked = {.Annotations = {0, 1}};
    CHECK(GUI::Toggled(current, picked) == GUI::Selection{.Annotations = {1}});
    CHECK(GUI::Joined(current, picked) == GUI::Selection{.Annotations = {0, 1}});

    // Single selection getters stay mutually exclusive
    GUI::Schematic schematic;
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::RESISTOR, {0, 0}, GUI::Rotation::R0));
    schematic.AddAnnotation({.Position = {5, 5}, .Text = "Gain = 10"});
    schematic.SelectAnnotation(0);
    CHECK(schematic.GetSelectedElement() == nullptr);
    REQUIRE(schematic.GetSelectedAnnotation() != nullptr);
    CHECK(schematic.GetSelectedAnnotation()->Text == "Gain = 10");
}

TEST_CASE("Annotations copy and paste with an offset, including note-only selections", "[text_annotation]") {
    GUI::Schematic schematic;
    schematic.AddAnnotation({.Position = {2, 3}, .Text = "Note A", .FontScale = 1.4f});
    schematic.SelectAnnotation(0);

    const std::string copied = GUI::CopySelection(schematic.GetElements(),
                                                  schematic.GetWires(),
                                                  schematic.GetSelection(),
                                                  schematic.GetSubcircuits(),
                                                  schematic.GetLibraryModels(),
                                                  schematic.GetAnnotations());
    CHECK(GUI::LooksLikeCopiedSchematic(copied));

    auto parsed = GUI::ParseCopiedSchematic(copied);
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->Annotations.size() == 1);
    CHECK(parsed->Annotations[0] == GUI::TextAnnotation{{2, 3}, "Note A", 1.4f});

    GUI::MovePivotTo(*parsed, {10, 8});
    CHECK(parsed->Annotations[0].Position == GUI::GridPoint{10, 8});

    GUI::BlockSession blocks(schematic);
    REQUIRE_FALSE(GUI::PlacePastedGroup(schematic, blocks, *parsed).has_value());
    REQUIRE(schematic.GetAnnotations().size() == 2);
    CHECK(schematic.GetAnnotation(1) == GUI::TextAnnotation{{10, 8}, "Note A", 1.4f});
    CHECK(schematic.IsAnnotationSelected(1));
}

TEST_CASE("Annotations round-trip through schematic JSON and stay backward compatible", "[text_annotation]") {
    const std::vector<GUI::TextAnnotation> notes = {
        {.Position = {-3, 5}, .Text = "Plain note", .FontScale = 1.0f},
        {.Position = {10, 2}, .Text = "Line 1\nLine 2 & <xml>", .FontScale = 2.0f},
    };
    const std::string saved = GUI::SaveSchematic({}, {}, {}, {}, {}, {}, notes);
    const nlohmann::json parsed = nlohmann::json::parse(saved);
    REQUIRE(parsed.contains("annotations"));
    // Default scale is omitted to keep files concise
    CHECK_FALSE(parsed["annotations"][0].contains("font_scale"));
    CHECK(parsed["annotations"][1]["font_scale"] == Catch::Approx(2.0));

    const auto loaded = GUI::LoadSchematic(saved);
    REQUIRE(loaded.has_value());
    CHECK(loaded->Warnings.empty());
    CHECK(loaded->Annotations == notes);

    // Legacy file with no "annotations" key loads cleanly without warnings
    const std::string legacy = R"({
        "format": "imcsim-schematic",
        "version": 1,
        "elements": [],
        "wires": [],
        "simulation": {}
    })";
    const auto legacy_loaded = GUI::LoadSchematic(legacy);
    REQUIRE(legacy_loaded.has_value());
    CHECK(legacy_loaded->Warnings.empty());
    CHECK(legacy_loaded->Annotations.empty());

    // Invalid annotation entries are skipped with warnings; invalid scale resets to 1.0
    const std::string malformed = R"({
        "format": "imcsim-schematic",
        "version": 1,
        "elements": [],
        "wires": [],
        "annotations": [
            "bad",
            {"position": [1, 2]},
            {"position": [3, 4], "text": "Ok", "font_scale": -5}
        ]
    })";
    const auto malformed_loaded = GUI::LoadSchematic(malformed);
    REQUIRE(malformed_loaded.has_value());
    CHECK(malformed_loaded->Warnings.size() == 3);
    REQUIRE(malformed_loaded->Annotations.size() == 1);
    CHECK(malformed_loaded->Annotations[0] == GUI::TextAnnotation{{3, 4}, "Ok", 1.0f});
}

TEST_CASE("Annotations emit nothing in the SPICE netlist or connectivity", "[text_annotation]") {
    GUI::Schematic schematic = MakeDividerSchematic();
    const std::string netlist_before = schematic.BuildSpiceNetlist();
    const std::size_t entries_before = schematic.GetCircuit().GetEntries().size();
    const int nodes_before = schematic.GetCircuit().GetNodeCount();

    schematic.AddAnnotation({.Position = {0, -2}, .Text = "R1 pulls down node 1\nV_in = 5V", .FontScale = 1.5f});
    schematic.AddAnnotation({.Position = {5, 5}, .Text = "Do not simulate"});

    CHECK(schematic.BuildSpiceNetlist() == netlist_before);
    CHECK(schematic.GetCircuit().GetEntries().size() == entries_before);
    CHECK(schematic.GetCircuit().GetNodeCount() == nodes_before);
    CHECK_FALSE(schematic.GetConnectivity().GetNode({0, -2}).has_value());
    CHECK_FALSE(schematic.GetConnectivity().GetNode({5, 5}).has_value());
}

TEST_CASE("SVG export includes single-line and multiline annotation text", "[text_annotation]") {
    TestSupport::HeadlessImGui context;
    ImGui::NewFrame();
    GUI::Schematic schematic = MakeDividerSchematic();
    schematic.AddAnnotation({.Position = {4, -2}, .Text = "Filter stage\nGain & <phase>", .FontScale = 1.2f});

    const auto svg = GUI::RenderSchematicSvg(schematic, GUI::SymbolStyle::IEC, false, false);
    REQUIRE(svg.has_value());
    CHECK_THAT(*svg, ContainsSubstring("Filter stage"));
    CHECK_THAT(*svg, ContainsSubstring("Gain &amp; &lt;phase&gt;"));

    // Annotation-only schematic is not considered empty for SVG export
    GUI::Schematic note_only;
    note_only.AddAnnotation({.Position = {0, 0}, .Text = "Standalone note"});
    const auto note_svg = GUI::RenderSchematicSvg(note_only, GUI::SymbolStyle::IEC, false, true);
    REQUIRE(note_svg.has_value());
    CHECK_THAT(*note_svg, ContainsSubstring("Standalone note"));
    ImGui::EndFrame();
    context.FinishFrame();
}
