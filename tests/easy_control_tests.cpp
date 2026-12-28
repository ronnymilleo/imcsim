/**
 * @file    easy_control_tests.cpp
 * @brief   Tests for Easy Control auto-discovery, layout editing, Undo/Redo and JSON persistence.
 */

#include "schematic/easy_control.h"
#include "schematic/element_factory.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <vector>

namespace {

std::unique_ptr<GUI::UIElement> MakePart(const Core::ComponentType type, const std::string &name, const int x = 0) {
    auto element = GUI::CreateElement(type, {x, 0}, GUI::Rotation::R0);
    element->GetComponent().SetName(name);
    return element;
}

std::vector<std::string> CollectNames(const std::vector<GUI::EasyControlItem> &items) {
    std::vector<std::string> names;
    names.reserve(items.size());
    for (const GUI::EasyControlItem &item : items) {
        names.push_back(item.ComponentName);
    }
    return names;
}

} // namespace

TEST_CASE("Easy Control discovers every interactive component type and skips passive or fixed parts",
          "[easy_control]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(MakePart(Core::ComponentType::RESISTOR, "R1", 0));
    elements.push_back(MakePart(Core::ComponentType::POTENTIOMETER, "RV1", 2));
    elements.push_back(MakePart(Core::ComponentType::CAPACITOR, "C1", 4));
    elements.push_back(MakePart(Core::ComponentType::DUAL_POTENTIOMETER, "RV2", 6));
    elements.push_back(MakePart(Core::ComponentType::OP_AMP, "U1", 8));
    elements.push_back(MakePart(Core::ComponentType::SWITCH, "SW1", 10));
    elements.push_back(MakePart(Core::ComponentType::SPDT, "SW2", 12));
    elements.push_back(MakePart(Core::ComponentType::DPDT, "SW3", 14));
    elements.push_back(MakePart(Core::ComponentType::TPDT, "SW4", 16));
    elements.push_back(MakePart(Core::ComponentType::PUSH_BUTTON, "PB1", 18));
    elements.push_back(MakePart(Core::ComponentType::LOGIC_INPUT, "IN1", 20));
    elements.push_back(MakePart(Core::ComponentType::GROUND, "GND1", 22));
    elements.push_back(MakePart(Core::ComponentType::VCC, "VCC1", 24));

    const GUI::EasyControlLayout layout;
    const std::vector<GUI::EasyControlItem> items = GUI::BuildEasyControlItems(elements, layout);
    const std::vector<std::string> expected = {"RV1", "RV2", "SW1", "SW2", "SW3", "SW4", "PB1", "IN1"};
    CHECK(CollectNames(items) == expected);
    CHECK(items[0].Action == GUI::LiveAction::TURN);
    CHECK(items[1].Action == GUI::LiveAction::TURN);
    CHECK(items[2].Action == GUI::LiveAction::FLIP);
    CHECK(items[6].Action == GUI::LiveAction::HOLD);
    CHECK(items[7].Action == GUI::LiveAction::FLIP);
    // Display label falls back to the component reference name when no override exists
    CHECK(items[0].DisplayLabel == "RV1");
}

TEST_CASE("Easy Control applies overrides, hides trimpots, appends unlisted parts, and skips stale names",
          "[easy_control]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(MakePart(Core::ComponentType::POTENTIOMETER, "RV1", 0));
    elements.push_back(MakePart(Core::ComponentType::POTENTIOMETER, "RV2", 2));
    elements.push_back(MakePart(Core::ComponentType::POTENTIOMETER, "RV_BIAS", 4));
    elements.push_back(MakePart(Core::ComponentType::SWITCH, "SW1", 6));

    GUI::EasyControlLayout layout;
    layout.Entries = {
        {.ComponentName = "MISSING"},
        {.ComponentName = "RV2", .Label = "Treble", .Group = "Tone Stack", .IsBipolar = true},
        {.ComponentName = "RV_BIAS", .Label = "Bias Trim", .Group = "Internal", .IsHidden = true},
        {.ComponentName = "RV2", .Label = "Duplicate"},
    };

    const std::vector<GUI::EasyControlItem> visible = GUI::BuildEasyControlItems(elements, layout);
    REQUIRE(visible.size() == 3);
    CHECK(CollectNames(visible) == std::vector<std::string>{"RV2", "RV1", "SW1"});
    CHECK(visible[0].DisplayLabel == "Treble");
    CHECK(visible[0].Group == "Tone Stack");
    CHECK(visible[0].IsBipolar);
    CHECK(visible[1].DisplayLabel == "RV1");

    const std::vector<GUI::EasyControlItem> all = GUI::BuildEasyControlItems(elements, layout, true);
    CHECK(CollectNames(all) == std::vector<std::string>{"RV2", "RV_BIAS", "RV1", "SW1"});
    CHECK(all[1].IsHidden);

    GUI::PruneEasyControlLayout(layout, elements);
    REQUIRE(layout.Entries.size() == 2);
    CHECK(layout.Entries[0].ComponentName == "RV2");
    CHECK(layout.Entries[0].Label == "Treble");
    CHECK(layout.Entries[1].ComponentName == "RV_BIAS");
}

