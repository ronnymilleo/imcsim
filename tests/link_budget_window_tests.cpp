/**
 * @file    link_budget_window_tests.cpp
 * @brief   Tests for the link budget window drawn with no window or GPU: its example chain and a chain it refuses.
 */

#include "windows/link_budget_window.h"

#include "circuit/rf_cascade.h"
#include "headless_imgui.h"
#include "imgui.h"
#include "imgui_internal.h"
#include <catch2/catch_test_macros.hpp>
#include <expected>
#include <string>
#include <vector>

namespace {

/// Frames drawn: the first lays the window out, the next ones draw it at its size.
constexpr int FRAMES = 3;

void DrawFrames(TestSupport::HeadlessImGui &gui, GUI::LinkBudgetWindow &window) {
    for (int frame = 0; frame < FRAMES; ++frame) {
        ImGui::NewFrame();
        window.Render();
        ImGui::Render();
        gui.FinishFrame();
    }
}

} // namespace

TEST_CASE("The link budget window starts closed with an example receiver chain that cascades", "[link_budget_window]") {
    TestSupport::HeadlessImGui gui;
    GUI::LinkBudgetWindow window;
    CHECK_FALSE(window.IsOpen());
    REQUIRE(window.GetStages().size() == 4);
    CHECK(window.GetStages().front().Name == "LNA");
    CHECK(Core::ComputeCascade(window.GetStages()).has_value());

    window.SetOpen(true);
    DrawFrames(gui, window);
    const ImGuiWindow *drawn = ImGui::FindWindowByName(window.GetWindowTitle().c_str());
    REQUIRE(drawn != nullptr);
    CHECK(drawn->Active);
}

TEST_CASE("The link budget window draws a chain it cannot cascade, and one with no stage", "[link_budget_window]") {
    TestSupport::HeadlessImGui gui;
    GUI::LinkBudgetWindow window;
    window.SetOpen(true);
    Core::RfStage broken;
    broken.NoiseFigureDecibels = -1.0;
    window.SetStages({broken});
    DrawFrames(gui, window);
    CHECK(window.GetStages().size() == 1);
    window.SetStages({});
    DrawFrames(gui, window);
    CHECK(window.GetStages().empty());
}
