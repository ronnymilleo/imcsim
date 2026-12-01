/**
 * @file    imgui_setup_tests.cpp
 * @brief   Tests for the Dear ImGui configuration that the application and the headless test frame share.
 */

#include "base/imgui_setup.h"
#include "base/theme.h"
#include "imgui.h"
#include "scoped_implot_context.h"
#include <catch2/catch_test_macros.hpp>

namespace {

/// The interface font and the monospace font that LoadThemeFonts() adds.
constexpr int THEME_FONT_COUNT = 2;

/**
 * @brief   Tells whether every bit of a set of ImGui flags is on.
 */
bool HasAllFlags(const int flags, const int wanted) {
    return (flags & wanted) == wanted;
}

/**
 * @brief   Tells whether two colors match in every channel.
 */
bool AreSameColor(const ImVec4 &left, const ImVec4 &right) {
    return left.x == right.x && left.y == right.y && left.z == right.z && left.w == right.w;
}

} // namespace

TEST_CASE("The shared ImGui setup turns on keyboard and gamepad navigation and docking", "[imgui_setup]") {
    const TestSupport::ScopedImPlotContext context;
    GUI::ConfigureImGui();

    const ImGuiConfigFlags flags = ImGui::GetIO().ConfigFlags;
    CHECK(HasAllFlags(flags, ImGuiConfigFlags_NavEnableKeyboard));
    CHECK(HasAllFlags(flags, ImGuiConfigFlags_NavEnableGamepad));
    CHECK(HasAllFlags(flags, ImGuiConfigFlags_DockingEnable));
}

TEST_CASE("The shared ImGui setup applies the current theme and loads its fonts", "[imgui_setup]") {
    const TestSupport::ScopedImPlotContext context;
    GUI::ConfigureImGui();

    CHECK(AreSameColor(ImGui::GetStyle().Colors[ImGuiCol_WindowBg], GUI::GetPalette().Background));
    CHECK(ImGui::GetIO().Fonts->Fonts.Size == THEME_FONT_COUNT);
    CHECK(GUI::GetMonospaceFont() == ImGui::GetIO().Fonts->Fonts[THEME_FONT_COUNT - 1]);
}
