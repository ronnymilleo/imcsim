/**
 * @file    trace_events.h
 * @brief   Time-domain event and two-trace measurements on sampled waveforms.
 */

#ifndef IMCSIM_TRACE_EVENTS_H
#define IMCSIM_TRACE_EVENTS_H

#include <optional>
#include <span>

namespace GUI {

/**
 * @struct  TransientEvents
 * @brief   Event-based oscilloscope readings of a transient waveform over a time span.
 */
struct TransientEvents {
    std::optional<double> DutyCycle;    ///< Percentage of whole cycles spent above the 50% midpoint.
    std::optional<double> RiseTime;     ///< First 10% to 90% rising transition duration, in seconds.
    std::optional<double> FallTime;     ///< First 90% to 10% falling transition duration, in seconds.
    std::optional<double> SlewRate;     ///< Fastest 10% to 90% transition rate, in trace units per second.
    std::optional<double> Overshoot;    ///< Peak excursion past the settled step level, in percent of the step.
    std::optional<double> SettlingTime; ///< Time from span start until the step stays within 2% of its final value.
    std::optional<double> CrossingTime; ///< Time of the first 50% midpoint crossing in the span, in seconds.
};

[[nodiscard]] std::optional<TransientEvents>
ComputeTransientEvents(std::span<const double> times, std::span<const double> values, double from, double to);
[[nodiscard]] std::optional<double> ComputePropagationDelay(std::span<const double> times,
                                                            std::span<const double> reference,
                                                            std::span<const double> target,
                                                            double from,
                                                            double to);
[[nodiscard]] std::optional<double> ComputeTraceRatio(std::span<const double> xs,
                                                      std::span<const double> reference,
                                                      std::span<const double> target,
                                                      double from,
                                                      double to);

} // namespace GUI

#endif // IMCSIM_TRACE_EVENTS_H
