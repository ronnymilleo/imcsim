/**
 * @file    newton_diagnostics.cpp
 * @brief   Worst-residual capture and failure message formatting for failed Newton-Raphson solves.
 */

#include "newton/newton_diagnostics.h"

#include "devices/device.h"
#include <cmath>
#include <format>
#include <utility>

namespace Nodalys {

/**
 * @brief   Captures the worst normalized residual row from a stamped failed Newton state if none is recorded yet.
 * @param[in]     compiled  Compiled circuit whose stamped system holds the residual.
 * @param[in]     x         Last iterate vector.
 * @param[in]     options   Convergence tolerances used for normalization.
 * @param[in,out] worst     Running worst residual record; left unchanged when a finite row is already recorded.
 */
void RecordWorstResidual(const CompiledCircuit &compiled,
                         const std::vector<double> &x,
                         const ConvergenceOptions &options,
                         ResidualPeak &worst) {
    if (worst.Row >= 0 && std::isfinite(worst.Norm)) {
        return;
    }
    const ResidualPeak peak =
        compiled.System->ResidualWorst(x, options.VoltageAbsTol, options.CurrentAbsTol, options.RelTol);
    if (peak.Row >= 0) {
        worst = peak;
    }
}

/**
 * @brief   Resolves the recorded worst residual row index to a circuit node ID, element name, and readable label.
 * @param[in]     compiled  Compiled circuit supplying node counts and branch devices.
 * @param[in]     worst     Captured worst residual peak.
 * @param[in,out] outcome   Outcome receiving the resolved node, element name, and label.
 */
void ResolveWorstResidual(const CompiledCircuit &compiled, const ResidualPeak &worst, NewtonOutcome &outcome) {
    const int row = worst.Row;
    const MnaSystem &sys = *compiled.System;
    if (row < 0 || row >= sys.GetSize()) {
        return;
    }
    outcome.WorstResidualRow = row;
    outcome.WorstResidualNorm = worst.Norm;
    if (sys.IsNodeUnknown(row)) {
        const int node = row + 1;
        if (node < compiled.CircuitNodeCount) {
            outcome.WorstResidualNode = node;
            outcome.WorstResidualLabel = std::format("node {}", node);
        } else {
            outcome.WorstResidualLabel = std::format("internal node {}", node);
        }
        return;
    }
    for (const auto &[name, device] : compiled.ElementsByName) {
        const BranchDevice *branch_device = device->GetRoles().Branch;
        if (branch_device != nullptr && branch_device->GetBranch() == row) {
            outcome.WorstResidualElement = name;
            outcome.WorstResidualLabel = std::format("I({})", name);
            return;
        }
    }
    outcome.WorstResidualLabel = std::format("branch {}", row);
}

/**
 * @brief   Appends any device fault and worst-residual location to a failed Newton solve message.
 * @param[in] message  Base failure text from the analysis.
 * @param[in] outcome  Outcome of the failed Newton solve.
 * @return  Formatted failure message.
 */
std::string FormatNewtonFailure(std::string message, const NewtonOutcome &outcome) {
    if (!outcome.Fault.empty()) {
        message += std::format("; {}", outcome.Fault);
    }
    if (!outcome.WorstResidualLabel.empty()) {
        if (std::isfinite(outcome.WorstResidualNorm) && outcome.WorstResidualNorm > 0.0) {
            message += std::format("; largest residual at {} ({:.3g}x tol)",
                                   outcome.WorstResidualLabel,
                                   outcome.WorstResidualNorm);
        } else {
            message += std::format("; largest residual at {}", outcome.WorstResidualLabel);
        }
    }
    return message;
}

} // namespace Nodalys
