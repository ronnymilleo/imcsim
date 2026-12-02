/**
 * @file    load_pull_tab.h
 * @brief   The load-pull view of the Harmonic balance tab: the contours of output power and efficiency and the optimum
 *          loads on a Smith chart, with the reading of the load under the pointer.
 */

#ifndef IMCSIM_LOAD_PULL_TAB_H
#define IMCSIM_LOAD_PULL_TAB_H

#include "plots/plot_export.h"
#include "results/load_pull_contours.h"
#include "results/result_store.h"
#include "simulation/simulation_results.h"
#include "windows/output_tabs/smith_plot.h"
#include <cstddef>
#include <vector>

namespace GUI {

/**
 * @class   LoadPullTab
 * @brief   Draws a harmonic balance load-pull on a Smith chart.
 * @details The Output window shows it in the Harmonic balance tab when the last harmonic balance pulled the load. The
 *          contours are traced again whenever a load arrives, so they grow while the load-pull goes on.
 */
class LoadPullTab {
public:
    explicit LoadPullTab(const ResultStore &results);

    void Draw();

    // Export
    bool CanExport() const;
    ExportFigure BuildFigure() const;

private:
    const ResultStore &m_Results;
    std::size_t m_TracedVersion = 0;         ///< Version of the load-pull the contours were traced from.
    std::vector<LoadPullContour> m_Contours; ///< Of the output power, then of the efficiency.
    SmithFit m_Fit;
    bool m_IsFitting = true;

    void TraceContours(const Core::LoadPull &result);

    // Views
    void DrawHeader(const Core::LoadPull &result) const;
    void DrawChart(const Core::LoadPull &result);
    void PlotContours() const;
};

} // namespace GUI

#endif // IMCSIM_LOAD_PULL_TAB_H
