/**
 * @file    newton.cpp
 * @brief   Newton-Raphson driver of Nodalys: the iteration loop, its convergence test, and the fallback strategies
 *          (`damped Newton`, `gmin stepping` and `source stepping`).
 * @details
 * ### How the Newton-Raphson Loop Works (`RunNewton`)
 * Each iteration \f$k = 1 \dots \text{MaxIterations}\f$ performs 5 steps:
 * 1. **Linearize & Stamp**: Clear \f$A\f$ and \f$\text{rhs}\f$, stamp every device linearized at \f$x^{(k-1)}\f$, apply
 * active
 *    `.ic` / `.nodeset` clamps, and add \f$G_{\min}\f$ to all node diagonals.
 * 2. **Solve**: Factorize \f$A\f$ with partial-pivoting LU and solve \f$A \cdot x_{\text{cand}} = \text{rhs}\f$.
 * 3. **Damp / Limit (`PNJLIM`)**: Call `device->Limit(x_cand, x_prev)` so forward-biased PN junctions cannot jump by
 *    more than a few thermal voltages \f$V_T\f$ in a single step. If the per-device pass, `gmin stepping`, and
 *    `source stepping` all fail (for example, when shared-node mutations fight each other across a differential pair
 *    or series clamp diodes), the fallback `damped Newton` pass scales the Newton step uniformly along
 *    \f$x_{\text{cand}} - x_{\text{prev}}\f$ instead.
 * 4. **Step-Delta Convergence Check**: Require that no junction was limited on this step and that every unknown \f$i\f$
 *    changed by less than its tolerance. (For node voltages, \f$0.1 \times \text{RelTol}\f$ is used on the step delta
 * so that exponential junction currents \f$I \propto e^{V/V_T}\f$ also settle within \f$\text{RelTol}\f$.)
 * 5. **KCL Residual Verification**: Re-stamp at the converged candidate \f$x\f$ and verify \f$|A(x)\cdot x -
 * \text{rhs}(x)|\f$ satisfies KCL at every node and voltage law on every branch.
 */

#include "newton/newton.h"

#include "devices/sources/independent_sources.h"
#include "devices/stamp_helpers.h"
#include "newton/newton_limit.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <string_view>

