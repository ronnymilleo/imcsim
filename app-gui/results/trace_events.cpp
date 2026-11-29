/**
 * @file    trace_events.cpp
 * @brief   Time-domain event and two-trace measurements on sampled waveforms.
 */

#include "results/trace_events.h"

#include "results/trace_statistics.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace GUI {

namespace {

constexpr double LOW_EDGE_FRACTION = 0.1;
constexpr double MID_FRACTION = 0.5;
constexpr double HIGH_EDGE_FRACTION = 0.9;
constexpr double HYSTERESIS_FRACTION = 0.1;
constexpr double TAIL_FRACTION = 0.1;
constexpr double TAIL_STEADY_BAND = 0.05;
constexpr double SETTLING_BAND = 0.02;
constexpr double MIN_STEP_SHARE = 0.2;
constexpr double FULL_STEP_SHARE = 0.5;
constexpr double PERCENT_SCALE = 100.0;

struct StepLevels {
    double Initial = 0.0;
    double Final = 0.0;
    double Step = 0.0;
};

struct MidpointCrossing {
    double Time = 0.0;
    bool IsRising = true;
};

/**
 * @struct  ReferenceLevels
 * @brief   The levels the 10%, 50% and 90% points of a trace are measured between.
 */
struct ReferenceLevels {
    double Low = 0.0;
    double High = 0.0;
};

/**
 * @brief   Detects whether the waveform transitions from an initial level to a steady final tail within the span.
 */
std::optional<StepLevels>
FindSettledStep(const std::vector<TraceSample> &samples, const double min_y, const double max_y) {
    const double swing = max_y - min_y;
    const double duration = samples.back().X - samples.front().X;
    if (swing <= 0.0 || duration <= 0.0) {
        return std::nullopt;
    }
    const double tail_start = samples.back().X - TAIL_FRACTION * duration;
    double area = 0.0;
    double tail_span = 0.0;
    double tail_min = samples.back().Y;
    double tail_max = samples.back().Y;
    for (std::size_t index = 1; index < samples.size(); ++index) {
        const TraceSample first = samples[index - 1];
        const TraceSample second = samples[index];
        if (second.X <= tail_start) {
            continue;
        }
        const double x0 = std::max(first.X, tail_start);
        const double y0 =
            first.X >= tail_start ? first.Y : first.Y + (second.Y - first.Y) * (x0 - first.X) / (second.X - first.X);
        area += 0.5 * (y0 + second.Y) * (second.X - x0);
        tail_span += second.X - x0;
        tail_min = std::min({tail_min, y0, second.Y});
        tail_max = std::max({tail_max, y0, second.Y});
    }
    const double mean_tail = tail_span > 0.0 ? area / tail_span : samples.back().Y;
    const double final_y = samples.back().Y;
    const double step = final_y - samples.front().Y;
    if (std::abs(step) < MIN_STEP_SHARE * swing) {
        return std::nullopt;
    }
    // A periodic wave keeps swinging through the tail instead of resting near a final level
    if (tail_max - tail_min > 2.0 * TAIL_STEADY_BAND * std::abs(step)
        || std::abs(mean_tail - final_y) > TAIL_STEADY_BAND * std::abs(step)) {
        return std::nullopt;
    }
    return StepLevels{.Initial = samples.front().Y, .Final = final_y, .Step = step};
}

/**
 * @brief   Finds all 50% midpoint crossings in the span, armed by hysteresis against small noise around the midpoint.
 */
std::vector<MidpointCrossing>
FindMidpointCrossings(const std::vector<TraceSample> &samples, const double midpoint, const double swing) {
    std::vector<MidpointCrossing> crossings;
    const double band = HYSTERESIS_FRACTION * swing;
    bool can_rise = samples.front().Y <= midpoint - band || samples.front().Y < midpoint;
    bool can_fall = samples.front().Y >= midpoint + band || samples.front().Y > midpoint;
    for (std::size_t index = 1; index < samples.size(); ++index) {
        const TraceSample previous = samples[index - 1];
        const TraceSample current = samples[index];
        if (previous.Y <= midpoint - band) {
            can_rise = true;
        }
        if (previous.Y >= midpoint + band) {
            can_fall = true;
        }
        if (can_rise && previous.Y < midpoint && current.Y >= midpoint) {
            crossings.push_back({.Time = InterpolateCrossing(previous, current, midpoint), .IsRising = true});
            can_rise = false;
            if (current.Y >= midpoint + band) {
                can_fall = true;
            }
        } else if (can_fall && previous.Y > midpoint && current.Y <= midpoint) {
            crossings.push_back({.Time = InterpolateCrossing(previous, current, midpoint), .IsRising = false});
            can_fall = false;
            if (current.Y <= midpoint - band) {
                can_rise = true;
            }
        }
    }
    return crossings;
}

/**
 * @brief   Integrates the time spent above `midpoint` between the first and last rising crossings.
 */
std::optional<double> MeasureDutyCycle(const std::span<const double> times,
                                       const std::span<const double> values,
                                       const std::vector<MidpointCrossing> &crossings,
                                       const double midpoint) {
    std::optional<double> first_rising;
    double last_rising = 0.0;
    int rising_count = 0;
    for (const MidpointCrossing &crossing : crossings) {
        if (!crossing.IsRising) {
            continue;
        }
        if (!first_rising) {
            first_rising = crossing.Time;
        }
        last_rising = crossing.Time;
        ++rising_count;
    }
    if (!first_rising || rising_count < 2 || last_rising <= *first_rising) {
        return std::nullopt;
    }
    const std::vector<TraceSample> window = ClipTraceSamples(times, values, *first_rising, last_rising, false);
    double high_time = 0.0;
    for (std::size_t index = 1; index < window.size(); ++index) {
        const TraceSample first = window[index - 1];
        const TraceSample second = window[index];
        if (first.Y >= midpoint && second.Y >= midpoint) {
            high_time += second.X - first.X;
        } else if (first.Y < midpoint && second.Y > midpoint) {
            high_time += second.X - InterpolateCrossing(first, second, midpoint);
        } else if (first.Y > midpoint && second.Y < midpoint) {
            high_time += InterpolateCrossing(first, second, midpoint) - first.X;
        }
    }
    return std::clamp(high_time / (last_rising - *first_rising) * PERCENT_SCALE, 0.0, PERCENT_SCALE);
}

/**
 * @brief   Measures the first clean 10% to 90% rising transition duration.
 */
std::optional<double>
MeasureRiseTime(const std::vector<TraceSample> &samples, const double low_level, const double high_level) {
    std::optional<double> start_time;
    for (std::size_t index = 1; index < samples.size(); ++index) {
        const TraceSample previous = samples[index - 1];
        const TraceSample current = samples[index];
        if (previous.Y > low_level && current.Y <= low_level) {
            start_time.reset();
        }
        if (previous.Y <= low_level && current.Y > low_level) {
            start_time = InterpolateCrossing(previous, current, low_level);
        }
        if (start_time && previous.Y < high_level && current.Y >= high_level) {
            const double end_time = InterpolateCrossing(previous, current, high_level);
            if (end_time > *start_time) {
                return end_time - *start_time;
            }
        }
    }
    return std::nullopt;
}

/**
 * @brief   Measures the first clean 90% to 10% falling transition duration.
 */
std::optional<double>
MeasureFallTime(const std::vector<TraceSample> &samples, const double low_level, const double high_level) {
    std::optional<double> start_time;
    for (std::size_t index = 1; index < samples.size(); ++index) {
        const TraceSample previous = samples[index - 1];
        const TraceSample current = samples[index];
        if (previous.Y < high_level && current.Y >= high_level) {
            start_time.reset();
        }
        if (previous.Y >= high_level && current.Y < high_level) {
            start_time = InterpolateCrossing(previous, current, high_level);
        }
        if (start_time && previous.Y > low_level && current.Y <= low_level) {
            const double end_time = InterpolateCrossing(previous, current, low_level);
            if (end_time > *start_time) {
                return end_time - *start_time;
            }
        }
    }
    return std::nullopt;
}

/**
 * @brief   Finds the elapsed time from the start of the span until the step enters and stays within 2% of its final
 *          value.
 */
std::optional<double> MeasureSettlingTime(const std::vector<TraceSample> &samples, const StepLevels &step) {
    const double band = SETTLING_BAND * std::abs(step.Step);
    if (std::abs(samples.back().Y - step.Final) > band) {
        return std::nullopt;
    }
    for (std::size_t index = samples.size() - 1; index > 0; --index) {
        const TraceSample previous = samples[index - 1];
        const TraceSample current = samples[index];
        if (std::abs(previous.Y - step.Final) > band) {
            const double boundary = previous.Y > step.Final ? step.Final + band : step.Final - band;
            return std::max(0.0, InterpolateCrossing(previous, current, boundary) - samples.front().X);
        }
    }
    return 0.0;
}

/**
 * @brief   Picks the levels a trace is measured between: those of a settled step when it makes most of the swing, so a
 *          small overshoot does not move the 50% point, else the extremes of the trace.
 * @param[in] step   The settled step of the trace, or none.
 * @param[in] min_y  Lowest value of the trace.
 * @param[in] max_y  Highest value of the trace.
 */
ReferenceLevels FindReferenceLevels(const std::optional<StepLevels> &step, const double min_y, const double max_y) {
    if (step && std::abs(step->Step) >= FULL_STEP_SHARE * (max_y - min_y)) {
        return {.Low = std::min(step->Initial, step->Final), .High = std::max(step->Initial, step->Final)};
    }
    return {.Low = min_y, .High = max_y};
}

/**
 * @brief   Finds the 50% crossings of a trace, between its reference levels.
 * @return  The crossings in time order; none for fewer than two samples or a flat or negligible swing.
 */
std::vector<MidpointCrossing> FindTraceCrossings(const std::vector<TraceSample> &samples) {
    if (samples.size() < 2) {
        return {};
    }
    const auto [lowest, highest] = std::ranges::minmax(samples, {}, &TraceSample::Y);
    const double swing = highest.Y - lowest.Y;
    const double scale = std::max(std::abs(lowest.Y), std::abs(highest.Y));
    if (swing <= 0.0 || IsNegligible(swing, scale)) {
        return {};
    }
    const ReferenceLevels levels =
        FindReferenceLevels(FindSettledStep(samples, lowest.Y, highest.Y), lowest.Y, highest.Y);
    return FindMidpointCrossings(samples, 0.5 * (levels.Low + levels.High), swing);
}

/**
 * @brief   Times the first target crossing that follows the first reference crossing in the same direction.
 * @param[in] reference  Crossings of the reference trace, at least one.
 * @param[in] target     Crossings of the target trace, at least one.
 * @return  The delay in seconds, or none when no target crossing matches.
 */
std::optional<double> MatchCrossingDelay(const std::vector<MidpointCrossing> &reference,
                                         const std::vector<MidpointCrossing> &target) {
    const MidpointCrossing first_reference = reference.front();
    for (const MidpointCrossing &crossing : target) {
        if (crossing.IsRising == first_reference.IsRising && crossing.Time >= first_reference.Time) {
            return crossing.Time - first_reference.Time;
        }
    }
    // Single-edge inverting stages (such as a NOT gate on a step input) cross 50% once in the opposite direction
    if (reference.size() == 1 && target.size() == 1) {
        return target.front().Time - first_reference.Time;
    }
    return std::nullopt;
}

} // namespace

