/**
 * @file    scoped_implot_context.h
 * @brief   Bare ImGui and ImPlot contexts for the length of a scope in a test, so code that reads the theme and
 *          colormap tables runs headlessly.
 */

#ifndef IMCSIM_SCOPED_IMPLOT_CONTEXT_H
#define IMCSIM_SCOPED_IMPLOT_CONTEXT_H

#include "imgui.h"
#include "implot.h"

namespace TestSupport {

/**
 * @class   ScopedImPlotContext
 * @brief   Owns an ImGui and an ImPlot context, with their default style, while it lives.
 * @details Enough for trace colors and plot exports; a test that runs whole frames needs HeadlessImGui instead.
 */
class ScopedImPlotContext {
public:
    ScopedImPlotContext();
    ~ScopedImPlotContext();
    ScopedImPlotContext(const ScopedImPlotContext &) = delete;
    ScopedImPlotContext &operator=(const ScopedImPlotContext &) = delete;

private:
    ImGuiContext *m_Gui = nullptr;
    ImPlotContext *m_Plot = nullptr;
};

} // namespace TestSupport

#endif // IMCSIM_SCOPED_IMPLOT_CONTEXT_H
