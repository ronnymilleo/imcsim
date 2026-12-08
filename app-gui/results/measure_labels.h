/**
 * @file    measure_labels.h
 * @brief   How a measured quantity, and the node or the current it is measured on, is named in the pickers, tables and
 *          CSV headers of the Output window.
 * @details Pure functions with no ImGui, so the tests run them.
 */

#ifndef IMCSIM_MEASURE_LABELS_H
#define IMCSIM_MEASURE_LABELS_H

#include "schematic/connectivity.h"
#include "schematic/reading_definition.h"
#include <string>

namespace GUI {

// Labels
std::string LabelMeasureTrace(const MeasureColumn &column, const Connectivity &connectivity);
std::string LabelMeasureKind(const MeasureColumn &column, const Connectivity &connectivity);
std::string LabelMeasureColumn(const MeasureColumn &column, const Connectivity &connectivity);
std::string LabelMeasureHeader(const MeasureColumn &column, const Connectivity &connectivity);

} // namespace GUI

#endif // IMCSIM_MEASURE_LABELS_H
