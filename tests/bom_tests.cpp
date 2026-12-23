/**
 * @file    bom_tests.cpp
 * @brief   Tests for Bill of Materials extraction, natural designator sorting, Markdown/CSV formatting and the BOM
 *          window.
 */

#include "schematic/bom.h"

#include "app_frame.h"
#include "circuit/components/bjt.h"
#include "circuit/components/component.h"
#include "circuit/components/subcircuit.h"
#include "headless_imgui.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "overlays/glow_renderer.h"
#include "schematic/element_factory.h"
#include "schematic/examples.h"
#include "schematic/schematic.h"
#include "schematic/text_annotation.h"
#include "simulation/simulation_backend.h"
#include "windows/bom_window.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <format>
#include <memory>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GUI {

static std::ostream &operator<<(std::ostream &stream, const BomRow &row) {
    return stream << std::format("{{{}, {}, qty={}, [{}]}}",
                                 row.Type,
                                 row.ValueOrModel,
                                 row.Quantity,
                                 JoinBomDesignators(row.Designators));
}

} // namespace GUI

namespace {

/**
 * @class   BackendRestorer
 * @brief   Puts the default backend of the tests back when it goes, since AppFrame::Update() switches the global
 *          backend to the one its preferences name.
 */
class BackendRestorer {
public:
    BackendRestorer() = default;

    ~BackendRestorer() { Core::SetBackend(nullptr); }

    BackendRestorer(const BackendRestorer &) = delete;
    BackendRestorer &operator=(const BackendRestorer &) = delete;
};

constexpr int HEADLESS_FRAMES = 3;

std::unique_ptr<GUI::UIElement> MakePart(const Core::ComponentType type,
                                         const std::string_view name = {},
                                         const std::optional<double> value = std::nullopt) {
    auto element = GUI::CreateElement(type, {0, 0}, GUI::Rotation::R0);
    if (!name.empty()) {
        element->GetComponent().SetName(std::string(name));
    }
    if (value) {
        element->GetComponent().SetValue(*value);
    }
    return element;
}

void DrawBomFrames(TestSupport::HeadlessImGui &gui, GUI::BomWindow &window) {
    for (int frame = 0; frame < HEADLESS_FRAMES; ++frame) {
        ImGui::NewFrame();
        window.Render();
        ImGui::Render();
        gui.FinishFrame();
    }
}

GUI::LoadedSchematic LoadExampleByFile(const std::string_view file_name) {
    const auto found = std::ranges::find(GUI::GetExamples(), file_name, &GUI::Example::FileName);
    REQUIRE(found != GUI::GetExamples().end());
    auto loaded = GUI::LoadExample(*found);
    REQUIRE(loaded);
    return std::move(*loaded);
}

} // namespace

TEST_CASE("An empty schematic produces an empty BOM and header-only Markdown and CSV exports", "[bom]") {
    const GUI::Schematic schematic;
    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    CHECK(rows.empty());
    CHECK(GUI::FormatBomMarkdown(rows)
          == "| Type | Value / Model | Qty | Designators |\n"
             "| --- | --- | --- | --- |\n");
    CHECK(GUI::FormatBomCsv(rows) == "Type,Value / Model,Quantity,Designators\n");
}

TEST_CASE("BOM groups identical parts by type and value or model and sorts rows deterministically", "[bom]") {
    GUI::Schematic schematic;
    schematic.AddElement(MakePart(Core::ComponentType::RESISTOR, {}, 10e3));
    schematic.AddElement(MakePart(Core::ComponentType::CAPACITOR, {}, 100e-9));
    schematic.AddElement(MakePart(Core::ComponentType::RESISTOR, {}, 10e3));
    schematic.AddElement(MakePart(Core::ComponentType::RESISTOR, {}, 1e3));
    schematic.AddElement(MakePart(Core::ComponentType::NPN));
    schematic.AddElement(MakePart(Core::ComponentType::NPN));

    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 4);

    // Rows are ordered deterministically by (Type, ValueOrModel)
    CHECK(rows[0] == GUI::BomRow{.Type = "Capacitor", .ValueOrModel = "100n", .Quantity = 1, .Designators = {"C1"}});
    CHECK(
        rows[1]
        == GUI::BomRow{.Type = "NPN transistor", .ValueOrModel = "2N3904", .Quantity = 2, .Designators = {"Q1", "Q2"}});
    CHECK(rows[2]
          == GUI::BomRow{.Type = "Resistor", .ValueOrModel = "10k", .Quantity = 2, .Designators = {"R1", "R2"}});
    CHECK(rows[3] == GUI::BomRow{.Type = "Resistor", .ValueOrModel = "1k", .Quantity = 1, .Designators = {"R3"}});
}

