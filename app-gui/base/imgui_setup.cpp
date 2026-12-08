/**
 * @file    imgui_setup.cpp
 * @brief   The Dear ImGui configuration that the application and the headless test frame share: navigation, docking,
 *          the theme and the fonts.
 */

#include "base/imgui_setup.h"

#include "base/theme.h"
#include "imgui.h"

namespace GUI {

/**
 * @brief   Turns on keyboard and gamepad navigation and docking, then applies the theme and loads the fonts.
 * @details What needs a window or a renderer, such as the backends, the imgui.ini path and the scaling for the
 *          display DPI, is left to the caller.
 * @note    Call once the ImGui and ImPlot contexts exist and are current.
 */
void ConfigureImGui() {
    ImGuiIO &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    // Windows float and dock inside the main window only: multi-viewports (windows dragged out as OS windows)
    // stall the main swap chain on Windows while a window moves across the edge of the screen
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

    ApplyTheme();
    LoadThemeFonts();
}

} // namespace GUI