TEST_CASE("Moving and ensuring Easy Control entries keeps order normalized and respects boundaries", "[easy_control]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(MakePart(Core::ComponentType::POTENTIOMETER, "RV1", 0));
    elements.push_back(MakePart(Core::ComponentType::POTENTIOMETER, "RV2", 2));
    elements.push_back(MakePart(Core::ComponentType::SWITCH, "SW1", 4));

    GUI::EasyControlLayout layout;
    GUI::EasyControlEntry &entry = GUI::EnsureEasyControlEntry(layout, "RV2");
    entry.Label = "Mid";
    CHECK(&GUI::EnsureEasyControlEntry(layout, "RV2") == &layout.Entries[0]);

    // Sync puts RV2 first (preserving its override), then unlisted RV1 and SW1
    CHECK_FALSE(GUI::MoveEasyControlEntry(layout, elements, "RV2", -1));
    CHECK(GUI::MoveEasyControlEntry(layout, elements, "RV2", 1));
    CHECK(CollectNames(GUI::BuildEasyControlItems(elements, layout)) == std::vector<std::string>{"RV1", "RV2", "SW1"});
    CHECK(GUI::MoveEasyControlEntry(layout, elements, "SW1", -2));
    CHECK(CollectNames(GUI::BuildEasyControlItems(elements, layout)) == std::vector<std::string>{"SW1", "RV1", "RV2"});
    CHECK_FALSE(GUI::MoveEasyControlEntry(layout, elements, "RV2", 1));
    CHECK_FALSE(GUI::MoveEasyControlEntry(layout, elements, "UNKNOWN", -1));
    CHECK_FALSE(GUI::MoveEasyControlEntry(layout, elements, "SW1", 0));
}

TEST_CASE("Easy Control follows component renames and supports Undo/Redo without bumping circuit version",
          "[easy_control][schematic]") {
    GUI::Schematic schematic;
    schematic.AddElement(MakePart(Core::ComponentType::POTENTIOMETER, "RV1", 0));
    schematic.AddElement(MakePart(Core::ComponentType::SWITCH, "SW1", 4));
    schematic.CommitUndoStep();
    const std::size_t initial_circuit_version = schematic.GetCircuitVersion();

    GUI::EasyControlLayout layout;
    layout.Style = GUI::EasyControlStyle::VERTICAL_FADER;
    layout.Entries = {{.ComponentName = "RV1", .Label = "100 Hz", .Group = "EQ", .IsBipolar = true}};
    schematic.SetEasyControl(layout);
    CHECK(schematic.IsModified());
    // Presentation-only changes keep simulation results valid
    CHECK(schematic.GetCircuitVersion() == initial_circuit_version);
    schematic.CommitUndoStep();

    REQUIRE(schematic.RenameElement(0, "RV_BASS").has_value());
    CHECK(schematic.GetEasyControl().Entries[0].ComponentName == "RV_BASS");
    CHECK(schematic.GetEasyControl().Entries[0].Label == "100 Hz");
    schematic.CommitUndoStep();

    schematic.Undo();
    CHECK(schematic.GetEasyControl().Entries[0].ComponentName == "RV1");
    schematic.Undo();
    CHECK(schematic.GetEasyControl().IsDefault());
    schematic.Redo();
    CHECK(schematic.GetEasyControl().Style == GUI::EasyControlStyle::VERTICAL_FADER);
    CHECK(schematic.GetEasyControl().Entries[0].ComponentName == "RV1");
    schematic.Redo();
    CHECK(schematic.GetEasyControl().Entries[0].ComponentName == "RV_BASS");
}