TEST_CASE("BOM sorts designators in natural numeric order", "[bom]") {
    GUI::Schematic schematic;
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(MakePart(Core::ComponentType::RESISTOR, "R10", 4.7e3));
    elements.push_back(MakePart(Core::ComponentType::RESISTOR, "R2", 4.7e3));
    elements.push_back(MakePart(Core::ComponentType::RESISTOR, "R1", 4.7e3));
    elements.push_back(MakePart(Core::ComponentType::RESISTOR, "R20", 4.7e3));
    elements.push_back(MakePart(Core::ComponentType::RESISTOR, "R3", 4.7e3));
    schematic.Replace(std::move(elements), {}, {});

    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].Quantity == 5);
    CHECK(rows[0].Designators == std::vector<std::string>{"R1", "R2", "R3", "R10", "R20"});
}

TEST_CASE("BOM skips schematic markers, probes, logic displays and text annotations", "[bom]") {
    GUI::Schematic schematic;
    schematic.AddElement(MakePart(Core::ComponentType::RESISTOR, {}, 1e3));
    for (const Core::ComponentType marker : {Core::ComponentType::GROUND,
                                             Core::ComponentType::NET_LABEL,
                                             Core::ComponentType::BUS_TAP,
                                             Core::ComponentType::PIN,
                                             Core::ComponentType::INITIAL_VOLTAGE,
                                             Core::ComponentType::NODESET,
                                             Core::ComponentType::LOOP_PROBE,
                                             Core::ComponentType::LOGIC_OUTPUT,
                                             Core::ComponentType::SEVEN_SEGMENT}) {
        schematic.AddElement(GUI::CreateElement(marker, {2, 2}, GUI::Rotation::R0));
    }
    schematic.AddAnnotation(GUI::TextAnnotation{.Position = {4, 4}, .Text = "Bypass cap close to pin"});

    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].Type == "Resistor");
    CHECK(rows[0].Quantity == 1);
    CHECK(rows[0].Designators == std::vector<std::string>{"R1"});
}

TEST_CASE("BOM includes hierarchical block instances using their definition name as value or model", "[bom]") {
    GUI::Schematic schematic;
    std::vector<std::unique_ptr<GUI::UIElement>> elements;

    auto block_a = GUI::CreateElement(Core::ComponentType::SUBCIRCUIT, {0, 0}, GUI::Rotation::R0);
    auto &inst_a = static_cast<Core::SubcircuitInstance &>(block_a->GetComponent());
    inst_a.SetName("X2");
    inst_a.SetDefinitionName("RC_LOWPASS");
    elements.push_back(std::move(block_a));

    auto block_b = GUI::CreateElement(Core::ComponentType::SUBCIRCUIT, {10, 0}, GUI::Rotation::R0);
    auto &inst_b = static_cast<Core::SubcircuitInstance &>(block_b->GetComponent());
    inst_b.SetName("X1");
    inst_b.SetDefinitionName("RC_LOWPASS");
    elements.push_back(std::move(block_b));

    schematic.Replace(std::move(elements), {}, {});
    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 1);
    CHECK(
        rows[0]
        == GUI::BomRow{.Type = "Subcircuit", .ValueOrModel = "RC_LOWPASS", .Quantity = 2, .Designators = {"X1", "X2"}});
}

TEST_CASE("BOM Markdown formatter escapes pipe characters", "[bom]") {
    const std::array<GUI::BomRow, 1> rows = {
        GUI::BomRow{.Type = "Behavioral voltage source (B)",
                    .ValueOrModel = "V=A|B",
                    .Quantity = 1,
                    .Designators = {"B1"}},
    };
    const std::string markdown = GUI::FormatBomMarkdown(rows);
    CHECK(markdown
          == "| Type | Value / Model | Qty | Designators |\n"
             "| --- | --- | --- | --- |\n"
             "| Behavioral voltage source (B) | V=A\\|B | 1 | B1 |\n");
}

