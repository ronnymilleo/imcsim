/**
 * @file    transient_events.cpp
 * @brief   Bracketed root finding for exact threshold-crossing event instants during transient steps.
 */

#include "analyses/transient/transient_events.h"

#include "analyses/transient/transient_devices.h"
#include "devices/device.h"
#include "newton/newton.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <memory>
#include <utility>

namespace Nodalys {

namespace {

constexpr double EVENT_REL_TOL = 1e-12;
constexpr double MIN_EVENT_STEP = 1e-15;
constexpr int MAX_ROOT_ITERATIONS = 50;
constexpr double SECANT_GUARD_MARGIN = 1e-3;

struct ActiveIndicator {
    const EventDevice *Device = nullptr;
    std::size_t Index = 0;
    double StartValue = 0.0;
    double Scale = 1.0;
};

struct BracketState {
    double LowTime = 0.0;
    double HighTime = 0.0;
    double LowValue = 0.0;
    double HighValue = 0.0;
    double WeightedLow = 0.0;
    double WeightedHigh = 0.0;
    int SameSideCount = 0;
    std::vector<double> LowX;
    std::vector<double> HighX;
};

std::vector<ActiveIndicator> CollectActiveIndicators(const CompiledCircuit &compiled,
                                                     const std::vector<double> &start_x) {
    std::vector<ActiveIndicator> active;
    for (const std::unique_ptr<Device> &device : compiled.Devices) {
        const EventDevice *event = device->AsEvent();
        if (event == nullptr) {
            continue;
        }
        const std::size_t count = event->EventCount();
        for (std::size_t i = 0; i < count; ++i) {
            const double val = event->EvaluateEvent(i, start_x);
            if (val < 0.0) {
                active.push_back(
                    {.Device = event, .Index = i, .StartValue = val, .Scale = std::max(1.0, std::fabs(val))});
            }
        }
    }
    return active;
}

bool HasIndicatorCrossed(const std::vector<ActiveIndicator> &active, const std::vector<double> &x) {
    return std::ranges::any_of(active, [&x](const ActiveIndicator &item) {
        return item.Device->EvaluateEvent(item.Index, x) >= 0.0;
    });
}

void RefreshIndicatorScales(std::vector<ActiveIndicator> &active, const std::vector<double> &end_x) {
    for (ActiveIndicator &item : active) {
        const double end_val = item.Device->EvaluateEvent(item.Index, end_x);
        item.Scale = std::max({1.0, std::fabs(item.StartValue), std::fabs(end_val)});
    }
}

double EvaluateCombined(const std::vector<ActiveIndicator> &active, const std::vector<double> &x) {
    double combined = -std::numeric_limits<double>::infinity();
    for (const ActiveIndicator &item : active) {
        combined = std::max(combined, item.Device->EvaluateEvent(item.Index, x) / item.Scale);
    }
    return combined;
}

NewtonOutcome SolveProbe(CompiledCircuit &compiled,
                         const EventSearchRequest &request,
                         const double target_time,
                         const bool hold_discrete_state,
                         std::vector<double> &x) {
    const TimeContext context{.IsTransient = true,
                              .UseInitialConditions = false,
                              .BackwardEuler = request.IsRestart,
                              .Method = request.Method,
                              .PreviousTimeStep = request.PreviousStep,
                              .HoldDiscreteState = hold_discrete_state,
                              .Time = target_time,
                              .TimeStep = target_time - request.StartTime};
    return SolveNewton(compiled, x, context, request.Options);
}

bool SolveHeldProbe(CompiledCircuit &compiled,
                    const EventSearchRequest &request,
                    const double target_time,
                    std::vector<double> &x) {
    NewtonOutcome outcome = SolveProbe(compiled, request, target_time, true, x);
    RejectDeviceStep(compiled);
    if (!outcome.Converged) {
        x = request.StartX;
        outcome = SolveProbe(compiled, request, target_time, true, x);
        RejectDeviceStep(compiled);
    }
    return outcome.Converged;
}

double PickCandidateTime(const BracketState &bracket) {
    const double span = bracket.HighTime - bracket.LowTime;
    const double midpoint = bracket.LowTime + 0.5 * span;
    if (std::abs(bracket.SameSideCount) >= 2) {
        return midpoint;
    }
    const double denom = bracket.WeightedHigh - bracket.WeightedLow;
    if (std::fabs(denom) <= 0.0) {
        return midpoint;
    }
    const double secant = bracket.HighTime - bracket.WeightedHigh * span / denom;
    const double margin = SECANT_GUARD_MARGIN * span;
    if (secant > bracket.LowTime + margin && secant < bracket.HighTime - margin) {
        return secant;
    }
    return midpoint;
}

void UpdateBracket(BracketState &bracket,
                   const double candidate_time,
                   const double candidate_value,
                   std::vector<double> candidate_x) {
    if (candidate_value < 0.0) {
        if (bracket.SameSideCount > 0) {
            const double weight = 1.0 - candidate_value / bracket.LowValue;
            bracket.WeightedHigh *= (weight > 0.0) ? weight : 0.5;
        }
        bracket.LowTime = candidate_time;
        bracket.LowValue = candidate_value;
        bracket.WeightedLow = candidate_value;
        bracket.LowX = std::move(candidate_x);
        bracket.SameSideCount = bracket.SameSideCount > 0 ? bracket.SameSideCount + 1 : 1;
        return;
    }
    if (bracket.SameSideCount < 0) {
        const double weight = bracket.HighValue > 0.0 ? (1.0 - candidate_value / bracket.HighValue) : 0.5;
        bracket.WeightedLow *= (weight > 0.0) ? weight : 0.5;
    }
    bracket.HighTime = candidate_time;
    bracket.HighValue = candidate_value;
    bracket.WeightedHigh = candidate_value;
    bracket.HighX = std::move(candidate_x);
    bracket.SameSideCount = bracket.SameSideCount < 0 ? bracket.SameSideCount - 1 : -1;
}

std::optional<double> RefineBracket(CompiledCircuit &compiled,
                                    const EventSearchRequest &request,
                                    const std::vector<ActiveIndicator> &active,
                                    BracketState &bracket,
                                    const double tol) {
    std::vector<double> candidate_x(request.StartX.size(), 0.0);
    for (int iter = 0; iter < MAX_ROOT_ITERATIONS && (bracket.HighTime - bracket.LowTime) > tol; ++iter) {
        if (std::abs(bracket.SameSideCount) >= 2) {
            bracket.WeightedLow = bracket.LowValue;
            bracket.WeightedHigh = bracket.HighValue;
        }
        const double candidate_time = PickCandidateTime(bracket);
        const double alpha = (candidate_time - bracket.LowTime) / (bracket.HighTime - bracket.LowTime);
        for (std::size_t i = 0; i < candidate_x.size(); ++i) {
            candidate_x[i] = bracket.LowX[i] + alpha * (bracket.HighX[i] - bracket.LowX[i]);
        }
        if (!SolveHeldProbe(compiled, request, candidate_time, candidate_x)) {
            return std::nullopt;
        }
        const double candidate_value = EvaluateCombined(active, candidate_x);
        UpdateBracket(bracket, candidate_time, candidate_value, candidate_x);
    }
    return bracket.HighTime;
}

std::optional<double> RunRootSearch(CompiledCircuit &compiled,
                                    const EventSearchRequest &request,
                                    std::vector<ActiveIndicator> &active,
                                    const double tol) {
    std::vector<double> held_end_x = request.StartX;
    if (!SolveHeldProbe(compiled, request, request.EndTime, held_end_x)) {
        return std::nullopt;
    }
    RefreshIndicatorScales(active, held_end_x);
    const double low_val = EvaluateCombined(active, request.StartX);
    const double high_val = EvaluateCombined(active, held_end_x);
    if (low_val >= 0.0 || high_val < 0.0) {
        return std::nullopt;
    }
    BracketState bracket{.LowTime = request.StartTime,
                         .HighTime = request.EndTime,
                         .LowValue = low_val,
                         .HighValue = high_val,
                         .WeightedLow = low_val,
                         .WeightedHigh = high_val,
                         .LowX = request.StartX,
                         .HighX = std::move(held_end_x)};
    const std::optional<double> root_time = RefineBracket(compiled, request, active, bracket, tol);
    if (!root_time || *root_time >= request.EndTime - tol) {
        return std::nullopt;
    }
    const double nudged = (bracket.HighValue == 0.0) ? std::min(request.EndTime, *root_time + 0.5 * tol) : *root_time;
    const double landed = std::max(nudged, request.StartTime + tol);
    return landed < request.EndTime - tol ? std::optional<double>(landed) : std::nullopt;
}

} // namespace

/**
 * @brief   Computes the event root-finding time tolerance at `target_time`.
 * @param[in] target_time  Step end time in seconds.
 * @return  Time tolerance in seconds.
 */
double EventTimeTolerance(const double target_time) {
    return std::max(EVENT_REL_TOL * std::max(1.0, std::fabs(target_time)), MIN_EVENT_STEP);
}

/**
 * @brief   Locates the earliest threshold crossing inside `(StartTime, EndTime]` when a step crosses an event.
 * @details Evaluates trial Newton solves at candidate instants with `HoldDiscreteState = true` using Anderson-Bjorck
 *          bracketed root finding safeguarded by bisection. Restores the converged unheld state at `EndTime` if a
 *          switch occurred without a smooth indicator crossing or if the root already lies within tolerance of
 *          `EndTime`.
 * @param[in,out] compiled  Compiled circuit holding the devices.
 * @param[in]     request   Step interval, integration context, and committed start state.
 * @param[in,out] end_x     Trial solution at `EndTime`, updated if restored after a rejected probe.
 * @return  Refined post-root time `t*` inside `(StartTime, EndTime - tol)`, or `std::nullopt` when no retry is needed.
 */
std::optional<double>
LocateStepEvent(CompiledCircuit &compiled, const EventSearchRequest &request, std::vector<double> &end_x) {
    const double tol = EventTimeTolerance(request.EndTime);
    if (request.EndTime - request.StartTime <= 2.0 * tol) {
        return std::nullopt;
    }
    std::vector<ActiveIndicator> active = CollectActiveIndicators(compiled, request.StartX);
    if (active.empty()) {
        return std::nullopt;
    }
    const bool any_switched = HasDeviceSwitched(compiled);
    if (!any_switched && !HasIndicatorCrossed(active, end_x)) {
        return std::nullopt;
    }
    if (any_switched) {
        RejectDeviceStep(compiled);
    }
    if (const std::optional<double> landed = RunRootSearch(compiled, request, active, tol)) {
        return landed;
    }
    if (any_switched) {
        RestorePostEventPoint(compiled, request, end_x);
    }
    return std::nullopt;
}

/**
 * @brief   Evaluates the pre-switch solution at `EndTime` with discrete states held, leaving devices on the pre-event
 *          branch so pre-switch currents can be read before restoring `post_x` via `RestorePostEventPoint`.
 * @param[in,out] compiled  Compiled circuit holding the devices.
 * @param[in]     request   Step interval, integration context, and committed start state.
 * @param[in,out] post_x    Converged post-switch solution at `EndTime` (restored if the held solve fails).
 * @return  Pre-switch solution vector at `EndTime` when the held solve converged, or `std::nullopt`.
 */
std::optional<std::vector<double>>
SolvePreEventPoint(CompiledCircuit &compiled, const EventSearchRequest &request, std::vector<double> &post_x) {
    RejectDeviceStep(compiled);
    std::vector<double> pre_x = request.StartX;
    if (SolveHeldProbe(compiled, request, request.EndTime, pre_x)) {
        return pre_x;
    }
    RestorePostEventPoint(compiled, request, post_x);
    return std::nullopt;
}

/**
 * @brief   Restores the converged unheld post-switch state at `EndTime` after a rejected or pre-event probe.
 * @param[in,out] compiled  Compiled circuit holding the devices.
 * @param[in]     request   Step interval, integration context, and committed start state.
 * @param[in,out] post_x    Converged post-switch solution at `EndTime`.
 */
void RestorePostEventPoint(CompiledCircuit &compiled, const EventSearchRequest &request, std::vector<double> &post_x) {
    std::vector<double> restored = post_x;
    if (SolveProbe(compiled, request, request.EndTime, false, restored).Converged) {
        post_x = std::move(restored);
    }
}

} // namespace Nodalys