TEST_CASE("Easy Control serializes cleanly to schematic JSON and omits defaults", "[easy_control][schematic_file]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(MakePart(Core::ComponentType::POTENTIOMETER, "RV1", 0));
    elements.push_back(MakePart(Core::ComponentType::POTENTIOMETER, "RV_BIAS", 4));

    // Default layout is omitted so files without Easy Control stay minimal
    const std::string default_json = GUI::SaveSchematic(elements, {}, {}, {});
    CHECK(default_json.find("\"easy_control\"") == std::string::npos);
    const auto loaded_default = GUI::LoadSchematic(default_json);
    REQUIRE(loaded_default.has_value());
    CHECK(loaded_default->Warnings.empty());
    CHECK(loaded_default->EasyControl.IsDefault());

    // All three styles and every optional field round-trip accurately
    for (const GUI::EasyControlStyle style : {GUI::EasyControlStyle::KNOB,
                                              GUI::EasyControlStyle::VERTICAL_FADER,
                                              GUI::EasyControlStyle::HORIZONTAL_SLIDER}) {
        GUI::EasyControlLayout layout;
        layout.Style = style;
        layout.ShowGroups = false;
        layout.Entries = {
            {.ComponentName = "RV1", .Label = "Drive", .Group = "Gain", .IsHidden = false, .IsBipolar = true},
            {.ComponentName = "RV_BIAS", .Label = "Bias", .Group = "Internal", .IsHidden = true, .IsBipolar = false},
        };
        const std::string text = GUI::SaveSchematic(elements, {}, {}, {}, {}, {}, {}, layout);
        CHECK(text.find("\"easy_control\"") != std::string::npos);
        const auto loaded = GUI::LoadSchematic(text);
        REQUIRE(loaded.has_value());
        CHECK(loaded->Warnings.empty());
        CHECK(loaded->EasyControl == layout);
    }
}

TEST_CASE("Malformed easy_control JSON warns and falls back safely without failing the schematic load",
          "[easy_control][schematic_file]") {
    const std::string bad_block = R"({
        "format": "imcsim-schematic",
        "version": 1,
        "elements": [],
        "wires": [],
        "simulation": {},
        "easy_control": "not-an-object"
    })";
    const auto loaded_bad_block = GUI::LoadSchematic(bad_block);
    REQUIRE(loaded_bad_block.has_value());
    CHECK_FALSE(loaded_bad_block->Warnings.empty());
    CHECK(loaded_bad_block->EasyControl.IsDefault());

    const std::string bad_fields = R"({
        "format": "imcsim-schematic",
        "version": 1,
        "elements": [],
        "wires": [],
        "simulation": {},
        "easy_control": {
            "style": "dial",
            "show_groups": "yes",
            "entries": [
                42,
                {"component": ""},
                {"component": "VR1", "label": 123, "group": "Tone", "hidden": "nope", "bipolar": true},
                {"component": "VR1", "label": "Duplicate"}
            ]
        }
    })";
    const auto loaded_bad_fields = GUI::LoadSchematic(bad_fields);
    REQUIRE(loaded_bad_fields.has_value());
    CHECK(loaded_bad_fields->Warnings.size() >= 6);
    CHECK(loaded_bad_fields->EasyControl.Style == GUI::EasyControlStyle::KNOB);
    CHECK(loaded_bad_fields->EasyControl.ShowGroups);
    REQUIRE(loaded_bad_fields->EasyControl.Entries.size() == 1);
    const GUI::EasyControlEntry &entry = loaded_bad_fields->EasyControl.Entries[0];
    CHECK(entry.ComponentName == "VR1");
    CHECK(entry.Label.empty());
    CHECK(entry.Group == "Tone");
    CHECK_FALSE(entry.IsHidden);
    CHECK(entry.IsBipolar);
}