namespace Nodalys {

namespace {

/// Stiff Norton conductance in siemens used to clamp `.ic` and `.nodeset` node voltages to ground.
constexpr double NODE_CLAMP_CONDUCTANCE = 1e9;

/**
 * @struct  StampContext
 * @brief   What every stamp of a Newton solve shares: the circuit, the time, the gmin and the nodeset pass.
 */
struct StampContext {
    CompiledCircuit &Compiled;
    const TimeContext &Time;
    double Gmin;
    bool IsNodesetPass;
};

/**
 * @brief   The first fault among the devices at their last stamp, or an empty text.
 */
std::string_view FindFault(const std::vector<std::unique_ptr<Device>> &devices) {
    for (const std::unique_ptr<Device> &device : devices) {
        if (const NonlinearDevice *nonlinear = device->AsNonlinear()) {
            if (const std::string_view fault = nonlinear->GetFault(); !fault.empty()) {
                return fault;
            }
        }
    }
    return {};
}

void StampCircuit(const StampContext &context, const std::vector<double> &x) {
    MnaSystem &sys = *context.Compiled.System;
    sys.Clear();
    for (const std::unique_ptr<Device> &device : context.Compiled.Devices) {
        device->Stamp(sys, x, context.Time);
    }
    // With uic there is no operating point to hold the node in; capacitors start from its voltage instead
    if (context.Time.IsTransientStart && !context.Time.UseInitialConditions) {
        StampNodeClamps(sys, context.Compiled.InitialConditions);
    }
    if (context.IsNodesetPass) {
        StampNodeClamps(sys, context.Compiled.Nodesets);
    }
    sys.AddGminToNodes(context.Gmin);
}

/**
 * @brief   Measures one traced iteration: re-stamps at the iterate and reads its residual, step and limiting.
 */
NewtonIteration MeasureIteration(const StampContext &context,
                                 const std::vector<double> &x,
                                 const ConvergenceOptions &options,
                                 const double step_delta,
                                 const bool any_limited) {
    StampCircuit(context, x);
    return {.Iteration = static_cast<int>(options.Trace->size()) + 1,
            .Residual =
                context.Compiled.System->ResidualNorm(x, options.VoltageAbsTol, options.CurrentAbsTol, options.RelTol),
            .StepDelta = step_delta,
            .IsLimited = any_limited};
}

/**
 * @brief   Whether a converged candidate passes the final verification: no device fault and the residual in tolerance.
 * @details A traced solve already re-stamped at the iterate and measured its residual, which this reuses.
 */
bool VerifyConverged(const StampContext &context,
                     const std::vector<double> &x,
                     const ConvergenceOptions &options,
                     const bool is_traced) {
    if (!is_traced) {
        StampCircuit(context, x);
    }
    if (!FindFault(context.Compiled.Devices).empty()) {
        return false;
    }
    return is_traced
             ? options.Trace->back().Residual <= 1.0
             : context.Compiled.System->CheckResidual(x, options.VoltageAbsTol, options.CurrentAbsTol, options.RelTol);
}

/**
 * @brief   The largest change from the previous iterate, over the tolerance each unknown allows.
 * @return  The worst normalized step; 1 or less means every unknown moved within its tolerance.
 */
double StepDeltaNorm(const MnaSystem &sys,
                     const std::vector<double> &candidate,
                     const std::vector<double> &x,
                     const ConvergenceOptions &options) {
    const int size = sys.GetSize();
    double worst = 0.0;
    for (int index = 0; index < size; ++index) {
        const std::size_t i = static_cast<std::size_t>(index);
        const double abs_tol = sys.IsNodeUnknown(index) ? options.VoltageAbsTol : options.CurrentAbsTol;
        const double tolerance = options.RelTol * std::fabs(candidate[i]) + abs_tol;
        worst = std::max(worst, std::fabs(candidate[i] - x[i]) / tolerance);
    }
    return worst;
}

bool IsStepDeltaWithinTolerance(const MnaSystem &sys,
                                const std::vector<double> &candidate,
                                const std::vector<double> &x,
                                const ConvergenceOptions &options) {
    return StepDeltaNorm(sys, candidate, x, options) <= 1.0;
}

/**
 * @brief   Allocates the reusable vectors for one Newton loop.
 */
StepWorkspace MakeStepWorkspace(const MnaSystem &sys) {
    const auto size = static_cast<std::size_t>(sys.GetSize());
    return {.Candidate = std::vector<double>(size, 0.0),
            .Trial = std::vector<double>(size, 0.0),
            .Scratch = std::vector<double>(size, 0.0)};
}

/**
 * @brief   Records the worst normalized residual row from a failed Newton loop if none is already captured.
 */
void CaptureWorstResidual(const StampContext &context,
                          const std::vector<double> &x,
                          const ConvergenceOptions &options,
                          const bool is_stamped,
                          ResidualPeak &worst) {
    if (worst.Row >= 0 && std::isfinite(worst.Norm)) {
        return;
    }
    if (!is_stamped) {
        StampCircuit(context, x);
    }
    const ResidualPeak peak =
        context.Compiled.System->ResidualWorst(x, options.VoltageAbsTol, options.CurrentAbsTol, options.RelTol);
    if (peak.Row >= 0) {
        worst = peak;
    }
}

/**
 * @brief   Resolves the recorded worst residual row index to a circuit node ID, element name, and readable label.
 */
void ResolveWorstResidual(const CompiledCircuit &compiled, NewtonOutcome &outcome) {
    const int row = outcome.WorstResidualRow;
    const MnaSystem &sys = *compiled.System;
    if (row < 0 || row >= sys.GetSize()) {
        return;
    }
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

int RunNewton(CompiledCircuit &compiled,
              std::vector<double> &x,
              const ConvergenceOptions &options,
              const double gmin,
              const TimeContext &time,
              const bool is_nodeset_pass,
              std::string &fault,
              ResidualPeak &worst_residual,
              const LimitMode limiting = LimitMode::PER_DEVICE) {
    MnaSystem &sys = *compiled.System;
    const StampContext context{compiled, time, gmin, is_nodeset_pass};
    StepWorkspace work = MakeStepWorkspace(sys);
    for (int iteration = 1; iteration <= options.MaxIterations; ++iteration) {
        StampCircuit(context, x);
        const std::string_view stamp_fault = FindFault(compiled.Devices);
        if (!stamp_fault.empty()) {
            fault = stamp_fault;
        }
        if (!sys.Solve(work.Candidate)) {
            CaptureWorstResidual(context, x, options, true, worst_residual);
            return 0;
        }
        const LimitOutcome outcome = ApplyStepLimits(compiled.Devices, work, x, limiting);
        if (outcome == LimitOutcome::FAILED) {
            CaptureWorstResidual(context, x, options, true, worst_residual);
            return 0;
        }
        const bool any_limited = outcome == LimitOutcome::DAMPED;
        const bool is_traced = options.Trace != nullptr;
        const double step_delta = is_traced ? StepDeltaNorm(sys, work.Candidate, x, options) : 0.0;
        const bool converged =
            iteration >= 2 && !any_limited && stamp_fault.empty()
            && (is_traced ? step_delta <= 1.0 : IsStepDeltaWithinTolerance(sys, work.Candidate, x, options));
        x = work.Candidate;
        if (is_traced) {
            options.Trace->push_back(MeasureIteration(context, x, options, step_delta, any_limited));
        }
        if (converged && VerifyConverged(context, x, options, is_traced)) {
            return iteration;
        }
    }
    CaptureWorstResidual(context, x, options, false, worst_residual);
    return 0;
}

/**
 * @brief   Whether the solve finds an operating point, which is what nodesets guide: a DC solve, or the one that starts
 * a transient from its operating point.
 */
bool IsOperatingPointSolve(const TimeContext &time) {
    return !time.IsTransient || (time.IsTransientStart && !time.UseInitialConditions);
}

/**
 * @brief   Gives the devices and bistable seeds their starting guesses of an operating point, which a step inside a
 *          transient already has.
 */
void SeedOperatingPoint(const CompiledCircuit &compiled, std::vector<double> &x, const TimeContext &time) {
    if (!time.IsTransient || time.IsTransientStart) {
        for (const std::unique_ptr<Device> &device : compiled.Devices) {
            if (const NonlinearDevice *nonlinear = device->AsNonlinear()) {
                nonlinear->SeedOperatingPoint(x);
            }
        }
        for (const NodeVoltageDirective &seed : compiled.NodeSeeds) {
            if (seed.Node >= 0 && static_cast<std::size_t>(seed.Node) < x.size()) {
                x[static_cast<std::size_t>(seed.Node)] = seed.Voltage;
            }
        }
    }
}

/**
 * @brief   Gmin stepping: a large conductance (1 mS) from every node to ground makes the network nearly linear, then it
 *          is reduced by 10x per step down to options.Gmin, warm-starting each step from the last.
 */
bool TryGminStepping(CompiledCircuit &compiled,
                     std::vector<double> &x,
                     const TimeContext &time,
                     const bool is_nodeset_pass,
                     const ConvergenceOptions &options,
                     NewtonOutcome &outcome,
                     ResidualPeak &worst_residual,
                     const LimitMode limiting = LimitMode::PER_DEVICE) {
    constexpr double GMIN_STEP_START = 1e-3;
    constexpr double GMIN_STEP_FACTOR = 0.1;
    constexpr int GMIN_STEPS = 10;
    x.assign(static_cast<std::size_t>(compiled.System->GetSize()), 0.0);
    SeedOperatingPoint(compiled, x, time);
    for (int step = 0; step <= GMIN_STEPS; ++step) {
        const double gmin = GMIN_STEP_START * std::pow(GMIN_STEP_FACTOR, static_cast<double>(step));
        if (!RunNewton(compiled,
                       x,
                       options,
                       std::max(gmin, options.Gmin),
                       time,
                       is_nodeset_pass,
                       outcome.Fault,
                       worst_residual,
                       limiting)) {
            return false;
        }
    }
    outcome.Converged = true;
    outcome.Strategy = limiting == LimitMode::PROPORTIONAL ? "damped gmin stepping" : "gmin stepping";
    return true;
}

/**
 * @brief   Source stepping: all independent sources are scaled from 0 up to 100% in 20 linear steps, tracking the
 *          operating point continuously from the trivial zero solution.
 */
bool TrySourceStepping(CompiledCircuit &compiled,
                       std::vector<double> &x,
                       const TimeContext &time,
                       const bool is_nodeset_pass,
                       const ConvergenceOptions &options,
                       NewtonOutcome &outcome,
                       ResidualPeak &worst_residual,
                       const LimitMode limiting = LimitMode::PER_DEVICE) {
    constexpr int SOURCE_STEPS = 20;
    x.assign(static_cast<std::size_t>(compiled.System->GetSize()), 0.0);
    SeedOperatingPoint(compiled, x, time);
    bool has_converged = true;
    for (int step = 1; step <= SOURCE_STEPS && has_converged; ++step) {
        const double scale = static_cast<double>(step) / static_cast<double>(SOURCE_STEPS);
        for (const std::unique_ptr<Device> &device : compiled.Devices) {
            if (IndependentSourceDevice *source = device->AsIndependentSource()) {
                source->SetSourceScale(scale);
            }
        }
        has_converged = RunNewton(compiled,
                                  x,
                                  options,
                                  options.Gmin,
                                  time,
                                  is_nodeset_pass,
                                  outcome.Fault,
                                  worst_residual,
                                  limiting)
                     != 0;
    }
    for (const std::unique_ptr<Device> &device : compiled.Devices) {
        if (IndependentSourceDevice *source = device->AsIndependentSource()) {
            source->SetSourceScale(1.0);
        }
    }
    if (has_converged) {
        outcome.Converged = true;
        outcome.Strategy = limiting == LimitMode::PROPORTIONAL ? "damped source stepping" : "source stepping";
    }
    return has_converged;
}

/**
 * @brief   Damped Newton: scales each Newton step uniformly along `candidate - x` so sibling devices sharing a node
 *          never corrupt one another's junction voltage during limiting.
 */
bool TryDampedNewton(CompiledCircuit &compiled,
                     std::vector<double> &x,
                     const std::vector<double> &start,
                     const TimeContext &time,
                     const bool is_nodeset_pass,
                     const ConvergenceOptions &options,
                     NewtonOutcome &outcome,
                     ResidualPeak &worst_residual) {
    x = start;
    const int iterations = RunNewton(compiled,
                                     x,
                                     options,
                                     options.Gmin,
                                     time,
                                     is_nodeset_pass,
                                     outcome.Fault,
                                     worst_residual,
                                     LimitMode::PROPORTIONAL);
    if (!iterations) {
        return false;
    }
    outcome.Converged = true;
    outcome.Iterations = iterations;
    outcome.Strategy = "damped Newton";
    return true;
}

/**
 * @brief   The strategies that find a solution: plain Newton, gmin stepping, source stepping and damped Newton.
 * @param[in] is_warm_start  Starts the plain attempt from the iterate it is given and not from the seeds of the
 *                           devices, for the pass that continues from a point already found.
 */
NewtonOutcome SolveWithStrategies(CompiledCircuit &compiled,
                                  std::vector<double> &x,
                                  const TimeContext &time,
                                  const bool is_nodeset_pass,
                                  const ConvergenceOptions &options,
                                  const bool is_warm_start) {
    if (!is_warm_start) {
        SeedOperatingPoint(compiled, x, time);
    }
    const std::vector<double> start = x;
    NewtonOutcome outcome;
    ResidualPeak worst_residual;
    if (const int iterations =
            RunNewton(compiled, x, options, options.Gmin, time, is_nodeset_pass, outcome.Fault, worst_residual)) {
        outcome.Converged = true;
        outcome.Iterations = iterations;
        return outcome;
    }
    if (TryGminStepping(compiled, x, time, is_nodeset_pass, options, outcome, worst_residual)
        || TrySourceStepping(compiled, x, time, is_nodeset_pass, options, outcome, worst_residual)) {
        return outcome;
    }
    // Mid-transient steps let RetryAfterNonConvergence shrink the time step rather than settling onto a ringing branch
    if (IsOperatingPointSolve(time)) {
        if (TryDampedNewton(compiled, x, start, time, is_nodeset_pass, options, outcome, worst_residual)
            || TryGminStepping(compiled,
                               x,
                               time,
                               is_nodeset_pass,
                               options,
                               outcome,
                               worst_residual,
                               LimitMode::PROPORTIONAL)
            || TrySourceStepping(compiled,
                                 x,
                                 time,
                                 is_nodeset_pass,
                                 options,
                                 outcome,
                                 worst_residual,
                                 LimitMode::PROPORTIONAL)) {
            return outcome;
        }
    }
    if (worst_residual.Row >= 0) {
        outcome.WorstResidualRow = worst_residual.Row;
        outcome.WorstResidualNorm = worst_residual.Norm;
        ResolveWorstResidual(compiled, outcome);
    }
    return outcome;
}

} // namespace

/**
 * @brief   Stamps stiff Norton voltage clamps to ground for `.ic` or `.nodeset` node directives.
 * @param[in,out] sys     System to stamp into.
 * @param[in]     clamps  Node unknown indices and target voltages to clamp.
 */
void StampNodeClamps(MnaSystem &sys, const std::span<const NodeVoltageDirective> clamps) {
    for (const NodeVoltageDirective &clamp : clamps) {
        StampConductance(sys, clamp.Node, -1, NODE_CLAMP_CONDUCTANCE);
        StampCurrentSource(sys, clamp.Node, -1, -NODE_CLAMP_CONDUCTANCE * clamp.Voltage);
    }
}

/**
 * @brief   Finds the DC or transient-step solution of a compiled circuit with Newton-Raphson.
 * @details A solve that finds an operating point and has nodesets runs twice, as SPICE does: first with every nodeset
 *          pulling its node to its voltage, then released, from the point the first pass found. If the pulled pass
 *          finds nothing the solve goes on without the nodesets.
 * @param[in,out] compiled  The compiled circuit holding the MNA system, devices, and node directives.
 * @param[in,out] x         Initial guess in, converged solution out.
 * @param[in]     time      TimeContext indicating DC or transient operating conditions.
 * @param[in]     options   Convergence tolerances and limits.
 * @return  Outcome with iteration count, fallback strategy, fault reason, and whether it converged.
 */
NewtonOutcome SolveNewton(CompiledCircuit &compiled,
                          std::vector<double> &x,
                          const TimeContext &time,
                          const ConvergenceOptions &options) {
    if (!(time.AppliesNodesets && IsOperatingPointSolve(time) && !compiled.Nodesets.empty())) {
        return SolveWithStrategies(compiled, x, time, false, options, false);
    }
    // As SPICE does: find the point with the nodes pulled to their guesses, then let go and converge again from it
    NewtonOutcome outcome;
    SolveInNodesetPasses(x, [&](std::vector<double> &guess, const NodesetPass pass) {
        outcome = SolveWithStrategies(compiled,
                                      guess,
                                      time,
                                      pass == NodesetPass::PULLED,
                                      options,
                                      pass == NodesetPass::RELEASED);
        return outcome.Converged;
    });
    return outcome;
}

/**
 * @brief   Runs a solve of an operating point through the passes of the nodesets.
 * @details The one place that knows the order: the pulled pass, then the released one from its point, and a plain
 *          solve from the start when either finds nothing. `SolveNewton` and the DC bias of the harmonic balance both
 *          go through it, so a nodeset means the same in both.
 * @param[in,out] x      Initial guess in, solution out; restored to the initial guess when the passes fail before the
 *                       plain solve runs.
 * @param[in]     solve  Runs one pass on `x` and returns whether it converged.
 * @return  What the last pass that ran returned.
 */
bool SolveInNodesetPasses(std::vector<double> &x,
                          const std::function<bool(std::vector<double> &, NodesetPass)> &solve) {
    const std::vector<double> start = x;
    if (solve(x, NodesetPass::PULLED) && solve(x, NodesetPass::RELEASED)) {
        return true;
    }
    x = start;
    return solve(x, NodesetPass::PLAIN);
}

/**
 * @brief   Adds to the message of a solve that failed the fault of a device, when one was seen.
 * @param[in] message  What the analysis says when the solve does not converge.
 * @param[in] outcome  The outcome of the solve.
 * @return  The message, followed by the fault when there is one.
 */
std::string DescribeFailure(std::string message, const NewtonOutcome &outcome) {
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
