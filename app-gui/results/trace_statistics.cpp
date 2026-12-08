/**
 * @file    trace_statistics.cpp
 * @brief   Oscilloscope and Bode measurements of a trace over a span of its X axis.
 */

#include "results/trace_statistics.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>
#include <vector>

namespace GUI {

namespace {

/// Fraction of the peak-to-peak value the trace must swing back below its mean before another rising crossing
/// counts, as the trigger hysteresis of an oscilloscope, so noise around the mean adds no cycles.
constexpr double FREQUENCY_HYSTERESIS = 0.1;
constexpr double CUTOFF_DROP = 3.0;
/// Values this small next to the size of their trace are floating point residue, such as 1e-46 W for a zero.
constexpr double NEGLIGIBLE_FRACTION = 1e-9;

/**
 * @struct  SampleSpan
 * @brief   A span of the X axis of the samples, with From below To; in decades for a logarithmic trace.
 */
struct SampleSpan {
    double From = 0.0;
    double To = 0.0;
};

double Lerp(const TraceSample first, const TraceSample second, const double x) {
    if (second.X == first.X) {
        return first.Y;
    }
    return first.Y + (second.Y - first.Y) * (x - first.X) / (second.X - first.X);
}

/**
 * @brief   Rising crossings of the mean, one per cycle, averaged over every whole cycle in the span.
 */
std::optional<double> MeasureFrequency(const std::vector<TraceSample> &samples, const TraceStatistics &statistics) {
    if (statistics.PeakToPeak <= 0.0) {
        return std::nullopt;
    }
    const double level = statistics.Mean;
    const double rearm_level = level - FREQUENCY_HYSTERESIS * statistics.PeakToPeak;
    bool is_armed = false;
    std::optional<double> first_crossing;
    double last_crossing = 0.0;
    int cycles = 0;
    for (std::size_t index = 1; index < samples.size(); ++index) {
        const TraceSample previous = samples[index - 1];
        const TraceSample current = samples[index];
        if (previous.Y <= rearm_level) {
            is_armed = true;
        }
        if (is_armed && previous.Y < level && current.Y >= level) {
            const double crossing = InterpolateCrossing(previous, current, level);
            if (first_crossing) {
                ++cycles;
            } else {
                first_crossing = crossing;
            }
            last_crossing = crossing;
            is_armed = false;
        }
    }
    if (!first_crossing || cycles == 0 || last_crossing <= *first_crossing) {
        return std::nullopt;
    }
    return static_cast<double>(cycles) / (last_crossing - *first_crossing);
}

/**
 * @brief   First X, walking from start in steps of direction, where the trace falls through level; samples are in
 *          decades, so the result is converted back to a frequency.
 */
std::optional<double> FindFallingFrequency(const std::vector<TraceSample> &samples,
                                           const std::size_t start,
                                           const int direction,
                                           const double level) {
    for (std::size_t index = start; index < samples.size();) {
        const std::size_t next = index + static_cast<std::size_t>(direction);
        if (next >= samples.size()) {
            break;
        }
        if (samples[index].Y > level && samples[next].Y <= level) {
            return std::pow(10.0, InterpolateCrossing(samples[index], samples[next], level));
        }
        index = next;
    }
    return std::nullopt;
}

/**
 * @brief   The samples of a trace in rising X, with X in decades for a logarithmic trace.
 */
std::vector<TraceSample>
ToRisingSamples(const std::span<const double> xs, const std::span<const double> ys, const bool logarithmic) {
    std::vector<TraceSample> samples;
    const std::size_t count = std::min(xs.size(), ys.size());
    for (std::size_t index = 0; index < count; ++index) {
        samples.push_back({logarithmic ? std::log10(xs[index]) : xs[index], ys[index]});
    }
    if (!samples.empty() && samples.front().X > samples.back().X) {
        std::reverse(samples.begin(), samples.end());
    }
    return samples;
}

/**
 * @brief   Orders the ends of a span and keeps it within the samples.
 * @param[in] span         Ends of the span in either order, on the X axis of the trace.
 * @param[in] samples      Rising samples, with X in decades for a logarithmic trace.
 * @param[in] logarithmic  Converts the ends of the span to decades.
 * @return  The span the samples cover, or none when it holds no length of the trace.
 */
std::optional<SampleSpan> ClampSpan(SampleSpan span, const std::vector<TraceSample> &samples, const bool logarithmic) {
    if (samples.empty()) {
        return std::nullopt;
    }
    if (logarithmic) {
        span = {.From = std::log10(span.From), .To = std::log10(span.To)};
    }
    if (span.From > span.To) {
        std::swap(span.From, span.To);
    }
    span.From = std::max(span.From, samples.front().X);
    span.To = std::min(span.To, samples.back().X);
    if (!(span.From < span.To)) {
        return std::nullopt;
    }
    return span;
}

/**
 * @brief   The samples within a span, with samples interpolated at both ends so measurements cover it exactly.
 */
std::vector<TraceSample> ClipToSpan(const std::vector<TraceSample> &samples, const SampleSpan span) {
    std::vector<TraceSample> clipped;
    for (std::size_t index = 0; index < samples.size(); ++index) {
        const TraceSample sample = samples[index];
        if (index > 0 && samples[index - 1].X < span.From && sample.X > span.From) {
            clipped.push_back({span.From, Lerp(samples[index - 1], sample, span.From)});
        }
        if (sample.X >= span.From && sample.X <= span.To) {
            clipped.push_back(sample);
        }
        if (index > 0 && samples[index - 1].X < span.To && sample.X > span.To) {
            clipped.push_back({span.To, Lerp(samples[index - 1], sample, span.To)});
        }
    }
    return clipped;
}

} // namespace

/**
 * @brief   Tells floating point residue apart from real values, such as 1.778e-46 W where the power is zero.
 * @param[in] value  Value to show.
 * @param[in] scale  Size of the trace the value belongs to, such as its largest magnitude.
 * @return  True when the value is nonzero but negligible next to the scale, so it reads as about zero.
 */
bool IsNegligible(const double value, const double scale) {
    return value != 0.0 && std::abs(value) < NEGLIGIBLE_FRACTION * std::abs(scale);
}

/**
 * @brief   Interpolates the X coordinate where the straight segment from `first` to `second` crosses `level`.
 * @param[in] first   Start sample of the segment.
 * @param[in] second  End sample of the segment.
 * @param[in] level   Target Y value between `first.Y` and `second.Y`.
 * @return  Interpolated X coordinate, or `first.X` when both samples share the same Y value.
 */
double InterpolateCrossing(const TraceSample first, const TraceSample second, const double level) {
    if (second.Y == first.Y) {
        return first.X;
    }
    return first.X + (second.X - first.X) * (level - first.Y) / (second.Y - first.Y);
}

/**
 * @brief   Extracts the trace between `from` and `to`, interpolating samples at both boundaries so measurements cover
 *          the exact span.
 * @param[in] xs           Monotonic X values (ascending or descending).
 * @param[in] ys           Y values at `xs`.
 * @param[in] from         One end of the span.
 * @param[in] to           The other end of the span.
 * @param[in] logarithmic  True to store `log10(X)` in each sample so interpolation runs in decades.
 * @return  Rising samples covering `[from, to]`, or empty when the span holds no length of the trace.
 */
std::vector<TraceSample> ClipTraceSamples(const std::span<const double> xs,
                                          const std::span<const double> ys,
                                          const double from,
                                          const double to,
                                          const bool logarithmic) {
    const std::vector<TraceSample> samples = ToRisingSamples(xs, ys, logarithmic);
    const std::optional<SampleSpan> span = ClampSpan({.From = from, .To = to}, samples, logarithmic);
    if (!span) {
        return {};
    }
    return ClipToSpan(samples, *span);
}

/**
 * @brief   Reads a trace at any X, between its samples, as a cursor does.
 * @param[in] xs           X values of the samples, rising or falling, as a DC sweep may.
 * @param[in] ys           Y values of the samples.
 * @param[in] x            Where to read.
 * @param[in] logarithmic  Interpolates in decades, as a logarithmic axis draws the trace; X values must then be
 *                         positive.
 * @return  The interpolated value; the first or last sample outside the trace, and 0 for an empty trace.
 */
double InterpolateAt(const std::span<const double> xs,
                     const std::span<const double> ys,
                     const double x,
                     const bool logarithmic) {
    const std::size_t count = std::min(xs.size(), ys.size());
    if (count == 0) {
        return 0.0;
    }
    const bool ascending = count < 2 || xs[0] <= xs[count - 1];
    const auto reaches_start = [ascending](const double value, const double first) {
        return ascending ? value <= first : value >= first;
    };
    const auto reaches_end = [ascending](const double value, const double last) {
        return ascending ? value >= last : value <= last;
    };
    if (reaches_start(x, xs[0])) {
        return ys[0];
    }
    if (reaches_end(x, xs[count - 1])) {
        return ys[count - 1];
    }
    const auto begin = xs.begin();
    const auto end = begin + static_cast<std::ptrdiff_t>(count);
    // upper_bound finds the sample past x, whichever way the X values run: on a falling axis the first sample below it
    const auto upper =
        ascending ? std::upper_bound(begin, end, x) : std::upper_bound(begin, end, x, std::greater<double>{});
    const auto index = static_cast<std::size_t>(upper - begin);
    const auto position = [logarithmic](const double value) { return logarithmic ? std::log10(value) : value; };
    return Lerp({position(xs[index - 1]), ys[index - 1]}, {position(xs[index]), ys[index]}, position(x));
}

/**
 * @brief   Measures a trace between two swept values, as the DC sweep panel reads a range of its plot.
 * @param[in] xs    X values of the samples, rising or falling, such as the swept values of a DC sweep.
 * @param[in] ys    Y values of the samples.
 * @param[in] from  One end of the span; the ends may come in any order and are clipped to the trace.
 * @param[in] to    The other end.
 * @return  The extremes and the mean over the span, or no value when it holds no length of the trace.
 * @note    The mean is the integral of the trace over the swept axis divided by the span, so a straight line gives
 *          the average of its ends; it is not weighted by time the way the oscilloscope mean of a transient is.
 */
std::optional<SweepStatistics> ComputeSweepStatistics(const std::span<const double> xs,
                                                      const std::span<const double> ys,
                                                      const double from,
                                                      const double to) {
    const std::vector<TraceSample> samples = ClipTraceSamples(xs, ys, from, to, false);
    if (samples.size() < 2) {
        return std::nullopt;
    }
    SweepStatistics statistics;
    const auto [lowest, highest] = std::ranges::minmax(samples, {}, &TraceSample::Y);
    statistics.Minimum = lowest.Y;
    statistics.Maximum = highest.Y;
    // Exact integrals of the straight segments between samples
    double area = 0.0;
    for (std::size_t index = 1; index < samples.size(); ++index) {
        const TraceSample first = samples[index - 1];
        const TraceSample second = samples[index];
        area += (first.Y + second.Y) / 2.0 * (second.X - first.X);
    }
    statistics.Mean = area / (samples.back().X - samples.front().X);
    return statistics;
}

/**
 * @brief   Reads the slope of a trace between two swept values, in the unit of the trace over that of the sweep.
 * @param[in] xs    X values of the samples, rising or falling, such as the swept values of a DC sweep.
 * @param[in] ys    Y values of the samples.
 * @param[in] from  One end of the span; the ends may come in any order.
 * @param[in] to    The other end.
 * @return  The change of the trace over the change of the sweep, or no value when the trace holds fewer than two
 *          samples or the span has no length within it.
 * @note    An end beyond the trace clamps to its nearest sample, so a cursor outside the sweep still gives the slope
 *          up to the edge.
 */
std::optional<double>
ComputeSlope(const std::span<const double> xs, const std::span<const double> ys, const double from, const double to) {
    const std::size_t count = std::min(xs.size(), ys.size());
    if (count < 2) {
        return std::nullopt;
    }
    const double lowest = std::min(xs.front(), xs.back());
    const double highest = std::max(xs.front(), xs.back());
    const double start = std::clamp(from, lowest, highest);
    const double end = std::clamp(to, lowest, highest);
    if (start == end) {
        return std::nullopt;
    }
    const double rise = InterpolateAt(xs, ys, end, false) - InterpolateAt(xs, ys, start, false);
    return rise / (end - start);
}

/**
 * @brief   Turns a conductance, such as the slope of a current over a swept voltage, into a resistance.
 * @param[in] conductance  Slope in amperes per volt.
 * @return  The resistance in ohms, or no value when the conductance is zero (an open path, whose resistance would
 *          be infinite) or the resistance overflows.
 */
std::optional<double> ResistanceFromConductance(const double conductance) {
    if (conductance == 0.0 || !std::isfinite(conductance)) {
        return std::nullopt;
    }
    const double resistance = 1.0 / conductance;
    return std::isfinite(resistance) ? std::optional(resistance) : std::nullopt;
}

/**
 * @brief   Measures a trace between two X values, as an oscilloscope measures what is on screen.
 * @param[in] xs    X values of the samples, rising, such as the times of a transient.
 * @param[in] ys    Y values of the samples.
 * @param[in] from  One end of the span; the ends may come in any order and are clipped to the trace.
 * @param[in] to    The other end.
 * @return  The statistics, or no value when the span holds no length of the trace.
 * @note    The frequency counts the rising crossings of the mean, so it suits periodic signals; a trace that
 *          swings once, such as a charging capacitor, has none.
 */
std::optional<TraceStatistics> ComputeTraceStatistics(const std::span<const double> xs,
                                                      const std::span<const double> ys,
                                                      const double from,
                                                      const double to) {
    const std::vector<TraceSample> samples = ClipTraceSamples(xs, ys, from, to, false);
    if (samples.size() < 2) {
        return std::nullopt;
    }
    TraceStatistics statistics;
    const auto [lowest, highest] = std::ranges::minmax(samples, {}, &TraceSample::Y);
    statistics.Minimum = lowest.Y;
    statistics.Maximum = highest.Y;
    statistics.PeakToPeak = highest.Y - lowest.Y;

    // Exact integrals of the straight segments between samples
    double area = 0.0;
    double square_area = 0.0;
    for (std::size_t index = 1; index < samples.size(); ++index) {
        const TraceSample first = samples[index - 1];
        const TraceSample second = samples[index];
        const double width = second.X - first.X;
        area += (first.Y + second.Y) / 2.0 * width;
        square_area += (first.Y * first.Y + first.Y * second.Y + second.Y * second.Y) / 3.0 * width;
    }
    const double duration = samples.back().X - samples.front().X;
    statistics.Mean = area / duration;
    statistics.RMS = std::sqrt(std::max(square_area / duration, 0.0));
    statistics.Frequency = MeasureFrequency(samples, statistics);
    return statistics;
}

/**
 * @brief   Measures a frequency response between two frequencies.
 * @param[in] frequencies  Frequencies of the samples, rising and positive.
 * @param[in] magnitudes   Gain at each frequency, in dB; samples that are not finite are skipped.
 * @param[in] phases       Phase at each frequency, in degrees between -180 and 180.
 * @param[in] from         One end of the span; the ends may come in any order and are clipped to the sweep.
 * @param[in] to           The other end.
 * @return  The statistics, or no value when the span holds no length of the sweep.
 * @note    Crossings are interpolated in decades, as the plot draws them. The phase margin assumes the response
 *          is a loop gain; for a filter or an amplifier it is only the phase at 0 dB, shifted by 180 degrees.
 */
std::optional<BodeStatistics> ComputeBodeStatistics(const std::span<const double> frequencies,
                                                    const std::span<const double> magnitudes,
                                                    const std::span<const double> phases,
                                                    const double from,
                                                    const double to) {
    std::vector<TraceSample> samples = ClipTraceSamples(frequencies, magnitudes, from, to, true);
    // A math channel has no magnitude where it divides by zero, such as integ() at 0 Hz; the peak and the crossings
    // are read on the samples around it
    std::erase_if(samples, [](const TraceSample &sample) { return !std::isfinite(sample.Y); });
    if (samples.size() < 2) {
        return std::nullopt;
    }
    BodeStatistics statistics;
    const auto peak = std::ranges::max_element(samples, {}, &TraceSample::Y);
    const auto peak_index = static_cast<std::size_t>(peak - samples.begin());
    statistics.PeakGain = peak->Y;
    statistics.PeakFrequency = std::pow(10.0, peak->X);
    statistics.UpperCutoff = FindFallingFrequency(samples, peak_index, 1, peak->Y - CUTOFF_DROP);
    statistics.LowerCutoff = FindFallingFrequency(samples, peak_index, -1, peak->Y - CUTOFF_DROP);
    statistics.UnityGainFrequency = FindFallingFrequency(samples, 0, 1, 0.0);
    if (statistics.UnityGainFrequency) {
        statistics.PhaseMargin = 180.0 + InterpolateAt(frequencies, phases, *statistics.UnityGainFrequency, true);
    }
    return statistics;
}

} // namespace GUI
