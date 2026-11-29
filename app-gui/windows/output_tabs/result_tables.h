/**
 * @file    result_tables.h
 * @brief   The tabs of the Output window that are tables: the transfer function, the sensitivity and the truth table.
 */

#ifndef IMCSIM_RESULT_TABLES_H
#define IMCSIM_RESULT_TABLES_H

#include "plots/plot_exporter.h"
#include "results/result_store.h"
#include "schematic/preferences.h"
#include "schematic/schematic.h"
#include <string>

namespace GUI {

// Selection
void SelectPart(Schematic &schematic, const std::string &name);

// Tables
void DrawTransferFunctionTab(const ResultStore &results, Schematic &schematic, PlotExporter &exporter);
void DrawSensitivityTab(const ResultStore &results,
                        Schematic &schematic,
                        Preferences &preferences,
                        PlotExporter &exporter);
void DrawTruthTableTab(const ResultStore &results, Schematic &schematic, PlotExporter &exporter);

} // namespace GUI

#endif // IMCSIM_RESULT_TABLES_H
