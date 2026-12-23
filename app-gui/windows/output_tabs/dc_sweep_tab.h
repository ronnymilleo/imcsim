/**
 * @file    dc_sweep_tab.h
 * @brief   The DC sweep tab of the Output window: the measured traces against the swept source, and their statistics.
 */

#ifndef IMCSIM_DC_SWEEP_TAB_H
#define IMCSIM_DC_SWEEP_TAB_H

#include "plots/math_channels.h"
#include "plots/plot_export.h"
#include "plots/plot_types.h"
#include "plots/reference_traces.h"
#include "plots/trace_fit_state.h"
#include "plots/xy_plot.h"
#include "results/result_store.h"
#include "schematic/schematic.h"
#include "simulation/simulation_results.h"
#include "windows/output_tabs/frame_results.h"
#include <optional>
#include <vector>

namespace GUI {

/**
 * @class   DCSweepTab
 * @brief   Plots the last DC sweep against its swept source, one curve per step of a stepped source, with two cursors
 *          and the value, change and slope of every shown trace on the right, as a curve tracer would.
 */
class DCSweepTab {
public:
    DCSweepTab(Schematic &schematic, const ResultStore &results);

    void Draw(const FrameResults &frame, std::optional<SinglePlotReference> *reference = nullptr);

    // Export
    bool CanExport(const FrameResults &frame) const;
    ExportFigure BuildFigure(const FrameResults &frame) const;

private:
    Schematic &m_Schematic;
    const ResultStore &m_Results;
    /// What the plot showed last frame, so its axes fit for a new result and when its traces change.
    TraceFitState m_Fit;
    PlotCursors m_Cursors;
    PlotSpan m_View;             ///< The visible range of the swept source, which the statistics measure.
    XAxisSelection m_XAxis;      ///< Active X axis selection (DefaultXAxis for swept source, or a trace for XY mode).
    XAxisSelection m_DrawnXAxis; ///< X axis drawn last frame, so switching modes or X traces fits all axes.
    PlotSpan m_XYView;           ///< Visible X range when plotting in XY mode, used to crop SVG exports.

    void DrawPlot(const Core::DCSweep &sweep,
                  const std::vector<std::vector<MathTrace>> &math,
                  const SinglePlotReference *reference);
    void DrawXYPlot(const XYPlotData &xy_data);
    void DrawStatistics(const Core::DCSweep &sweep, const std::vector<std::vector<MathTrace>> &math);
    void DrawXYStatistics(const XYPlotData &xy_data) const;
};

} // namespace GUI

#endif // IMCSIM_DC_SWEEP_TAB_H
