/**
 * @file    newton_limit.cpp
 * @brief   Step-limiting modes and proportional Newton step damping for nonlinear devices.
 */

#include "newton/newton_limit.h"

#include <cstddef>

namespace Nodalys {

namespace {

/// Maximum step halvings while searching for a damping factor accepted by every device's `Limit()`.
constexpr int MAX_LIMIT_HALVINGS = 52;
/// Bisection refinement steps after bracketing the largest accepted damping factor.
constexpr int LIMIT_BISECTION_STEPS = 4;

bool LimitDevices(const std::vector<std::unique_ptr<Device>> &devices,
                  std::vector<double> &candidate,
                  const std::vector<double> &x) {
    bool any_limited = false;
    for (const std::unique_ptr<Device> &device : devices) {
        if (const NonlinearDevice *nonlinear = device->AsNonlinear();
            nonlinear != nullptr && nonlinear->Limit(candidate, x)) {
            any_limited = true;
        }
    }
    return any_limited;
}

bool WouldLimitAnyDevice(const std::vector<std::unique_ptr<Device>> &devices,
                         const std::vector<double> &trial,
                         const std::vector<double> &x,
                         std::vector<double> &scratch) {
    scratch = trial;
    for (const std::unique_ptr<Device> &device : devices) {
        if (const NonlinearDevice *nonlinear = device->AsNonlinear();
            nonlinear != nullptr && nonlinear->Limit(scratch, x)) {
            return true;
        }
    }
    return false;
}

void InterpolateStep(const std::vector<double> &x,
                     const std::vector<double> &candidate,
                     const double alpha,
                     std::vector<double> &out) {
    for (std::size_t index = 0; index < x.size(); ++index) {
        out[index] = x[index] + alpha * (candidate[index] - x[index]);
    }
}

/**
 * @brief   Scales the Newton step uniformly along `candidate - x` until every device accepts it without limiting.
 * @details Per-device in-place `Limit()` mutation can corrupt voltages across sibling devices sharing a node (such as
 *          a differential pair sharing a tail node or series clamp diodes), driving Newton into limit cycles or extreme
 *          junction bias. Uniform scaling preserves the Newton direction and keeps all junction voltages consistent.
 */
LimitOutcome DampStepToLimits(const std::vector<std::unique_ptr<Device>> &devices,
                              StepWorkspace &work,
                              const std::vector<double> &x) {
    if (!WouldLimitAnyDevice(devices, work.Candidate, x, work.Scratch)) {
        return LimitOutcome::UNLIMITED;
    }
    double low = 0.0;
    double high = 1.0;
    double alpha = 0.5;
    for (int step = 0; step < MAX_LIMIT_HALVINGS; ++step) {
        InterpolateStep(x, work.Candidate, alpha, work.Trial);
        if (!WouldLimitAnyDevice(devices, work.Trial, x, work.Scratch)) {
            low = alpha;
            break;
        }
        high = alpha;
        alpha *= 0.5;
    }
    if (low == 0.0) {
        return LimitOutcome::FAILED;
    }
    for (int step = 0; step < LIMIT_BISECTION_STEPS; ++step) {
        const double mid = 0.5 * (low + high);
        InterpolateStep(x, work.Candidate, mid, work.Trial);
        if (!WouldLimitAnyDevice(devices, work.Trial, x, work.Scratch)) {
            low = mid;
        } else {
            high = mid;
        }
    }
    InterpolateStep(x, work.Candidate, low, work.Candidate);
    return LimitOutcome::DAMPED;
}

} // namespace

/**
 * @brief   Applies nonlinear device limits to `work.Candidate` using the selected limiting mode.
 * @param[in]     devices  Circuit devices queried via `AsNonlinear()->Limit()`.
 * @param[in,out] work     Reusable candidate and scratch vectors for the current Newton iteration.
 * @param[in]     x        Previous Newton iterate.
 * @param[in]     mode     Per-device in-place limiting or uniform proportional step damping.
 * @return  Whether the step was left untouched, damped/limited, or failed to find a feasible damping factor.
 */
LimitOutcome ApplyStepLimits(const std::vector<std::unique_ptr<Device>> &devices,
                             StepWorkspace &work,
                             const std::vector<double> &x,
                             const LimitMode mode) {
    if (mode == LimitMode::PROPORTIONAL) {
        return DampStepToLimits(devices, work, x);
    }
    return LimitDevices(devices, work.Candidate, x) ? LimitOutcome::DAMPED : LimitOutcome::UNLIMITED;
}

} // namespace Nodalys
