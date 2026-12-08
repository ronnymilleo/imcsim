/**
 * @file    power_sweep_tab.h
 * @brief   The power sweep view of the Harmonic balance tab: output power and gain with the 1 dB compression point,
 *          power-added efficiency and AM/PM against the input power, with the export of the AM/AM-AM/PM table.
 */

#ifndef IMCSIM_POWER_SWEEP_TAB_H
#define IMCSIM_POWER_SWEEP_TAB_H

#include "plots/plot_export.h"
#include "plots/plot_exporter.h"
#include "plots/power_sweep_view.h"
#include "results/result_store.h"
#include "schematic/schematic.h"
#include "simulation/simulation_results.h"
#include <cstddef>

namespace GUI {

/**
 * @class   PowerSweepTab
 * @brief   Plots the response of a two-port across the input powers of a harmonic balance power sweep.
 * @details The Output window shows it in the Harmonic balance tab when the last harmonic balance swept the power. The
 *          plots fit each new point while the sweep goes on, and keep the zoom of the user once it is over. The AM/PM
 *          is the phase shift of S21 from the first point; with the output power, it makes the AM/AM-AM/PM table that
 *          the export button saves once the sweep is complete.
 */
class PowerSweepTab {
public:
    PowerSweepTab(const Schematic &schematic, const ResultStore &results);

    void Draw(PlotExporter &exporter);

    // Export
    bool CanExport() const;
    ExportFigure BuildFigure() const;

private:
    const Schematic &m_Schematic;
    const ResultStore &m_Results;
    std::size_t m_FittedVersion = 0;
    bool m_IsFitting = true;

    // Views
    void DrawHeader(const Core::PowerSweep &result, PlotExporter &exporter) const;
    void DrawPowerPlot(const Core::PowerSweep &result, const PowerSweepCurves &curves, float height) const;
    void DrawEfficiencyPlot(const Core::PowerSweep &result, const PowerSweepCurves &curves, float height) const;
    void DrawPhasePlot(const Core::PowerSweep &result, const PowerSweepCurves &curves, float height) const;
};

} // namespace GUI

#endif // IMCSIM_POWER_SWEEP_TAB_H
