/**
 * @file    measure_labels.cpp
 * @brief   How a measured quantity, and the node or the current it is measured on, is named in the pickers, tables and
 *          CSV headers of the Output window.
 */

#include "results/measure_labels.h"

#include "results/monte_carlo_results.h"
#include "schematic/probing.h"
#include <format>
#include <string_view>

namespace GUI {

/**
 * @brief   Names the node or the current of a column, as the trace list does.
 * @param[in] column        Measured column.
 * @param[in] connectivity  Nodes of the schematic, for the names of nets.
 * @return  Such as "V(OUT)", "V(3)" or "I(R1)".
 */
std::string LabelMeasureTrace(const MeasureColumn &column, const Connectivity &connectivity) {
    return GetMeasurementLabel(GetColumnTarget(column), connectivity);
}

/**
 * @brief   Names the quantity of a column, with the node it compares against when it compares.
 * @param[in] column        Measured column.
 * @param[in] connectivity  Nodes of the schematic, for the names of nets.
 * @return  Such as "Rise time" or "Propagation delay (vs V(IN))".
 */
std::string LabelMeasureKind(const MeasureColumn &column, const Connectivity &connectivity) {
    if (column.ReferenceNode > 0) {
        return std::format("{} (vs {})",
                           GetMeasureName(column.Kind),
                           GetVoltageLabel(connectivity, column.ReferenceNode));
    }
    return GetMeasureName(column.Kind);
}

/**
 * @brief   Names a column whole, as a legend does.
 * @param[in] column        Measured column.
 * @param[in] connectivity  Nodes of the schematic, for the names of nets.
 * @return  Such as "V(OUT) Rise time" or "V(OUT) vs V(IN) Propagation delay".
 */
std::string LabelMeasureColumn(const MeasureColumn &column, const Connectivity &connectivity) {
    if (column.ReferenceNode > 0) {
        return std::format("{} vs {} {}",
                           LabelMeasureTrace(column, connectivity),
                           GetVoltageLabel(connectivity, column.ReferenceNode),
                           GetMeasureName(column.Kind));
    }
    return std::format("{} {}", LabelMeasureTrace(column, connectivity), GetMeasureName(column.Kind));
}

/**
 * @brief   Names a column with its unit, as the header of a CSV table does.
 * @param[in] column        Measured column.
 * @param[in] connectivity  Nodes of the schematic, for the names of nets.
 * @return  Such as "V(OUT) Rise time (s)", or the name alone for a dimensionless ratio.
 */
std::string LabelMeasureHeader(const MeasureColumn &column, const Connectivity &connectivity) {
    const std::string_view unit = GetColumnUnit(column);
    const std::string label = LabelMeasureColumn(column, connectivity);
    return unit.empty() ? label : std::format("{} ({})", label, unit);
}

} // namespace GUI
