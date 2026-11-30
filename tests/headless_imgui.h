/**
 * @file    headless_imgui.h
 * @brief   Dear ImGui and ImPlot set up as the application sets them up, with no window and no GPU, so a test can run
 *          whole frames.
 */

#ifndef IMCSIM_HEADLESS_IMGUI_H
#define IMCSIM_HEADLESS_IMGUI_H

#include "imgui.h"
#include "implot.h"

namespace TestSupport {

/**
 * @class   HeadlessImGui
 * @brief   Owns an ImGui and an ImPlot context, with the theme, the fonts and the docking of the application, for the
 *          length of a test.
 * @details No platform backend feeds it, so the display size and the time step are set once, and no renderer draws
 *          it, so FinishFrame() stands in for one: it takes the font textures ImGui asks for as made, which lets it
 *          bake glyphs at any size, as the real renderer does. Nothing is saved to imgui.ini.
 */
class HeadlessImGui {
public:
    HeadlessImGui();
    ~HeadlessImGui();
    HeadlessImGui(const HeadlessImGui &) = delete;
    HeadlessImGui &operator=(const HeadlessImGui &) = delete;

    void FinishFrame();

private:
    ImGuiContext *m_Gui = nullptr;
    ImPlotContext *m_Plot = nullptr;
};

} // namespace TestSupport

#endif // IMCSIM_HEADLESS_IMGUI_H