/**
 * @brief   Measures time-domain events (duty cycle, rise/fall time, slew rate, overshoot, settling time and first 50%
 *          crossing) on a waveform over `[from, to]`.
 * @param[in] times   Monotonic time points of the transient.
 * @param[in] values  Sampled trace values at `times`.
 * @param[in] from    One end of the measured time span.
 * @param[in] to      The other end of the measured time span.
 * @return  Event readings for the span, or `std::nullopt` when fewer than two samples lie inside `[from, to]`.
 */
std::optional<TransientEvents> ComputeTransientEvents(const std::span<const double> times,
                                                      const std::span<const double> values,
                                                      const double from,
                                                      const double to) {
    const std::vector<TraceSample> samples = ClipTraceSamples(times, values, from, to, false);
    if (samples.size() < 2) {
        return std::nullopt;
    }
    const auto [lowest, highest] = std::ranges::minmax(samples, {}, &TraceSample::Y);
    const double min_y = lowest.Y;
    const double max_y = highest.Y;
    const double swing = max_y - min_y;
    const double scale = std::max(std::abs(min_y), std::abs(max_y));
    TransientEvents events;
    if (swing <= 0.0 || IsNegligible(swing, scale)) {
        return events;
    }

    const std::optional<StepLevels> step = FindSettledStep(samples, min_y, max_y);
    const ReferenceLevels levels = FindReferenceLevels(step, min_y, max_y);
    const double excursion = levels.High - levels.Low;
    const double low_edge = levels.Low + LOW_EDGE_FRACTION * excursion;
    const double midpoint = levels.Low + MID_FRACTION * excursion;
    const double high_edge = levels.Low + HIGH_EDGE_FRACTION * excursion;

    const std::vector<MidpointCrossing> crossings = FindMidpointCrossings(samples, midpoint, excursion);
    if (!crossings.empty()) {
        events.CrossingTime = crossings.front().Time;
    }
    events.DutyCycle = MeasureDutyCycle(times, values, crossings, midpoint);
    events.RiseTime = MeasureRiseTime(samples, low_edge, high_edge);
    events.FallTime = MeasureFallTime(samples, low_edge, high_edge);

    const double edge_span = high_edge - low_edge;
    if (events.RiseTime && events.FallTime) {
        events.SlewRate = edge_span / std::min(*events.RiseTime, *events.FallTime);
    } else if (events.RiseTime) {
        events.SlewRate = edge_span / *events.RiseTime;
    } else if (events.FallTime) {
        events.SlewRate = edge_span / *events.FallTime;
    }

    if (step && !events.DutyCycle) {
        const double beyond = step->Step > 0.0 ? max_y - step->Final : step->Final - min_y;
        events.Overshoot = std::max(0.0, beyond / std::abs(step->Step) * PERCENT_SCALE);
        events.SettlingTime = MeasureSettlingTime(samples, *step);
    }
    return events;
}

