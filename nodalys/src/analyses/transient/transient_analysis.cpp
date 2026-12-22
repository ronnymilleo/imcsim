/**
 * @file    transient_analysis.cpp
 * @brief   Nonlinear time-domain transient analysis solver with adaptive stepping.
 */

#include "analyses/analyses.h"

#include "analyses/common/analysis_preamble.h"
#include "analyses/common/solution_readout.h"
#include "analyses/transient/dense_output.h"
#include "analyses/transient/transient_collector.h"
#include "analyses/transient/transient_devices.h"
#include "analyses/transient/transient_events.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <limits>
#include <optional>
#include <utility>

namespace Nodalys {

namespace {

constexpr double LTE_REJECT_FACTOR = 2.0;
constexpr double LTE_SAFETY = 0.9;
constexpr double STEP_GROW_LIMIT = 3.0;
constexpr double STEP_SHRINK_LIMIT = 0.3;
constexpr double MIN_STEP = 1e-15;
/// Share of the way to the following corner that the step leaving a corner covers, as ngspice does.
constexpr double CORNER_STEP_SHARE = 0.1;
/// Factor that a step shrinks by when its solve does not converge.
constexpr double RETRY_STEP_SHRINK = 0.1;
/// Error ratio above which a rejected step is retried with Backward Euler, which does not ring.
constexpr double RESTART_ERROR_RATIO = 4.0;
/// Lowest error ratio that the growth of the step is based on, so a step that made no error cannot grow without bound.
constexpr double MIN_ERROR_RATIO = 1e-3;
/// Exponent that turns an error ratio into a step ratio; the error of the integration methods goes with the cube of the
/// step.
constexpr double STEP_ERROR_EXPONENT = -1.0 / 3.0;
/// Share of the largest step below which a step that switches a device is accepted whatever its error estimate: the
/// estimate then measures the jump in slope at the switch, which no smaller step removes.
constexpr double SWITCH_RESOLUTION_SHARE = 1e-6;

/**
 * @struct  StepState
 * @brief   Where the time stepping stands: the time, the length of the steps, and the solutions of the last three
 *          points, which the error of the next step is estimated from.
 */
struct StepState {
    double Time = 0.0;
    double Step = 0.0;
    double PreviousStep = 0.0;
    double OlderStep = 0.0;
    /// Backward Euler starts the run and leaves every corner, where the trapezoidal rule would ring.
    bool IsRestart = true;
    double NextCorner = std::numeric_limits<double>::infinity();
    double NextSourceCorner = std::numeric_limits<double>::infinity();
    double PendingEventCorner = std::numeric_limits<double>::infinity();
    double LastEventProbeStart = -std::numeric_limits<double>::infinity();
    std::vector<double> Now;
    std::vector<double> Old;
    std::vector<double> Older;
    std::vector<double> CurrentsNow;
    std::vector<double> CurrentsOld;
    std::vector<double> CurrentsOlder;
};

/**
 * @struct  StepPlan
 * @brief   Flags telling whether the planned step lands on a scheduled corner or an event corner.
 */
struct StepPlan {
    bool ReachesSourceOrDeviceCorner = false;
    bool ReachesEventCorner = false;
};

/**
 * @struct  SteppingOutcome
 * @brief   Outcome of the adaptive transient time-stepping loop.
 */
struct SteppingOutcome {
    bool IsStopped = false;
    std::optional<std::string> Failure;
};

/**
 * @brief   Solves the point the transient starts from: the initial conditions when the circuit has them, the
 *          operating point otherwise.
 * @return  The solution at time zero, or why none was found.
 */
std::expected<std::vector<double>, std::string> SolveStart(CompiledCircuit &compiled,
                                                           const bool has_initial_conditions,
                                                           const double output_step,
                                                           const ConvergenceOptions &options,
                                                           std::vector<DiagnosticMessage> *messages,
                                                           const std::vector<double> *initial_op) {
    if (const std::optional<std::string> unsupported = CheckTransientDevices(compiled)) {
        return std::unexpected(*unsupported);
    }
    const auto size = static_cast<std::size_t>(compiled.System->GetSize());
    const bool is_warm = !has_initial_conditions && initial_op != nullptr && initial_op->size() == size;
    const TimeContext initial = has_initial_conditions
                                  ? TimeContext{.IsTransient = true,
                                                .UseInitialConditions = true,
                                                .IsTransientStart = true,
                                                .Time = 0.0,
                                                .TimeStep = output_step}
                                  : TimeContext{.IsTransientStart = true, .AppliesNodesets = !is_warm};
    std::vector<double> x = is_warm ? *initial_op : std::vector<double>(size, 0.0);
    const NewtonOutcome outcome = SolveNewton(compiled, x, initial, options);
    if (!outcome.Converged) {
        RecordFailureDiagnostic(outcome, has_initial_conditions ? "initial point" : "operating point", messages);
        return std::unexpected(DescribeFailure(has_initial_conditions
                                                   ? "Nodalys could not start the transient from the initial conditions"
                                                   : "Nodalys found no operating point to start the transient from",
                                               outcome));
    }
    DescribeOutcome(outcome, has_initial_conditions ? "initial point" : "operating point", messages);
    return x;
}

/**
 * @brief   Decides whether the error estimate of a solved step rejects it.
 * @details A device that switches inside the step bends the waveforms there, which the estimate, built from the
 *          points before the switch, reads as an error that no shorter step removes. Such a step is accepted once it
 *          is shorter than a tiny share of the largest step, and the history restarts after it, as after a corner.
 * @return  True when the step must be retried shorter.
 */
bool IsRejectedByError(const double ratio, const double step, const double max_step, const bool has_switched) {
    if (ratio <= LTE_REJECT_FACTOR) {
        return false;
    }
    return !has_switched || step > SWITCH_RESOLUTION_SHARE * max_step;
}

bool RetryForMissedBreakpoint(CompiledCircuit &compiled, StepState &state) {
    const double step_end = state.Time + state.Step;
    const double missed = FindMissedBreakpoint(compiled, state.Time, step_end);
    if (!std::isfinite(missed) || missed <= state.Time + MIN_STEP || missed >= step_end - MIN_STEP) {
        return false;
    }
    RejectDeviceStep(compiled);
    state.NextCorner = missed;
    state.Step = missed - state.Time;
    return true;
}

bool RetryForEvent(CompiledCircuit &compiled,
                   const TransientConfig &settings,
                   const ConvergenceOptions &options,
                   StepState &state,
                   std::vector<double> &x_new) {
    const double step_end = state.Time + state.Step;
    const double tol = EventTimeTolerance(step_end);
    if (state.Time == state.LastEventProbeStart && std::fabs(step_end - state.PendingEventCorner) <= tol) {
        return false;
    }
    const EventSearchRequest request{.StartTime = state.Time,
                                     .EndTime = step_end,
                                     .PreviousStep = state.PreviousStep,
                                     .IsRestart = state.IsRestart,
                                     .Method = settings.Method,
                                     .Options = options,
                                     .StartX = state.Now};
    if (const std::optional<double> event_time = LocateStepEvent(compiled, request, x_new)) {
        state.PendingEventCorner = *event_time;
        state.LastEventProbeStart = state.Time;
        state.Step = *event_time - state.Time;
        return true;
    }
    return false;
}

/**
 * @brief   Plans the next step so that it ends on the stop time, or on the corner it would otherwise jump over.
 * @return  Flags indicating whether the step ends on a scheduled corner or an event corner.
 */
StepPlan PlanStep(StepState &state, const double stop_time) {
    state.Step = std::min(state.Step, stop_time - state.Time);
    const double corner = std::min(state.NextCorner, state.PendingEventCorner);
    if (state.Time + state.Step < corner) {
        return {};
    }
    state.Step = corner - state.Time;
    return {.ReachesSourceOrDeviceCorner = state.NextCorner <= corner,
            .ReachesEventCorner = state.PendingEventCorner <= corner};
}

NewtonOutcome SolveStep(CompiledCircuit &compiled,
                        const StepState &state,
                        const IntegrationMethod method,
                        const ConvergenceOptions &options,
                        std::vector<double> &x_new) {
    const TimeContext context{.IsTransient = true,
                              .UseInitialConditions = false,
                              .BackwardEuler = state.IsRestart,
                              .Method = method,
                              .PreviousTimeStep = state.PreviousStep,
                              .Time = state.Time + state.Step,
                              .TimeStep = state.Step};
    return SolveNewton(compiled, x_new, context, options);
}

/**
 * @brief   Discards a step whose solve did not converge and shortens the next try.
 * @return  The failure when the step has collapsed, or nothing while there is room to try again.
 */
std::optional<std::string> RetryAfterNonConvergence(CompiledCircuit &compiled,
                                                    StepState &state,
                                                    const NewtonOutcome &outcome,
                                                    std::vector<DiagnosticMessage> *messages) {
    RejectDeviceStep(compiled);
    state.Step *= RETRY_STEP_SHRINK;
    if (state.Step < MIN_STEP) {
        RecordFailureDiagnostic(outcome, "transient", messages);
        return DescribeFailure(
            std::format("Nodalys could not converge at t = {}; the time step collapsed", state.Time + state.Step),
            outcome);
    }
    return std::nullopt;
}

/**
 * @brief   Discards a step whose error is above the tolerances and shortens the next try by the error.
 * @return  The failure when the step has collapsed, or nothing while there is room to try again.
 */
std::optional<std::string> RetryAfterRejection(CompiledCircuit &compiled, StepState &state, const double ratio) {
    RejectDeviceStep(compiled);
    if (ratio > RESTART_ERROR_RATIO) {
        // Sharp corners (such as a clamp diode turning on or off) excite trapezoidal ringing; retry with
        // Backward Euler without discarding the step history
        state.IsRestart = true;
    }
    state.Step =
        std::max(state.Step * std::max(LTE_SAFETY * std::pow(ratio, STEP_ERROR_EXPONENT), STEP_SHRINK_LIMIT), MIN_STEP);
    if (state.Step <= MIN_STEP) {
        return std::format("Nodalys kept rejecting the time step at t = {}; the step collapsed", state.Time);
    }
    return std::nullopt;
}

void ResetAfterDiscontinuity(StepState &state) {
    // The slope changes at a corner, and at a switch that flipped inside the step, so the points before it
    // say nothing about the error after it
    state.IsRestart = true;
    state.PreviousStep = 0.0;
    state.OlderStep = 0.0;
    state.Old = state.Now;
    state.Older = state.Now;
    state.CurrentsOld = state.CurrentsNow;
    state.CurrentsOlder = state.CurrentsNow;
    if (std::isfinite(state.NextCorner)) {
        state.Step = std::max(std::min(state.Step, CORNER_STEP_SHARE * (state.NextCorner - state.Time)), MIN_STEP);
    }
}

void AppendSegmentPoints(const StepState &state,
                         TransientCollector &collector,
                         const std::vector<double> &x_end,
                         const std::vector<double> &currents_end,
                         const double end_time,
                         const bool ends_at_switch) {
    collector.AppendSegment({.Grid = {.StartTime = state.Time,
                                      .EndTime = end_time,
                                      .PreviousStep = state.PreviousStep,
                                      .OlderStep = state.OlderStep},
                             .X = {.Older = state.Older, .Old = state.Old, .Start = state.Now, .End = x_end},
                             .Currents = {.Older = state.CurrentsOlder,
                                          .Old = state.CurrentsOld,
                                          .Start = state.CurrentsNow,
                                          .End = currents_end}},
                            ends_at_switch);
}

bool TryInterpolatePreSwitchSegment(CompiledCircuit &compiled,
                                    const EventSearchRequest &request,
                                    const StepState &state,
                                    TransientCollector &collector,
                                    std::vector<double> &x_new) {
    if (!collector.HasGridPointBefore(request.EndTime)) {
        return false;
    }
    const std::optional<std::vector<double>> pre_x = SolvePreEventPoint(compiled, request, x_new);
    if (!pre_x) {
        return false;
    }
    AppendSegmentPoints(state, collector, *pre_x, ReadCurrentValues(compiled, *pre_x), request.EndTime, true);
    RestorePostEventPoint(compiled, request, x_new);
    return true;
}

void AdvanceStepHistory(StepState &state,
                        const std::vector<double> &x_new,
                        std::vector<double> currents_new,
                        const double end_time) {
    state.CurrentsOlder = std::exchange(state.CurrentsOld, std::exchange(state.CurrentsNow, std::move(currents_new)));
    state.Older = std::exchange(state.Old, std::exchange(state.Now, x_new));
    state.Time = end_time;
    state.OlderStep = std::exchange(state.PreviousStep, state.Step);
    state.IsRestart = false;
}

void UpdateStepAfterAccept(CompiledCircuit &compiled,
                           StepState &state,
                           const double ratio,
                           const StepPlan &plan,
                           const bool has_switched,
                           const double max_step) {
    if (plan.ReachesEventCorner || state.Time >= state.PendingEventCorner - EventTimeTolerance(state.Time)) {
        state.PendingEventCorner = std::numeric_limits<double>::infinity();
        state.LastEventProbeStart = -std::numeric_limits<double>::infinity();
    }
    const double next = state.Step
                      * std::clamp(LTE_SAFETY * std::pow(std::max(ratio, MIN_ERROR_RATIO), STEP_ERROR_EXPONENT),
                                   STEP_SHRINK_LIMIT,
                                   STEP_GROW_LIMIT);
    state.Step = std::clamp(next, MIN_STEP, max_step);
    const bool reaches_source_corner = plan.ReachesSourceOrDeviceCorner && state.NextCorner >= state.NextSourceCorner;
    if (reaches_source_corner || has_switched) {
        NoteDeviceCorners(compiled, state.Time, max_step);
    }
    state.NextCorner = FindNextCorner(compiled, state.Time);
    state.NextSourceCorner = FindNextSourceCorner(compiled, state.Time);
    if (plan.ReachesSourceOrDeviceCorner || has_switched) {
        ResetAfterDiscontinuity(state);
    }
}

/**
 * @brief   Accepts a step: hands it to the devices and the collector, moves the history on and chooses the next step.
 */
void AcceptStep(CompiledCircuit &compiled,
                const TransientConfig &settings,
                const ConvergenceOptions &options,
                StepState &state,
                TransientCollector &collector,
                std::vector<double> &x_new,
                const double ratio,
                const StepPlan &plan,
                const double max_step) {
    const bool has_switched = HasDeviceSwitched(compiled);
    const double end_time = plan.ReachesSourceOrDeviceCorner
                              ? state.NextCorner
                              : (plan.ReachesEventCorner ? state.PendingEventCorner : state.Time + state.Step);
    const EventSearchRequest request{.StartTime = state.Time,
                                     .EndTime = end_time,
                                     .PreviousStep = state.PreviousStep,
                                     .IsRestart = state.IsRestart,
                                     .Method = settings.Method,
                                     .Options = options,
                                     .StartX = state.Now};
    const bool pre_done = has_switched && TryInterpolatePreSwitchSegment(compiled, request, state, collector, x_new);
    AcceptDeviceStep(compiled, x_new);
    std::vector<double> currents_new = ReadCurrentValues(compiled, x_new);
    if (!pre_done) {
        AppendSegmentPoints(state, collector, x_new, currents_new, end_time, false);
    }
    if (plan.ReachesSourceOrDeviceCorner || has_switched) {
        collector.AppendCorner(end_time, x_new, currents_new);
    }
    AdvanceStepHistory(state, x_new, std::move(currents_new), end_time);
    UpdateStepAfterAccept(compiled, state, ratio, plan, has_switched, max_step);
}

StepState InitStepState(CompiledCircuit &compiled,
                        std::vector<double> x_start,
                        const double max_step,
                        const double stop_time,
                        TransientCollector &collector) {
    StepState state;
    state.CurrentsNow = ReadCurrentValues(compiled, x_start);
    state.CurrentsOld = state.CurrentsNow;
    state.CurrentsOlder = state.CurrentsNow;
    collector.Append(0.0, x_start, state.CurrentsNow);
    state.Step = std::min(max_step, stop_time);
    state.Old = x_start;
    state.Older = x_start;
    state.Now = std::move(x_start);
    NoteDeviceCorners(compiled, 0.0, max_step);
    state.NextCorner = FindNextCorner(compiled, state.Time);
    state.NextSourceCorner = FindNextSourceCorner(compiled, state.Time);
    return state;
}

bool AdvanceStepIteration(CompiledCircuit &compiled,
                          const TransientConfig &settings,
                          const double max_step,
                          const ConvergenceOptions &options,
                          StepState &state,
                          TransientCollector &collector,
                          std::vector<DiagnosticMessage> *messages,
                          std::optional<std::string> &failure) {
    const StepPlan plan = PlanStep(state, settings.StopTime);
    std::vector<double> x_new = state.Now;
    const NewtonOutcome outcome = SolveStep(compiled, state, settings.Method, options, x_new);
    if (!outcome.Converged) {
        failure = RetryAfterNonConvergence(compiled, state, outcome, messages);
        return false;
    }
    if (RetryForEvent(compiled, settings, options, state, x_new)) {
        return false;
    }
    if (!plan.ReachesEventCorner && RetryForMissedBreakpoint(compiled, state)) {
        return false;
    }
    const double ratio =
        EstimateTruncationRatio(compiled.DynamicNode,
                                {.StartTime = state.Time,
                                 .EndTime = state.Time + state.Step,
                                 .PreviousStep = state.PreviousStep,
                                 .OlderStep = state.OlderStep},
                                {.Older = state.Older, .Old = state.Old, .Start = state.Now, .End = x_new},
                                settings.Method,
                                options);
    if (IsRejectedByError(ratio, state.Step, max_step, HasDeviceSwitched(compiled))) {
        failure = RetryAfterRejection(compiled, state, ratio);
        return false;
    }
    AcceptStep(compiled, settings, options, state, collector, x_new, ratio, plan, max_step);
    return true;
}

SteppingOutcome RunSteppingLoop(CompiledCircuit &compiled,
                                const TransientConfig &settings,
                                const double max_step,
                                const ConvergenceOptions &options,
                                StepState &state,
                                TransientCollector &collector,
                                ChunkPublisher &publisher,
                                std::vector<DiagnosticMessage> *messages) {
    SteppingOutcome result;
    const double stop_limit = settings.StopTime - TRANSIENT_TIME_TOLERANCE * std::max(1.0, settings.StopTime);
    while (state.Time < stop_limit && !result.Failure) {
        if (AdvanceStepIteration(compiled, settings, max_step, options, state, collector, messages, result.Failure)
            && IsChunkDue(publisher, state.Time, collector.PointCount())
            && ServeChunk(compiled, publisher, collector.View(), state.Time, settings.StopTime, messages)) {
            result.IsStopped = true;
            break;
        }
    }
    return result;
}

} // namespace

/**
 * @brief   Computes the response of the circuit over time, with a step that adapts to the error of the integration.
 * @param[in,out] compiled                Compiled circuit with its matrix and devices.
 * @param[in]     settings                Stop time, output step, integration method and seed of the random sources.
 * @param[in]     has_initial_conditions  Whether the run starts from the initial conditions of the circuit instead of
 *                                        its operating point.
 * @param[in]     monitor                 Receives the progress and the points as they are solved, and may hold, change
 *                                        or stop the run.
 * @param[in]     options                 Numerical limits of the solves.
 * @param[out]    messages                Diagnostic messages collected during the analysis; may be null.
 * @param[in]     initial_op              Optional operating-point solution to seed `t = 0` when starting without
 *                                        initial conditions.
 * @return  The points on the output grid and at the corners of the sources, or an error description.
 */
std::expected<TransientResult, std::string> ComputeTransient(CompiledCircuit &compiled,
                                                             const TransientConfig &settings,
                                                             const bool has_initial_conditions,
                                                             const RunMonitor &monitor,
                                                             const ConvergenceOptions &options,
                                                             std::vector<DiagnosticMessage> *messages,
                                                             const std::vector<double> *initial_op) {
    ResetTransientDevices(compiled);
    const double output_step = settings.TimeStep > 0.0 ? settings.TimeStep : (settings.StopTime / 1000.0);
    const double configured_max = settings.MaxStep > 0.0 ? settings.MaxStep : output_step;
    const double max_step = std::min(configured_max, FindMaxDeviceStep(compiled, settings.StopTime));
    TransientCollector collector(compiled, output_step);
    SeedDeviceRandomness(compiled, settings.Seed);
    std::expected<std::vector<double>, std::string> x_start =
        SolveStart(compiled, has_initial_conditions, output_step, options, messages, initial_op);
    if (!x_start) {
        return std::unexpected(x_start.error());
    }
    AcceptDeviceStep(compiled, *x_start);
    StepState state = InitStepState(compiled, std::move(*x_start), max_step, settings.StopTime, collector);
    ChunkPublisher publisher = MakeChunkPublisher(monitor);
    const SteppingOutcome stepping =
        RunSteppingLoop(compiled, settings, max_step, options, state, collector, publisher, messages);
    const bool is_complete = !stepping.IsStopped && !stepping.Failure;
    if (is_complete) {
        collector.AppendFinalPointIfNeeded(settings.StopTime, state.Now, state.CurrentsNow);
    }
    TransientResult result = collector.Take();
    result.IsComplete = is_complete;
    PublishChunk(result, publisher, is_complete ? 1.0 : state.Time / settings.StopTime);
    if (stepping.Failure) {
        return std::unexpected(*stepping.Failure);
    }
    if (messages) {
        messages->push_back({std::format("nodalys: transient made {} output points", result.Times.size()), false});
    }
    return result;
}

} // namespace Nodalys
