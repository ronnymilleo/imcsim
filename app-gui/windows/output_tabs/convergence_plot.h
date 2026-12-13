/**
 * @file    convergence_plot.h
 * @brief   The Newton convergence plot of a native operating point: residual and step per iteration.
 */

#ifndef IMCSIM_CONVERGENCE_PLOT_H
#define IMCSIM_CONVERGENCE_PLOT_H

#include "simulation/simulation_results.h"
#include <vector>

namespace GUI {

void DrawNewtonConvergence(const std::vector<Core::NewtonIteration> &trace);

} // namespace GUI

#endif // IMCSIM_CONVERGENCE_PLOT_H
