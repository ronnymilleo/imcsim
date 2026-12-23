/**
 * @file    reference_traces.h
 * @brief   Pinned reference trace snapshots for comparing Transient, AC sweep and DC sweep runs.
 */

#ifndef IMCSIM_REFERENCE_TRACES_H
#define IMCSIM_REFERENCE_TRACES_H

#include "implot.h"
#include "results/math_trace.h"
#include "schematic/schematic.h"
#include "simulation/simulation_results.h"
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace GUI {

/// Suffix appended to legend labels of pinned reference traces.
inline constexpr std::string_view REFERENCE_LABEL_SUFFIX = " (ref)";
/// Opacity applied to pinned reference curves so live traces remain primary.
inline constexpr float REFERENCE_LINE_ALPHA = 0.5f;

/**
 * @struct  ReferenceSeries
 * @brief   One pinned curve captured from a simulation result, with its axis, color and unit metadata.
 */
struct ReferenceSeries {
    std::string Label; ///< Label without the " (ref)" legend suffix.
    std::vector<double> Values;
    ImAxis Axis = ImAxis_Y1;
    ImU32 Color = 0;
    std::string Unit;
};

/**
 * @struct  SinglePlotReference
 * @brief   Pinned X values and Y series for a single-panel plot such as Transient or DC sweep.
 */
struct SinglePlotReference {
    std::vector<double> Xs;
    std::vector<ReferenceSeries> Series;
    std::string ThirdAxisUnit; ///< Unit of the third Y axis when any series uses ImAxis_Y3.
};

/**
 * @struct  BodeReference
 * @brief   Pinned frequency grid, magnitude series and phase series for an AC sweep Bode plot.
 */
struct BodeReference {
    std::vector<double> Frequencies;
    std::vector<ReferenceSeries> Magnitudes;
    std::vector<ReferenceSeries> Phases;
    std::string ThirdAxisUnit; ///< Unit of the third Y axis when any series uses ImAxis_Y3.
};

/**
 * @struct  PinnedReferenceTraces
 * @brief   Optional pinned reference snapshots for the Transient, AC sweep and DC sweep plots.
 * @details Snapshots own copied samples so they persist across circuit edits and re-runs until cleared explicitly or
 *          replaced by a new document.
 */
struct PinnedReferenceTraces {
    std::optional<SinglePlotReference> Transient;
    std::optional<BodeReference> ACSweep;
    std::optional<SinglePlotReference> DCSweep;
};

// Capture
[[nodiscard]] std::optional<SinglePlotReference> CaptureTransientReference(const Core::Transient &transient,
                                                                           const std::vector<MathTrace> &math,
                                                                           Schematic &schematic,
                                                                           const std::vector<int> &excluded_nodes = {});
[[nodiscard]] std::optional<BodeReference>
CaptureACSweepReference(const Core::ACSweep &sweep, const ACMathTraces &math, Schematic &schematic);
[[nodiscard]] std::optional<SinglePlotReference>
CaptureDCSweepReference(const Core::DCSweep &sweep,
                        const std::vector<std::vector<MathTrace>> &math,
                        Schematic &schematic);

// Clear
void ClearTransientReference(PinnedReferenceTraces &references);
void ClearACSweepReference(PinnedReferenceTraces &references);
void ClearDCSweepReference(PinnedReferenceTraces &references);
void ClearAllReferences(PinnedReferenceTraces &references);

// Queries and formatting
bool HasReferenceOnAxis(const std::vector<ReferenceSeries> &series, ImAxis axis);
std::string FormatReferenceLabel(std::string_view label);

} // namespace GUI

#endif // IMCSIM_REFERENCE_TRACES_H
