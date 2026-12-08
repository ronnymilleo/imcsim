/**
 * @file    trace_statistics.h
 * @brief   Oscilloscope and Bode measurements of a trace over a span of its X axis.
 */

#ifndef IMCSIM_TRACE_STATISTICS_H
#define IMCSIM_TRACE_STATISTICS_H

#include <optional>
#include <span>
#include <vector>

namespace GUI {

/// ngspice reports an open path with a resistance around 1e20 ohm, which no readable suffix shows; it is drawn as an
/// open circuit instead.
inline constexpr double OPEN_RESISTANCE = 1e15;

/**
 * @struct  TraceSample
 * @brief   One `(X, Y)` sample of a clipped trace, with `X` in decades when sampled on a logarithmic axis.
 */
struct TraceSample {
    double X = 0.0;
    double Y = 0.0;
};

/**
 * @struct  TraceStatistics
 * @brief   What an oscilloscope measures on a trace: extremes, mean, RMS and frequency.
 * @details Mean and RMS are weighted by time, since ngspice spaces its samples unevenly.
 */
struct TraceStatistics {
    double Minimum = 0.0;
    double Maximum = 0.0;
    double PeakToPeak = 0.0;
    double Mean = 0.0;
    double RMS = 0.0;
    std::optional<double> Frequency; ///< No value when the trace does not repeat at least once within the span.
};

/**
 * @struct  SweepStatistics
 * @brief   What a DC sweep reads of a trace over a span of its swept axis: its extremes and its mean.
 * @details Unlike the oscilloscope measurements, the mean runs over the swept axis, since the sweep points are not
 *          time, and a DC sweep has no frequency to measure.
 */
struct SweepStatistics {
    double Minimum = 0.0;
    double Maximum = 0.0;
    double Mean = 0.0;
};

/**
 * @struct  BodeStatistics
 * @brief   What a Bode plot shows of a response: its peak, its -3 dB band and its unity gain point.
 */
struct BodeStatistics {
    double PeakGain = 0.0;
    double PeakFrequency = 0.0;
    /// Where the gain falls 3 dB below the peak, below it; no value when it does not within the span.
    std::optional<double> LowerCutoff;
    /// Where the gain falls 3 dB below the peak, above it; no value when it does not within the span.
    std::optional<double> UpperCutoff;
    std::optional<double> UnityGainFrequency; ///< Where the gain first falls through 0 dB.
    std::optional<double> PhaseMargin; ///< 180 degrees plus the phase at the unity-gain frequency, as for a loop gain.
};

bool IsNegligible(double value, double scale);
double InterpolateCrossing(TraceSample first, TraceSample second, double level);
std::vector<TraceSample>
ClipTraceSamples(std::span<const double> xs, std::span<const double> ys, double from, double to, bool logarithmic);
double InterpolateAt(std::span<const double> xs, std::span<const double> ys, double x, bool logarithmic);
[[nodiscard]] std::optional<SweepStatistics>
ComputeSweepStatistics(std::span<const double> xs, std::span<const double> ys, double from, double to);
[[nodiscard]] std::optional<double>
ComputeSlope(std::span<const double> xs, std::span<const double> ys, double from, double to);
[[nodiscard]] std::optional<double> ResistanceFromConductance(double conductance);
[[nodiscard]] std::optional<TraceStatistics>
ComputeTraceStatistics(std::span<const double> xs, std::span<const double> ys, double from, double to);
[[nodiscard]] std::optional<BodeStatistics> ComputeBodeStatistics(std::span<const double> frequencies,
                                                                  std::span<const double> magnitudes,
                                                                  std::span<const double> phases,
                                                                  double from,
                                                                  double to);

} // namespace GUI

#endif // IMCSIM_TRACE_STATISTICS_H
