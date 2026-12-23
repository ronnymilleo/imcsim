/**
 * @file    newton.h
 * @brief   Newton-Raphson driver of Nodalys: the iteration loop, its convergence test, and the fallback strategies
 *          (`damped Newton`, `gmin stepping` and `source stepping`).
 */

#ifndef NODALYS_NEWTON_H
#define NODALYS_NEWTON_H

#include "compiler/compiled_circuit.h"
#include "nodalys/analyses.h"
#include <functional>
#include <span>
#include <string>
#include <vector>

namespace Nodalys {

/**
 * @enum    NodesetPass
 * @brief   Which of the passes of a solve with nodesets is being run.
 */
enum class NodesetPass {
    PULLED,   ///< The nodes are pulled to their guesses.
    RELEASED, ///< The nodesets are let go, starting from the point the pulled pass found.
    PLAIN,    ///< No nodeset acts, as a solve of a circuit without any.
};

/**
 * @struct  NewtonOutcome
 * @brief   What a Newton solve ended with, for diagnostic messages.
 */
struct NewtonOutcome {
    bool Converged = false;
    int Iterations = 0;
    /// What recovered a difficult circuit: "damped Newton", "gmin stepping", "source stepping", "damped gmin stepping"
    /// or "damped source stepping"; empty for a plain Newton solve.
    std::string Strategy;
    /// Why a device could not be stamped at some iterate, such as a behavioral source whose expression has no value
    /// there; empty when none ever failed. It is the likely cause when the solve did not converge.
    std::string Fault;
    /// Zero-based MNA unknown index with the largest normalized residual on failure, or -1 when unavailable.
    int WorstResidualRow = -1;
    double WorstResidualNorm = 0.0; ///< Largest normalized residual recorded on failure, or 0 when unavailable.
    /// Top-level 1-based circuit node ID when `WorstResidualRow` is a circuit node unknown, or -1 otherwise.
    int WorstResidualNode = -1;
    /// Element name owning `WorstResidualRow` when it is a branch current unknown; empty otherwise.
    std::string WorstResidualElement;
    /// Human-readable label for `WorstResidualRow` (such as "node 3" or "I(v1)"); empty when unavailable.
    std::string WorstResidualLabel;
};

// Clamps and nonlinear solve
void StampNodeClamps(MnaSystem &sys, std::span<const NodeVoltageDirective> clamps);
NewtonOutcome SolveNewton(CompiledCircuit &compiled,
                          std::vector<double> &x,
                          const TimeContext &time,
                          const ConvergenceOptions &options);
bool SolveInNodesetPasses(std::vector<double> &x, const std::function<bool(std::vector<double> &, NodesetPass)> &solve);
std::string DescribeFailure(std::string message, const NewtonOutcome &outcome);

} // namespace Nodalys

#endif // NODALYS_NEWTON_H
