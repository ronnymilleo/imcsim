/**
 * @file    plot_export_heatmap.h
 * @brief   Draws a two-dimensional heat map with a Viridis scale bar as an SVG image for the plot export.
 */

#ifndef IMCSIM_PLOT_EXPORT_HEATMAP_H
#define IMCSIM_PLOT_EXPORT_HEATMAP_H

#include "plots/plot_export.h"
#include "results/ac_heatmap.h"
#include <expected>
#include <string>
#include <string_view>

namespace GUI {

[[nodiscard]] std::expected<std::string, std::string> RenderHeatmap(const ExportHeatmap &heatmap,
                                                                    const ExportStyle &style);
ExportFigure BuildHeatmapExportFigure(const HeatmapGrid &grid,
                                      std::string_view trace_name,
                                      HeatmapQuantity quantity,
                                      std::string_view slice_label = {});

} // namespace GUI

#endif // IMCSIM_PLOT_EXPORT_HEATMAP_H
