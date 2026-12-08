/**
 * @file    loop_stability_tab.h
 * @brief   The Loop stability (.stb) tab of the Output window: Bode and Nyquist views of T(jw), stability verdict and
 *          margins.
 */

#ifndef IMCSIM_LOOP_STABILITY_TAB_H
#define IMCSIM_LOOP_STABILITY_TAB_H

#include "plots/loop_stability_view.h"
#include "plots/plot_export.h"
#include "plots/plot_types.h"
#include "results/result_store.h"
#include "simulation/simulation_results.h"
#include "windows/output_tabs/complex_plane_plot.h"
#include <cstddef>

namespace GUI {

/**
 * @class   LoopStabilityTab
 * @brief   Displays bilateral small-signal loop gain `T(jw)`, phase/gain margins, crossover frequencies, and stability
 *          verdict as interactive Bode or Nyquist plots.
 */
class LoopStabilityTab {
public:
    explicit LoopStabilityTab(const ResultStore &results);

    void Draw();

    // Export
    bool CanExport() const;
    ExportFigure BuildFigure(bool is_table) const;

private:
    const ResultStore &m_Results;
    LoopStabilityView m_Display = LoopStabilityView::BODE;
    bool m_MirrorNegativeFrequencies = true;
    PlotSpan m_View{.From = 1.0, .To = 10e6};
    std::size_t m_FittedVersion = 0;
    bool m_IsFitting = true;
    ComplexPlanePlot m_NyquistPlot;

    void StartResult(const Core::LoopStability &result);
    void DrawHeader(const Core::LoopStability &result);
    void DrawSummaryTable(const Core::LoopStability &result) const;
    void DrawControls();
    void DrawBode(const Core::LoopStability &result);
    void DrawBodePlot(const Core::LoopStability &result, bool is_phase, float height);
    void DrawNyquist(const Core::LoopStability &result);
};

} // namespace GUI

#endif // IMCSIM_LOOP_STABILITY_TAB_H
