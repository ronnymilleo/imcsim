/**
 * @file    scoped_implot_context.cpp
 * @brief   Bare ImGui and ImPlot contexts for the length of a scope in a test, so code that reads the theme and
 *          colormap tables runs headlessly.
 */

#include "scoped_implot_context.h"

namespace TestSupport {

/**
 * @brief   Creates the contexts, which become the current ones.
 */
ScopedImPlotContext::ScopedImPlotContext() : m_Gui(ImGui::CreateContext()), m_Plot(ImPlot::CreateContext()) {
}

/**
 * @brief   Destroys the contexts, ImPlot first since it lives inside ImGui.
 */
ScopedImPlotContext::~ScopedImPlotContext() {
    ImPlot::DestroyContext(m_Plot);
    ImGui::DestroyContext(m_Gui);
}

} // namespace TestSupport
