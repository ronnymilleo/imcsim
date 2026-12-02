/**
 * @file    hb_continuation.cpp
 * @brief   Moves the excitation of a solved harmonic balance to the next one of a sweep, in smaller steps when Newton
 *          cannot take it at once.
 */

#include "analyses/hb/hb_continuation.h"

#include <algorithm>
#include <utility>

namespace Nodalys {

namespace {

/// Halvings a step may take before the continuation gives up at the point it was going to.
constexpr int MAX_STEP_HALVINGS = 8;
/// Share of the whole step within which the excitation counts as having reached the next point.
constexpr double STEP_END_SHARE = 1e-12;

} // namespace

/**
 * @brief   Solves the balance at the excitation set from the state in `x_hb`: directly for a linear circuit, by Newton
 *          from the state otherwise.
 * @param[in]     continuation  The balance, the devices by role and the convergence options.
 * @param[in,out] x_hb          The state to start from; the solution when it converged.
 * @return  Whether the balance converged, with the iterations it took.
 */
HbSolveOutcome SolveFromState(const HbContinuation &continuation, std::vector<double> &x_hb) {
    if (continuation.Partitioned.NonlinearDevices.empty()) {
        return {.Converged = SolveLinearCircuit(continuation.Ws, x_hb), .Iterations = 1, .Strategy = "linear"};
    }
    return ContinueHarmonicBalance(continuation.Ws, continuation.Options, x_hb);
}

/**
 * @brief   Takes the excitation from the point solved to the next one, from the solution in `x_hb`.
 * @details The excitation is a function of a share that runs from 0, the point solved, to 1, the next one. The whole
 *          step is tried first; when Newton does not converge, the step is halved and the state restored, and each
 *          step that converges is kept, until the share reaches 1 or the step is 2^-8 of the whole.
 * @param[in]     continuation  The balance, the devices by role and the convergence options.
 * @param[in]     set_share     Sets the excitation of the balance at a share of the way to the next point.
 * @param[in,out] x_hb          The solution of the point solved; the one of the next point on success.
 * @return  The iterations of all the steps, or why the next point was not reached: a stop, or no convergence even in
 *          the smallest step.
 */
std::expected<HbSolveOutcome, std::string> RampExcitation(const HbContinuation &continuation,
                                                          const std::function<void(double)> &set_share,
                                                          std::vector<double> &x_hb) {
    const double min_step = 1.0 / static_cast<double>(1 << MAX_STEP_HALVINGS);
    double reached = 0.0;
    double step = 1.0;
    int iterations = 0;
    std::vector<double> backup;
    while (1.0 - reached > STEP_END_SHARE) {
        const double next = std::min(1.0, reached + step);
        set_share(next);
        backup = x_hb;
        const HbSolveOutcome stage = SolveFromState(continuation, x_hb);
        if (continuation.Ws.IsStopped) {
            return std::unexpected("The harmonic balance was stopped before it converged");
        }
        if (stage.Converged) {
            iterations += stage.Iterations;
            reached = next;
            continue;
        }
        x_hb = std::move(backup);
        step /= 2.0;
        if (step < min_step) {
            return std::unexpected("Harmonic balance did not converge, even in smaller steps from the point before");
        }
    }
    return HbSolveOutcome{.Converged = true, .Iterations = iterations, .Strategy = "continuation"};
}

} // namespace Nodalys
