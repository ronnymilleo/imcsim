/**
 * @file    newton_diagnostics.h
 * @brief   Worst-residual capture and failure message formatting for failed Newton-Raphson solves.
 */

#ifndef NODALYS_NEWTON_DIAGNOSTICS_H
#define NODALYS_NEWTON_DIAGNOSTICS_H

#include "compiler/compiled_circuit.h"
#include "newton/newton.h"
#include "nodalys/analyses.h"
#include <string>
#include <vector>

namespace Nodalys {

// Failure diagnostics
void RecordWorstResidual(const CompiledCircuit &compiled,
                         const std::vector<double> &x,
                         const ConvergenceOptions &options,
                         ResidualPeak &worst);
void ResolveWorstResidual(const CompiledCircuit &compiled, const ResidualPeak &worst, NewtonOutcome &outcome);
std::string FormatNewtonFailure(std::string message, const NewtonOutcome &outcome);

} // namespace Nodalys

#endif // NODALYS_NEWTON_DIAGNOSTICS_H
