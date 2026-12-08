/**
 * @file    reading_table.h
 * @brief   What the Measurements tab reads: its readings evaluated on the last results, the choices offered for a new
 *          reading, and the table of the readings.
 * @details Pure functions with no ImGui, so the tests run them; the drawing is in the Measurements tab.
 */

#ifndef IMCSIM_READING_TABLE_H
#define IMCSIM_READING_TABLE_H

#include "results/monte_carlo_results.h"
#include "results/result_table.h"
#include "schematic/connectivity.h"
#include "schematic/probing.h"
#include "schematic/reading_definition.h"
#include "simulation/simulation_results.h"
#include <optional>
#include <span>
#include <vector>

namespace GUI {

/**
 * @struct  ReadingSources
 * @brief   The last result of each analysis a reading can be read in.
 * @details Each pointer is null while its analysis has no result; the results must outlive the struct.
 */
struct ReadingSources {
    const Core::Transient *Transient = nullptr;
    const Core::ACSweep *ACSweep = nullptr;
    const Core::DCSweep *DCSweep = nullptr;
    const Core::OperatingPoint *OperatingPoint = nullptr;
};

// Sources
bool HasReadingSource(const ReadingSources &sources);
bool CanShowReadings(std::span<const MeasureColumn> readings, const ReadingSources &sources);

// Measuring
Measurement MeasureReadingSources(const ReadingSources &sources, std::span<const MeasureColumn> readings);

// Choices
std::vector<MeasurementTarget> ListReadingTargets(const Measurement &measured);
std::vector<MeasureKind> ListReadingKinds(const Measurement &measured, const MeasurementTarget &target);
std::vector<int> ListReferenceNodes(const Measurement &measured, int node);
[[nodiscard]] std::optional<MeasureColumn> FitReadingDraft(const Measurement &measured, const MeasureColumn &draft);

// Table
ResultTable TabulateReadings(std::span<const MeasureColumn> readings,
                             const Measurement &measured,
                             const Connectivity &connectivity);

} // namespace GUI

#endif // IMCSIM_READING_TABLE_H
