/**
 * @file    am_pm_export_control.h
 * @brief   The button of the power sweep view that saves its AM/AM-AM/PM table, the CSV a behavioral model of the
 *          amplifier reads.
 */

#ifndef IMCSIM_AM_PM_EXPORT_CONTROL_H
#define IMCSIM_AM_PM_EXPORT_CONTROL_H

#include "plots/plot_exporter.h"
#include "simulation/simulation_results.h"
#include <filesystem>
#include <optional>
#include <string>

namespace GUI {

// Readout
std::string GetAmPmExportTooltip(const Core::PowerSweep &result);

// Button
void DrawAmPmExportButton(const Core::PowerSweep &result,
                          PlotExporter &exporter,
                          const std::optional<std::filesystem::path> &schematic_path);

} // namespace GUI

#endif // IMCSIM_AM_PM_EXPORT_CONTROL_H
