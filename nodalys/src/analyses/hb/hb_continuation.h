/**
 * @file    hb_continuation.h
 * @brief   Moves the excitation of a solved harmonic balance to the next one of a sweep, in smaller steps when Newton
 *          cannot take it at once.
 */

#ifndef NODALYS_HB_CONTINUATION_H
#define NODALYS_HB_CONTINUATION_H

#include "analyses/hb/hb_setup.h"
#include "analyses/hb/hb_solve.h"
#include "analyses/hb/hb_workspace.h"
#include "newton/newton.h"
#include <expected>
#include <functional>
#include <string>
#include <vector>

namespace Nodalys {

/**
 * @struct  HbContinuation
 * @brief   What a step of a continuation solves: the balance, the devices by role and the convergence options.
 */
struct HbContinuation {
    HbWorkspace &Ws;
    const PartitionedCircuit &Partitioned;
    const ConvergenceOptions &Options;
};

// Steps
[[nodiscard]] HbSolveOutcome SolveFromState(const HbContinuation &continuation, std::vector<double> &x_hb);
[[nodiscard]] std::expected<HbSolveOutcome, std::string> RampExcitation(const HbContinuation &continuation,
                                                                        const std::function<void(double)> &set_share,
                                                                        std::vector<double> &x_hb);

} // namespace Nodalys

#endif // NODALYS_HB_CONTINUATION_H
