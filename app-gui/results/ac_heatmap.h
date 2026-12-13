/**
 * @file    ac_heatmap.h
 * @brief   The grid of one AC trace's gain or phase over a stepped run, as the heat map view reads it.
 */

#ifndef IMCSIM_AC_HEATMAP_H
#define IMCSIM_AC_HEATMAP_H

#include "results/parameter_step.h"
#include "simulation/simulation_results.h"
#include <cstddef>
#include <string>
#include <vector>

namespace GUI {

/**
 * @enum    HeatmapQuantity
 * @brief   Which response of the trace the heat map colors.
 */
enum class HeatmapQuantity {
    MAGNITUDE,
    PHASE,
};

/**
 * @enum    HeatmapPlane
 * @brief   Which two dimensions of a two-dimensional step grid the heat map shows, the third held at the slice.
 */
enum class HeatmapPlane {
    FREQUENCY_OUTER,
    FREQUENCY_INNER,
    OUTER_INNER,
};

/**
 * @struct  HeatmapTrace
 * @brief   One trace the heat map can color: a node voltage or a component current.
 */
struct HeatmapTrace {
    std::string Name; ///< As the plots label it, such as "V(2)" or "I(R1)".
    int Node = -1;    ///< Node number of a voltage, or -1 for a current, which Name identifies.
};

/**
 * @struct  HeatmapGrid
 * @brief   The cells of a heat map and the values of its two axes, row-major.
 */
struct HeatmapGrid {
    std::string RowParameter;
    std::string RowUnit;
    std::vector<double> RowValues;
    std::string ColParameter;
    std::string ColUnit;
    std::vector<double> ColValues;
    std::vector<double> Cells; ///< RowValues.size() rows of ColValues.size() values, row after row.
};

// Traces
std::vector<HeatmapTrace> ListHeatmapTraces(const Core::ACSweep &sweep);

// Grids
HeatmapGrid
MakeStepHeatmap(const StepFamily<Core::ACSweep> &family, const HeatmapTrace &trace, HeatmapQuantity quantity);
HeatmapGrid MakeGridHeatmap(const StepFamily2D<Core::ACSweep> &grid,
                            const HeatmapTrace &trace,
                            HeatmapQuantity quantity,
                            HeatmapPlane plane,
                            std::size_t slice);

} // namespace GUI

#endif // IMCSIM_AC_HEATMAP_H
