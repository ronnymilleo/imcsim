/**
 * @file    screenshot_annotations_tests.cpp
 * @brief   Tests for screenshot CLI parsing, annotation color parsing, anchor resolution and foreground overlay
 *          drawing.
 */

#include "screenshot_annotations.h"
#include "screenshot_runner.h"

#include "app_frame.h"
#include "circuit/components/component.h"
#include "headless_imgui.h"
#include "imgui.h"
#include "overlays/glow_renderer.h"
#include "schematic/element_factory.h"
#include "simulation/simulation_backend.h"
#include "windows/spice_import_dialog.h"
#include <array>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <filesystem>
#include <string_view>
#include <vector>

namespace {

/**
 * @class   BackendRestorer
 * @brief   Restores the default test simulation backend after AppFrame::Update() switches it to its preference.
 */
class BackendRestorer {
public:
    BackendRestorer() = default;

    ~BackendRestorer() { Core::SetBackend(nullptr); }

    BackendRestorer(const BackendRestorer &) = delete;
    BackendRestorer &operator=(const BackendRestorer &) = delete;
};

void PumpHeadlessFrames(TestSupport::HeadlessImGui &gui, GUI::AppFrame &frame, const int count) {
    for (int i = 0; i < count; ++i) {
        frame.Update();
        gui.FinishFrame();
    }
}

} // namespace

TEST_CASE("ParseAnnotationColor reads 6-digit and 8-digit hex colors and rejects malformed strings", "[screenshot]") {
    const std::optional<ImU32> coral = GUI::ParseAnnotationColor("#FF4D4F");
    REQUIRE(coral.has_value());
    CHECK(*coral == IM_COL32(255, 77, 79, 255));

    const std::optional<ImU32> translucent = GUI::ParseAnnotationColor("10203080");
    REQUIRE(translucent.has_value());
    CHECK(*translucent == IM_COL32(0x10, 0x20, 0x30, 0x80));

    CHECK_FALSE(GUI::ParseAnnotationColor("").has_value());
    CHECK_FALSE(GUI::ParseAnnotationColor("#12345").has_value());
    CHECK_FALSE(GUI::ParseAnnotationColor("#GGGGGG").has_value());
}

TEST_CASE("ParseScreenshotCli ignores normal launches and parses manifest, output-dir and shot filter",
          "[screenshot]") {
    const std::array<std::string_view, 0> empty_args{};
    const auto normal = GUI::ParseScreenshotCli(empty_args);
    REQUIRE(normal.has_value());
    CHECK_FALSE(normal->has_value());

    const std::array<std::string_view, 6> capture_args =
        {"--capture-screenshots", "tools/docs_images/shots.json", "--output-dir", "docs/images", "--only", "tutorial"};
    const auto parsed = GUI::ParseScreenshotCli(capture_args);
    REQUIRE(parsed.has_value());
    REQUIRE(parsed->has_value());
    CHECK((*parsed)->ManifestPath == std::filesystem::path("tools/docs_images/shots.json"));
    REQUIRE((*parsed)->OutputDir.has_value());
    CHECK(*(*parsed)->OutputDir == std::filesystem::path("docs/images"));
    CHECK((*parsed)->OnlyShot == "tutorial");

    const std::array<std::string_view, 1> missing_manifest = {"--capture-screenshots"};
    CHECK_FALSE(GUI::ParseScreenshotCli(missing_manifest).has_value());

    const std::array<std::string_view, 3> missing_only = {"--capture-screenshots", "shots.json", "--only"};
    CHECK_FALSE(GUI::ParseScreenshotCli(missing_only).has_value());
}

