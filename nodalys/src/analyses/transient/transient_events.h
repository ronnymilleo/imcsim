/**
 * @file    transient_events.h
 * @brief   Bracketed root finding for exact threshold-crossing event instants during transient steps.
 */

#ifndef NODALYS_TRANSIENT_EVENTS_H
#define NODALYS_TRANSIENT_EVENTS_H

#include "compiler/compiled_circuit.h"
#include "nodalys/analyses.h"
#include <optional>
#include <vector>

namespace Nodalys {

/**
 * @struct  EventSearchRequest
 * @brief   Step interval, integration context, and start state for locating an exact switching event.
 */
struct EventSearchRequest {
    double StartTime = 0.0;
    double EndTime = 0.0;
    double PreviousStep = 0.0;
    bool IsRestart = true;
    IntegrationMethod Method = IntegrationMethod::TRAPEZOIDAL;
    const ConvergenceOptions &Options;
    const std::vector<double> &StartX;
};

// Event root finding
[[nodiscard]] double EventTimeTolerance(double target_time);
[[nodiscard]] std::optional<double>
LocateStepEvent(CompiledCircuit &compiled, const EventSearchRequest &request, std::vector<double> &end_x);
[[nodiscard]] std::optional<std::vector<double>>
SolvePreEventPoint(CompiledCircuit &compiled, const EventSearchRequest &request, std::vector<double> &post_x);
void RestorePostEventPoint(CompiledCircuit &compiled, const EventSearchRequest &request, std::vector<double> &post_x);

} // namespace Nodalys

#endif // NODALYS_TRANSIENT_EVENTS_H
