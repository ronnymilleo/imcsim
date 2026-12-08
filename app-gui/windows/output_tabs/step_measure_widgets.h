/**
 * @file    step_measure_widgets.h
 * @brief   Trend plot, per-step summary table and CSV export of MeasureKind readings across parameter steps.
 */

#ifndef IMCSIM_STEP_MEASURE_WIDGETS_H
#define IMCSIM_STEP_MEASURE_WIDGETS_H

#include "plots/plot_exporter.h"
#include "results/step_measurements.h"
#include "schematic/schematic.h"
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace GUI {

/**
 * @class   StepMeasurePanel
 * @brief   Caches and draws a MeasureKind trend plot and per-step table for stepped Transient and AC Sweep runs.
 */
class StepMeasurePanel {
public:
    [[nodiscard]] std::optional<std::size_t> DrawTransient(const StepFamily<Core::Transient> &steps,
                                                           std::size_t result_version,
                                                           Schematic &schematic,
                                                           PlotExporter *exporter);
    [[nodiscard]] std::optional<std::size_t> DrawACSweep(const StepFamily<Core::ACSweep> &steps,
                                                         std::size_t result_version,
                                                         Schematic &schematic,
                                                         PlotExporter *exporter);

private:
    std::optional<StepMeasureTable> m_Table;
    std::size_t m_CachedVersion = 0;
    int m_CachedReferenceNode = 0;
    std::optional<int> m_Node;
    std::optional<std::string> m_Current;
    MeasureKind m_Kind = MeasureKind::MEAN;
    std::optional<std::size_t> m_FittedColumn;
    std::size_t m_FittedVersion = 0;

    std::optional<std::size_t> DrawTableAndTrend(std::size_t selected_step,
                                                 std::size_t result_version,
                                                 Schematic &schematic,
                                                 PlotExporter *exporter,
                                                 const char *file_suffix);
    std::size_t ResolveColumn(const StepMeasureTable &table, Schematic &schematic);
    void RememberPick(const MeasureColumn &column);
    void DrawControls(const StepMeasureTable &table,
                      std::size_t &column,
                      Schematic &schematic,
                      PlotExporter *exporter,
                      const char *file_suffix);
    void DrawTrendPlot(const StepMeasureTable &table,
                       std::size_t column,
                       std::size_t selected_step,
                       std::size_t result_version,
                       Schematic &schematic,
                       float width,
                       float height);
    std::optional<std::size_t>
    DrawStepTable(const StepMeasureTable &table, std::size_t column, std::size_t selected_step, float height) const;
    std::string BuildCsv(const StepMeasureTable &table, Schematic &schematic) const;
};

} // namespace GUI

#endif // IMCSIM_STEP_MEASURE_WIDGETS_H
