/**
 * @file    ac_heatmap_view.h
 * @brief   The heat map view of a stepped AC sweep: one trace's gain or phase over the step and frequency axes.
 */

#ifndef IMCSIM_AC_HEATMAP_VIEW_H
#define IMCSIM_AC_HEATMAP_VIEW_H

#include "plots/plot_export.h"
#include "results/ac_heatmap.h"
#include "results/result_store.h"
#include <cstddef>

namespace GUI {

/**
 * @struct  HeatmapViewState
 * @brief   What the heat map view shows: the trace, the quantity, and for a grid the plane and its slice.
 */
struct HeatmapViewState {
    int Trace = 0; ///< Index into the traces of the sweep.
    HeatmapQuantity Quantity = HeatmapQuantity::MAGNITUDE;
    HeatmapPlane Plane = HeatmapPlane::FREQUENCY_OUTER;
    std::size_t Slice = 0; ///< Index into the dimension the plane holds fixed.
};

void DrawACSweepHeatmap(const ResultStore &results, HeatmapViewState &state);
bool CanExportACSweepHeatmap(const ResultStore &results, const HeatmapViewState &state);
ExportFigure BuildACSweepHeatmapFigure(const ResultStore &results, const HeatmapViewState &state);

} // namespace GUI

#endif // IMCSIM_AC_HEATMAP_VIEW_H
