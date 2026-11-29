/**
 * @file    measurements_tab.h
 * @brief   The Measurements tab of the Output window: the quantities the user picked, read on the last results as a
 *          table.
 */

#ifndef IMCSIM_MEASUREMENTS_TAB_H
#define IMCSIM_MEASUREMENTS_TAB_H

#include "plots/plot_exporter.h"
#include "results/reading_table.h"
#include "results/result_store.h"
#include "schematic/schematic.h"
#include <cstddef>
#include <optional>
#include <vector>

namespace GUI {

/**
 * @class   MeasurementsTab
 * @brief   Reads the quantities the user picked, such as the rise time of V(OUT) or the DC current of R1, on the last
 *          transient, AC sweep, DC sweep and operating point, and lists them in a table to copy or export.
 * @details The readings are kept with the schematic's measurements and saved with the file; the tab keeps only the
 *          reading being picked and what the results measured, which it measures again when a result or the
 *          readings change.
 */
class MeasurementsTab {
public:
    MeasurementsTab(Schematic &schematic, ResultStore &results);

    void Draw(PlotExporter &exporter);
    bool HasResult() const;

private:
    /**
     * @struct  MeasuredFrom
     * @brief   The versions of the results and the readings m_Measured was measured from.
     */
    struct MeasuredFrom {
        std::size_t TransientVersion = 0;
        std::size_t ACSweepVersion = 0;
        std::size_t DCSweepVersion = 0;
        std::size_t OperatingPointVersion = 0;
        std::vector<MeasureColumn> Readings;

        /**
         * @brief   Checks whether two MeasuredFrom instances hold equal values.
         * @return  True when every field is equal.
         */
        bool operator==(const MeasuredFrom &) const = default;
    };

    Schematic &m_Schematic;
    ResultStore &m_Results;
    Measurement m_Measured;                     ///< What the last results measured, for the readings and the pickers.
    std::optional<MeasuredFrom> m_MeasuredFrom; ///< None before the first measurement.
    MeasureColumn m_Draft;                      ///< The reading being picked, which Add adds.

    ReadingSources GetSources() const;
    void UpdateMeasured(const std::vector<MeasureColumn> &readings);
    void DrawAddRow(const Connectivity &connectivity);
    void DrawTargetPicker(const Connectivity &connectivity);
    void DrawKindPicker();
    void DrawReferencePicker(const Connectivity &connectivity);
};

} // namespace GUI

#endif // IMCSIM_MEASUREMENTS_TAB_H
