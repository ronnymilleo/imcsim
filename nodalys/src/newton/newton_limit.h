/**
 * @file    newton_limit.h
 * @brief   Step-limiting modes and proportional Newton step damping for nonlinear devices.
 */

#ifndef NODALYS_NEWTON_LIMIT_H
#define NODALYS_NEWTON_LIMIT_H

#include "devices/device.h"
#include <memory>
#include <vector>

namespace Nodalys {

/**
 * @enum    LimitMode
 * @brief   How a Newton iteration applies nonlinear device limits to each candidate step.
 */
enum class LimitMode {
    PER_DEVICE,   ///< Apply each device's `Limit()` in place along the candidate vector.
    PROPORTIONAL, ///< Scale the Newton step uniformly along `candidate - x` until every device accepts it.
};

/**
 * @enum    LimitOutcome
 * @brief   Result of applying nonlinear device limits to a candidate Newton step.
 */
enum class LimitOutcome {
    UNLIMITED, ///< The full Newton step satisfied every device's limit without damping.
    DAMPED,    ///< The step was modified to satisfy device limits.
    FAILED,    ///< No positive damping factor within the halving budget satisfied all limits.
};

/**
 * @struct  StepWorkspace
 * @brief   Reusable vectors for one Newton loop so proportional step limiting allocates nothing per iteration.
 */
struct StepWorkspace {
    std::vector<double> Candidate;
    std::vector<double> Trial;
    std::vector<double> Scratch;
};

// Step limiting
LimitOutcome ApplyStepLimits(const std::vector<std::unique_ptr<Device>> &devices,
                             StepWorkspace &work,
                             const std::vector<double> &x,
                             LimitMode mode);

} // namespace Nodalys

#endif // NODALYS_NEWTON_LIMIT_H
