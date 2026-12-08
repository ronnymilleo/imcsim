/**
 * @file    gui_dialogs_headless_tests.cpp
 * @brief   Headless UI tests for PreferencesWindow, BlockDialog/BlockBar, SpiceImportDialog, and PartPicker.
 */

#include "windows/block_dialog.h"
#include "windows/part_picker.h"
#include "windows/preferences_window.h"
#include "windows/spice_import_dialog.h"

#include "circuit/components/subcircuit.h"
#include "circuit/spice_library.h"
#include "headless_imgui.h"
#include "imgui.h"
#include "schematic/block_session.h"
#include "schematic/element_factory.h"
#include "schematic/preferences.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <vector>

namespace {

template <typename DrawFn>
void RunFrame(TestSupport::HeadlessImGui &gui, DrawFn &&draw) {
    ImGui::NewFrame();
    ImGui::SetNextWindowSize({800.0f, 700.0f}, ImGuiCond_Always);
    if (ImGui::Begin("DialogsTestWindow")) {
        draw();
    }
    ImGui::End();
    ImGui::Render();
    gui.FinishFrame();
}

} // namespace

TEST_CASE("PreferencesWindow renders all settings sections and View menu items", "[gui_dialogs]") {
    TestSupport::HeadlessImGui gui;
    GUI::Preferences preferences;
    GUI::PreferencesWindow window(preferences);
    window.SetOpen(true);

    for (int frame = 0; frame < 2; ++frame) {
        ImGui::NewFrame();
        if (ImGui::BeginMainMenuBar()) {
            if (ImGui::BeginMenu("View")) {
                window.DrawViewMenuItems();
                ImGui::EndMenu();
            }
            ImGui::EndMainMenuBar();
        }
        window.Render();
        ImGui::Render();
        gui.FinishFrame();
    }
    CHECK(window.IsOpen());
}

TEST_CASE("SpiceImportDialog opens and renders subcircuits, VDMOS models, and Nodalys diagnostics", "[gui_dialogs]") {
    TestSupport::HeadlessImGui gui;
    GUI::SpiceImportDialog dialog;

    const Core::SpiceLibrary library = Core::ReadSpiceLibrary("* Op-amp and MOSFET library\n"
                                                              ".SUBCKT AMP IN+ IN- VCC VEE OUT PARAMS: GAIN=100\n"
                                                              "R1 IN+ IN- 10k\n"
                                                              "E1 OUT 0 IN+ IN- {GAIN}\n"
                                                              "J1 OUT IN+ 0 JMOD\n"
                                                              ".MODEL JMOD NJF(Vto=-2 Beta=1m)\n"
                                                              ".ENDS AMP\n"
                                                              ".MODEL IRFZ44N VDMOS(Rg=3 Vto=4 Rd=10m Rs=5m Kp=20)\n");
    REQUIRE_FALSE(library.Subcircuits.empty());
    REQUIRE_FALSE(library.Models.empty());

    dialog.Open("sample.lib", library);
    for (int frame = 0; frame < 2; ++frame) {
        RunFrame(gui, [&] {
            const auto imported = dialog.Draw();
            CHECK_FALSE(imported.has_value());
        });
    }
}

TEST_CASE("DrawBlockDialog and DrawBlockBar render open block hierarchy and settings", "[gui_dialogs]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;

    schematic.AddElement(GUI::CreateElement(Core::ComponentType::RESISTOR, {0, 0}, GUI::Rotation::R0));
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::PIN, {-4, 0}, GUI::Rotation::R0));
    schematic.SetSelection({.Elements = {0, 1}, .Wires = {}});

    GUI::BlockSession session(schematic);
    session.RequestCreate();
    session.GetName() = "FILTER";
    session.GetParameters().push_back({.Name = "Gain", .DefaultValue = 2.0});

    for (int frame = 0; frame < 2; ++frame) {
        RunFrame(gui, [&] {
            (void)GUI::DrawBlockDialog(session);
            (void)GUI::DrawBlockBar(session, {20.0f, 20.0f});
        });
    }

    // Create and open a block so DrawBlockDialog edits it and DrawBlockBar renders the breadcrumb trail
    GUI::SavedSubcircuit inner;
    inner.Name = "STAGE";
    inner.Pins = {{.Name = "IN", .Side = Core::PinSide::LEFT}};
    inner.Elements.push_back(GUI::CreateElement(Core::ComponentType::PIN, {0, 0}, GUI::Rotation::R0));
    std::vector<GUI::SavedSubcircuit> defs;
    defs.push_back(std::move(inner));
    schematic.MergeSubcircuits(std::move(defs));
    REQUIRE(session.Open("STAGE").has_value());
    REQUIRE(session.SyncPins().has_value());
    session.RequestDialog();

    for (int frame = 0; frame < 2; ++frame) {
        RunFrame(gui, [&] {
            (void)GUI::DrawBlockDialog(session);
            CHECK_FALSE(GUI::DrawBlockBar(session, {20.0f, 20.0f}).has_value());
        });
    }
}

TEST_CASE("PartPicker opens search field and renders matched parts and blocks", "[gui_dialogs]") {
    TestSupport::HeadlessImGui gui;
    GUI::Preferences preferences;
    GUI::PartPicker picker(preferences);

    GUI::SavedSubcircuit block;
    block.Name = "CustomStage";
    const std::vector<const GUI::SavedSubcircuit *> blocks = {&block};

    picker.RequestOpen();
    for (int frame = 0; frame < 2; ++frame) {
        RunFrame(gui, [&] {
            picker.WatchShortcut();
            CHECK_FALSE(picker.Draw(blocks, 240.0f).has_value());
        });
    }
    CHECK_FALSE(picker.TakeEditorFocus());
}
