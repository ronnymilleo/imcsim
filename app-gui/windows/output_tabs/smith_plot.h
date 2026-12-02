/**
 * @file    smith_plot.h
 * @brief   What the Smith charts of the Output window share: the grid drawn in an ImPlot plot, equal axes that fit the
 *          whole chart, and a refit when the room for the chart changes size.
 */

#ifndef IMCSIM_SMITH_PLOT_H
#define IMCSIM_SMITH_PLOT_H

#include "imgui.h"

namespace GUI {

/// Room around the unit circle at first, and when a curve leaves it.
inline constexpr double SMITH_MARGIN = 1.12;

/**
 * @class   SmithFit
 * @brief   Remembers the size of the room for a Smith chart when its axes were last fitted, so a resized window fits
 *          them again.
 */
class SmithFit {
public:
    bool TakeResized(ImVec2 room);

private:
    float m_FittedWidth = 0.0f;
    float m_FittedHeight = 0.0f;
};

// Axes
double GetSmithChartAspect(ImVec2 room);
void SetupSmithAxes(double extent, double aspect, bool is_fitting);

// Grid
void PlotSmithGrid();

} // namespace GUI

#endif // IMCSIM_SMITH_PLOT_H