TEST_CASE("BOM CSV formatter quotes commas, quotes and newlines per RFC 4180", "[bom]") {
    const std::array<GUI::BomRow, 2> rows = {
        GUI::BomRow{.Type = "Resistor", .ValueOrModel = "10k", .Quantity = 2, .Designators = {"R1", "R2"}},
        GUI::BomRow{.Type = "Op-amp", .ValueOrModel = "Custom \"A\"\nline", .Quantity = 1, .Designators = {"U1"}},
    };
    const std::string csv = GUI::FormatBomCsv(rows);
    CHECK(csv
          == "Type,Value / Model,Quantity,Designators\n"
             "Resistor,10k,2,\"R1, R2\"\n"
             "Op-amp,\"Custom \"\"A\"\"\nline\",1,U1\n");
}

TEST_CASE("BOM extracts expected parts from loaded example schematics", "[bom]") {
    {
        GUI::LoadedSchematic loaded = LoadExampleByFile("common_emitter_amplifier.imcsim");
        GUI::Schematic schematic;
        schematic.Replace(std::move(loaded.Elements),
                          std::move(loaded.Wires),
                          std::move(loaded.Settings),
                          std::move(loaded.Subcircuits),
                          std::move(loaded.Models),
                          std::move(loaded.Annotations));
        const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
        CHECK(std::ranges::contains(
            rows,
            GUI::BomRow{.Type = "Resistor", .ValueOrModel = "10k", .Quantity = 2, .Designators = {"R2", "R5"}}));
        CHECK(std::ranges::contains(
            rows,
            GUI::BomRow{.Type = "NPN transistor", .ValueOrModel = "2N3904", .Quantity = 1, .Designators = {"Q1"}}));
        CHECK(std::ranges::contains(
            rows,
            GUI::BomRow{.Type = "VCC supply", .ValueOrModel = "12V", .Quantity = 1, .Designators = {"V1"}}));
        // Four Ground markers in the example must not appear
        CHECK_FALSE(std::ranges::any_of(rows, [](const GUI::BomRow &row) { return row.Type == "Ground"; }));
    }

    {
        GUI::LoadedSchematic loaded = LoadExampleByFile("rc_blocks.imcsim");
        GUI::Schematic schematic;
        schematic.Replace(std::move(loaded.Elements),
                          std::move(loaded.Wires),
                          std::move(loaded.Settings),
                          std::move(loaded.Subcircuits),
                          std::move(loaded.Models),
                          std::move(loaded.Annotations));
        const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
        CHECK(std::ranges::contains(rows,
                                    GUI::BomRow{.Type = "Subcircuit",
                                                .ValueOrModel = "RC_LOWPASS",
                                                .Quantity = 2,
                                                .Designators = {"X1", "X2"}}));
    }
}

TEST_CASE("BomWindow starts closed and updates live when the schematic changes", "[bom]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;
    GUI::BomWindow window(schematic);
    CHECK_FALSE(window.IsOpen());
    CHECK(window.GetWindowTitle() == "Bill of Materials");

    window.SetOpen(true);
    DrawBomFrames(gui, window);
    const ImGuiWindow *drawn = ImGui::FindWindowByName(window.GetWindowTitle().c_str());
    REQUIRE(drawn != nullptr);
    CHECK(drawn->Active);
    CHECK(window.GetRows().empty());

    schematic.AddElement(MakePart(Core::ComponentType::RESISTOR, {}, 4.7e3));
    DrawBomFrames(gui, window);
    REQUIRE(window.GetRows().size() == 1);
    CHECK(window.GetRows()[0].ValueOrModel == "4.7k");
}

TEST_CASE("AppFrame keeps the Bill of Materials window closed on startup and updates cleanly", "[bom]") {
    const BackendRestorer restore_backend;
    TestSupport::HeadlessImGui gui;
    GUI::GlowRenderer glow;
    GUI::AppFrame frame(glow);
    frame.GetSchematic().AddElement(MakePart(Core::ComponentType::RESISTOR, {}, 10e3));
    frame.Update();
    gui.FinishFrame();

    const ImGuiWindow *bom_window = ImGui::FindWindowByName("Bill of Materials");
    CHECK((bom_window == nullptr || !bom_window->Active));
}