/**
 * @brief   Measures propagation delay from `reference` to `target` at each trace's 50% excursion midpoint over
 *          `[from, to]`.
 * @param[in] times      Shared time points of both traces.
 * @param[in] reference  Reference input waveform.
 * @param[in] target     Target output waveform.
 * @param[in] from       One end of the measured span.
 * @param[in] to         The other end of the measured span.
 * @return  Delay `t_target - t_reference` in seconds, matching edge polarity for multi-edge signals and allowing
 *          inverting single-step transitions, or `std::nullopt` when either trace has no clean 50% crossing.
 */
std::optional<double> ComputePropagationDelay(const std::span<const double> times,
                                              const std::span<const double> reference,
                                              const std::span<const double> target,
                                              const double from,
                                              const double to) {
    const std::vector<MidpointCrossing> reference_crossings =
        FindTraceCrossings(ClipTraceSamples(times, reference, from, to, false));
    const std::vector<MidpointCrossing> target_crossings =
        FindTraceCrossings(ClipTraceSamples(times, target, from, to, false));
    if (reference_crossings.empty() || target_crossings.empty()) {
        return std::nullopt;
    }
    return MatchCrossingDelay(reference_crossings, target_crossings);
}

/**
 * @brief   Computes the swing ratio `Pk-Pk(target) / Pk-Pk(reference)` over `[from, to]`, falling back to the DC mean
 *          ratio when both waveforms are flat DC levels.
 * @param[in] xs         Shared X axis values.
 * @param[in] reference  Reference waveform.
 * @param[in] target     Target waveform.
 * @param[in] from       One end of the measured span.
 * @param[in] to         The other end of the measured span.
 * @return  Ratio of target to reference, or `std::nullopt` when the reference has zero swing and zero mean.
 */
std::optional<double> ComputeTraceRatio(const std::span<const double> xs,
                                        const std::span<const double> reference,
                                        const std::span<const double> target,
                                        const double from,
                                        const double to) {
    const std::optional<TraceStatistics> ref_stats = ComputeTraceStatistics(xs, reference, from, to);
    const std::optional<TraceStatistics> target_stats = ComputeTraceStatistics(xs, target, from, to);
    if (!ref_stats || !target_stats) {
        return std::nullopt;
    }
    const double ref_scale = std::max(std::abs(ref_stats->Minimum), std::abs(ref_stats->Maximum));
    const double target_scale = std::max(std::abs(target_stats->Minimum), std::abs(target_stats->Maximum));
    if (ref_stats->PeakToPeak > 0.0 && !IsNegligible(ref_stats->PeakToPeak, ref_scale)
        && !IsNegligible(target_stats->PeakToPeak, target_scale)) {
        return target_stats->PeakToPeak / ref_stats->PeakToPeak;
    }
    if (ref_stats->Mean != 0.0 && !IsNegligible(ref_stats->Mean, ref_scale)) {
        return target_stats->Mean / ref_stats->Mean;
    }
    return std::nullopt;
}

} // namespace GUI