TEST_CASE("Screenshot anchors resolve pixel, viewport, ImGui window, schematic component and world grid targets",
          "[screenshot]") {
    const BackendRestorer restore_backend;
    TestSupport::HeadlessImGui gui;
    GUI::GlowRenderer glow;
    GUI::AppFrame frame(glow);

    auto resistor = GUI::CreateElement(Core::ComponentType::RESISTOR, {6, 8}, GUI::Rotation::R0);
    resistor->GetComponent().SetName("R1");
    frame.GetSchematic().AddElement(std::move(resistor));
    PumpHeadlessFrames(gui, frame, 3);

    // Explicit pixel anchor plus offset
    const std::optional<ImVec2> pixel =
        GUI::ResolveAnchorPoint({.Pixel = ImVec2{100.0f, 50.0f}, .Offset = {12.0f, -4.0f}}, frame);
    REQUIRE(pixel.has_value());
    CHECK(pixel->x == Catch::Approx(112.0f));
    CHECK(pixel->y == Catch::Approx(46.0f));

    // Active Schematic window bounds and missing window fallback
    const auto schematic_bounds = GUI::ResolveAnchorBounds({.Window = "Schematic"}, frame);
    REQUIRE(schematic_bounds.has_value());
    CHECK(schematic_bounds->second.x > schematic_bounds->first.x);
    CHECK(schematic_bounds->second.y > schematic_bounds->first.y);
    CHECK_FALSE(GUI::ResolveAnchorBounds({.Window = "NoSuchWindow"}, frame).has_value());

    // Component designator bounds and center match the world grid position of R1
    const auto r1_bounds = GUI::ResolveAnchorBounds({.Component = "R1"}, frame);
    REQUIRE(r1_bounds.has_value());
    const std::optional<ImVec2> r1_center = GUI::ResolveAnchorPoint({.Component = "R1"}, frame);
    const std::optional<ImVec2> grid_point = GUI::ResolveAnchorPoint({.Grid = ImVec2{6.0f, 8.0f}}, frame);
    REQUIRE(r1_center.has_value());
    REQUIRE(grid_point.has_value());
    CHECK(std::abs(r1_center->x - grid_point->x) < 1.0f);
    CHECK(std::abs(r1_center->y - grid_point->y) < 25.0f);
    CHECK_FALSE(GUI::ResolveAnchorPoint({.Component = "R99"}, frame).has_value());
}

TEST_CASE("DrawScreenshotAnnotations emits foreground draw geometry for boxes, circles, arrows and callouts",
          "[screenshot]") {
    const BackendRestorer restore_backend;
    TestSupport::HeadlessImGui gui;
    GUI::GlowRenderer glow;
    GUI::AppFrame frame(glow);

    auto diode = GUI::CreateElement(Core::ComponentType::DIODE, {10, 5}, GUI::Rotation::R0);
    diode->GetComponent().SetName("D1");
    frame.GetSchematic().AddElement(std::move(diode));
    PumpHeadlessFrames(gui, frame, 2);

    const std::vector<GUI::ScreenshotAnnotation> annotations = {
        {.Shape = GUI::AnnotationShape::BOX,
         .At = {.Pixel = ImVec2{120.0f, 60.0f}},
         .Size = {80.0f, 32.0f},
         .Filled = true},
        {.Shape = GUI::AnnotationShape::CIRCLE, .At = {.Component = "D1"}, .Padding = 8.0f, .Filled = true},
        {.Shape = GUI::AnnotationShape::ARROW,
         .From = {.Grid = ImVec2{14.0f, 3.0f}},
         .To = {.Grid = ImVec2{10.0f, 5.0f}},
         .Label = "Cathode"},
        {.Shape = GUI::AnnotationShape::CALLOUT,
         .At = {.Window = "Schematic", .Rel = {0.2f, 0.2f}},
         .Number = 1,
         .Label = "Step one"},
    };

    int drawn_vertices = 0;
    frame.Update([&] {
        ImDrawList *fg = ImGui::GetForegroundDrawList();
        const int before = fg->VtxBuffer.Size;
        GUI::DrawScreenshotAnnotations(fg, annotations, frame);
        drawn_vertices = fg->VtxBuffer.Size - before;
    });
    gui.FinishFrame();
    CHECK(drawn_vertices > 40);
}

TEST_CASE("SpiceImportDialog::SetPinSide updates matching subcircuit pin edges", "[screenshot]") {
    GUI::SpiceImportDialog dialog;
    Core::SpiceLibrary library;
    library.Subcircuits.push_back(
        {.Name = "AMP", .Ports = {"INP", "INN", "VP", "VN", "OUT"}, .Text = ".subckt AMP INP INN VP VN OUT\n.ends"});
    dialog.Open("vendor.lib", std::move(library));

    CHECK(dialog.SetPinSide("VN", Core::PinSide::BOTTOM));
    CHECK_FALSE(dialog.SetPinSide("MISSING_PIN", Core::PinSide::TOP));
}
