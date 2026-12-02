/**
 * @file    load_pull_view.h
 * @brief   What the Output window shows of a harmonic balance load-pull: the names of its contours and optimum loads,
 *          the reading of a load, and the Smith chart and table of the export.
 * @details Pure functions with no ImGui, so the tests run them; the drawing is in the load-pull view of the Harmonic
 *          balance tab.
 */

#ifndef IMCSIM_LOAD_PULL_VIEW_H
#define IMCSIM_LOAD_PULL_VIEW_H

#include "plots/plot_export.h"
#include "results/load_pull_contours.h"
#include "simulation/simulation_results.h"
#include <complex>
#include <cstddef>
#include <string>

namespace GUI {

// Names
ExportColor GetLoadPullColor(LoadPullQuantity quantity);
std::string NameLoadPullContour(const LoadPullContour &contour);
std::string NameLoadPullOptimum(LoadPullQuantity quantity);

// Readings
std::size_t FindNearestLoad(const Core::LoadPull &result, std::complex<double> reflection);
std::string DescribeLoadPullPoint(const Core::LoadPull &result, std::size_t index);
std::string DescribeLoadPullOptima(const Core::LoadPull &result);

// Export
ExportFigure BuildLoadPullFigure(const Core::LoadPull &result);

} // namespace GUI

#endif // IMCSIM_LOAD_PULL_VIEW_H
