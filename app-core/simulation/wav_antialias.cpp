/**
 * @file    wav_antialias.cpp
 * @brief   Continuous prefilter and FIR decimation for anti-aliased transient-to-WAV resampling.
 */

#include "simulation/wav_antialias.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

namespace Core {

namespace {

constexpr double SINC_ZERO_THRESHOLD = 1e-12;
constexpr double BLACKMAN_HARRIS_A0 = 0.35875;
constexpr double BLACKMAN_HARRIS_A1 = 0.48829;
constexpr double BLACKMAN_HARRIS_A2 = 0.14128;
constexpr double BLACKMAN_HARRIS_A3 = 0.01168;

constexpr std::array<double, 4> GAUSS_POINTS = {0.06943184420297371,
                                                0.33000947820757187,
                                                0.6699905217924281,
                                                0.9305681557970262};
constexpr std::array<double, 4> GAUSS_WEIGHTS = {0.17392742256872693,
                                                 0.32607257743127307,
                                                 0.32607257743127307,
                                                 0.17392742256872693};
/// Second-order expansion of the inverse sinc^4 response in sin^2(omega/2).
constexpr std::array<double, ANTI_ALIAS_SPLINE_COMPENSATION_EXTRA_TAPS + 1> SPLINE_COMPENSATION = {7.0 / 240.0,
                                                                                                   -17.0 / 60.0,
                                                                                                   181.0 / 120.0,
                                                                                                   -17.0 / 60.0,
                                                                                                   7.0 / 240.0};

struct TraceGrid {
    std::span<const double> Times;
    std::span<const double> Values;
    std::span<const double> Slopes;
    double Origin;
    double RateHz;
};

struct GridInterval {
    double Left;
    double Right;
};

double ComputeSinc(const double x) {
    if (std::abs(x) < SINC_ZERO_THRESHOLD) {
        return 1.0;
    }
    const double pi_x = std::numbers::pi * x;
    return std::sin(pi_x) / pi_x;
}

double ComputeBlackmanHarrisWindow(const std::size_t index, const std::size_t tap_count) {
    if (tap_count <= 1) {
        return 1.0;
    }
    const double phase = 2.0 * std::numbers::pi * static_cast<double>(index) / static_cast<double>(tap_count - 1);
    return BLACKMAN_HARRIS_A0 - BLACKMAN_HARRIS_A1 * std::cos(phase) + BLACKMAN_HARRIS_A2 * std::cos(2.0 * phase)
         - BLACKMAN_HARRIS_A3 * std::cos(3.0 * phase);
}

double EvaluateHermite(const double left,
                       const double right,
                       const double left_slope,
                       const double right_slope,
                       const double width,
                       const double u) {
    const double u2 = u * u;
    const double u3 = u2 * u;
    const double h00 = 2.0 * u3 - 3.0 * u2 + 1.0;
    const double h10 = u3 - 2.0 * u2 + u;
    const double h01 = -2.0 * u3 + 3.0 * u2;
    const double h11 = u3 - u2;
    return h00 * left + h10 * width * left_slope + h01 * right + h11 * width * right_slope;
}

double GridPosition(const TraceGrid &trace, const double time) {
    return (time - trace.Origin) * trace.RateHz;
}

double EvaluateOnGrid(const TraceGrid &trace, const std::size_t upper, const double cell, const double offset) {
    if (upper == 0) {
        return trace.Values.front();
    }
    if (upper == trace.Values.size()) {
        return trace.Values.back();
    }

    const std::size_t lower = upper - 1;
    const double width = trace.Times[upper] - trace.Times[lower];
    const double u =
        std::clamp((cell - GridPosition(trace, trace.Times[lower]) + offset) / (width * trace.RateHz), 0.0, 1.0);
    if (trace.Slopes.empty()) {
        return trace.Values[lower] + u * (trace.Values[upper] - trace.Values[lower]);
    }
    return EvaluateHermite(trace.Values[lower],
                           trace.Values[upper],
                           trace.Slopes[lower],
                           trace.Slopes[upper],
                           width,
                           u);
}

/**
 * @brief   Integrates the first four moments of a piece of the interpolant in cell-local coordinates.
 * @details Each integration interval ends at a grid point or solver knot. Four-point Gauss-Legendre
 *          quadrature integrates polynomials through degree seven, including the degree-six product
 *          of a Hermite piece and the cubic spline basis.
 */
void AccumulateCellMoments(const TraceGrid &trace,
                           const std::size_t upper,
                           const double cell,
                           const GridInterval piece,
                           std::array<double, 4> &moments) {
    const double width = piece.Right - piece.Left;
    if (width <= 0.0) {
        return;
    }
    for (std::size_t point = 0; point < GAUSS_POINTS.size(); ++point) {
        const double offset = piece.Left - cell + width * GAUSS_POINTS[point];
        const double value = width * GAUSS_WEIGHTS[point] * EvaluateOnGrid(trace, upper, cell, offset);
        const double offset_squared = offset * offset;
        moments[0] += value;
        moments[1] += value * offset;
        moments[2] += value * offset_squared;
        moments[3] += value * offset_squared * offset;
    }
}

/**
 * @brief   Integrates the cell against the four unit-spaced pieces of the centered cubic B-spline.
 */
void AccumulateSplineCell(const std::array<double, 4> &moments, const std::span<double> samples) {
    const auto &[area, first, second, third] = moments;
    constexpr double SPLINE_SCALE = 1.0 / 6.0;
    samples[0] += (area - 3.0 * first + 3.0 * second - third) * SPLINE_SCALE;
    samples[1] += (4.0 * area - 6.0 * second + 3.0 * third) * SPLINE_SCALE;
    samples[2] += (area + 3.0 * first + 3.0 * second - 3.0 * third) * SPLINE_SCALE;
    samples[3] += third * SPLINE_SCALE;
}

/**
 * @brief   Projects each grid cell onto the four centered B-splines that overlap it.
 * @details Before point sampling, the cubic B-spline attenuates the continuous interpolant by
 *          sinc^4(f / grid rate), with zeros at all nonzero multiples of the grid rate.
 *          Three scratch entries at either end accept overlap outside the requested sample range.
 */
void ProjectTraceOntoGrid(const TraceGrid &trace, const double first_sample, const std::span<double> scratch) {
    const double first_cell = first_sample - 2.0;
    const auto first_knot = std::ranges::upper_bound(trace.Times, first_cell, {}, [&](const double time) {
        return GridPosition(trace, time);
    });
    std::size_t upper = static_cast<std::size_t>(first_knot - trace.Times.begin());
    const auto next_knot_position = [&] {
        return upper < trace.Times.size() ? GridPosition(trace, trace.Times[upper])
                                          : std::numeric_limits<double>::infinity();
    };
    double knot = next_knot_position();
    for (std::size_t index = 0; index + 3 < scratch.size(); ++index) {
        const double cell = first_cell + static_cast<double>(index);
        const double cell_end = cell + 1.0;
        std::array<double, 4> moments{};
        double left = cell;
        while (knot < cell_end) {
            AccumulateCellMoments(trace, upper, cell, {.Left = left, .Right = knot}, moments);
            left = knot;
            ++upper;
            knot = next_knot_position();
        }
        AccumulateCellMoments(trace, upper, cell, {.Left = left, .Right = cell_end}, moments);

        AccumulateSplineCell(moments, scratch.subspan(index, 4));
    }
}

std::vector<double> BuildCompensatedFilterTaps() {
    const std::vector<double> fir = BuildAntiAliasFilterTaps();
    std::vector<double> taps(fir.size() + SPLINE_COMPENSATION.size() - 1);
    for (std::size_t index = 0; index < fir.size(); ++index) {
        for (std::size_t offset = 0; offset < SPLINE_COMPENSATION.size(); ++offset) {
            taps[index + offset] += fir[index] * SPLINE_COMPENSATION[offset];
        }
    }
    return taps;
}

} // namespace

/**
 * @brief   Designs a normalized 4-term Blackman-Harris windowed-sinc low-pass FIR filter for decimation.
 * @param[in] tap_count          Number of FIR coefficients (odd values yield integer oversampled group delay).
 * @param[in] cutoff_ratio       Cutoff frequency as a fraction of the output sample rate.
 * @param[in] oversample_factor  Oversampling ratio relative to the output sample rate.
 * @return  Filter taps normalized to exact unity DC gain, or empty when `tap_count` is zero.
 */
std::vector<double>
BuildAntiAliasFilterTaps(const std::size_t tap_count, const double cutoff_ratio, const int oversample_factor) {
    if (tap_count == 0) {
        return {};
    }
    if (tap_count == 1 || oversample_factor <= 0 || cutoff_ratio <= 0.0) {
        std::vector<double> identity(tap_count, 0.0);
        identity[(tap_count - 1) / 2] = 1.0;
        return identity;
    }

    std::vector<double> taps(tap_count, 0.0);
    const double half = static_cast<double>(tap_count - 1) * 0.5;
    const double normalized_cutoff = cutoff_ratio / static_cast<double>(oversample_factor);
    double sum = 0.0;
    for (std::size_t index = 0; index < tap_count; ++index) {
        const double offset = static_cast<double>(index) - half;
        const double coeff = 2.0 * normalized_cutoff * ComputeSinc(2.0 * normalized_cutoff * offset)
                           * ComputeBlackmanHarrisWindow(index, tap_count);
        taps[index] = coeff;
        sum += coeff;
    }
    if (sum != 0.0) {
        for (double &coeff : taps) {
            coeff /= sum;
        }
    }
    return taps;
}

/**
 * @brief   Evaluates one knot interval using either linear or monotone cubic Hermite (PCHIP) interpolation.
 * @param[in] times          Strictly increasing knot timestamps, in seconds.
 * @param[in] values         Knot values matching `times`.
 * @param[in] pchip_slopes   Precomputed PCHIP slopes matching `times` when using cubic interpolation.
 * @param[in] segment        Interval index satisfying `segment + 1 < times.size()`.
 * @param[in] time           Query timestamp inside `[times[segment], times[segment + 1]]`.
 * @param[in] interpolation  Selected interpolation rule.
 * @return  Interpolated value at `time`.
 * @note    Falls back to linear interpolation when `pchip_slopes` does not match `times` in cubic mode.
 */
double EvaluateTraceSegment(const std::span<const double> times,
                            const std::span<const double> values,
                            const std::span<const double> pchip_slopes,
                            const std::size_t segment,
                            const double time,
                            const WavInterpolation interpolation) {
    const double width = times[segment + 1] - times[segment];
    const double u = (time - times[segment]) / width;
    if (interpolation != WavInterpolation::CUBIC || pchip_slopes.size() != times.size()) {
        return values[segment] + u * (values[segment + 1] - values[segment]);
    }
    return EvaluateHermite(values[segment],
                           values[segment + 1],
                           pchip_slopes[segment],
                           pchip_slopes[segment + 1],
                           width,
                           u);
}

/**
 * @brief   Prefilters the continuous interpolant, then applies symmetric FIR decimation on an 8x grid.
 * @details A compact cubic B-spline convolution precedes the first sampling operation. It suppresses tones
 *          near grid-rate multiples before those tones can fold into the audible band. A symmetric FIR
 *          compensates the spline's passband droop and limits the audio bandwidth. Both stages are centered
 *          on the sample timestamp, in bounded chunks. Outside the requested clip this uses the available
 *          knots, holding endpoint values only past the first and last knots.
 * @param[in] times          Strictly increasing knot timestamps, in seconds.
 * @param[in] values         Knot values matching `times`.
 * @param[in] pchip_slopes   Precomputed PCHIP slopes matching `times` when using cubic interpolation.
 * @param[in] from_time      Timestamp of output sample zero, in seconds.
 * @param[in] sample_count   Exact number of output samples to produce.
 * @param[in] sample_rate_hz Output sample rate, in hertz.
 * @param[in] interpolation  Interpolation rule used to evaluate the oversampled grid.
 * @return  Filtered output trace of length `sample_count`, or empty when the inputs cannot form a valid trace.
 */
std::vector<double> ResampleTraceFilteredDecimate(const std::span<const double> times,
                                                  const std::span<const double> values,
                                                  const std::span<const double> pchip_slopes,
                                                  const double from_time,
                                                  const std::size_t sample_count,
                                                  const int sample_rate_hz,
                                                  const WavInterpolation interpolation) {
    if (times.size() < 2 || times.size() != values.size() || sample_count == 0 || sample_rate_hz <= 0) {
        return {};
    }

    const std::vector<double> taps = BuildCompensatedFilterTaps();
    const std::size_t tap_count = taps.size();
    const std::size_t half = (tap_count - 1) / 2;
    const auto factor = static_cast<std::size_t>(ANTI_ALIAS_OVERSAMPLE_FACTOR);
    const TraceGrid trace{
        .Times = times,
        .Values = values,
        .Slopes = interpolation == WavInterpolation::CUBIC && pchip_slopes.size() == times.size()
                    ? pchip_slopes
                    : std::span<const double>{},
        .Origin = from_time,
        .RateHz = static_cast<double>(sample_rate_hz) * ANTI_ALIAS_OVERSAMPLE_FACTOR,
    };

    std::vector<double> output;
    output.reserve(sample_count);

    const std::size_t max_chunk_out = std::min(sample_count, ANTI_ALIAS_CHUNK_OUTPUT_SAMPLES);
    constexpr std::size_t PADDING = 2 * ANTI_ALIAS_SPLINE_PADDING;
    std::vector<double> scratch((max_chunk_out - 1) * factor + tap_count + PADDING);

    for (std::size_t chunk_start = 0; chunk_start < sample_count; chunk_start += ANTI_ALIAS_CHUNK_OUTPUT_SAMPLES) {
        const std::size_t chunk_count = std::min(ANTI_ALIAS_CHUNK_OUTPUT_SAMPLES, sample_count - chunk_start);
        const double first_sample = static_cast<double>(chunk_start * factor) - static_cast<double>(half);
        const std::size_t scratch_count = (chunk_count - 1) * factor + tap_count + PADDING;
        const std::span<double> chunk(scratch.data(), scratch_count);
        std::ranges::fill(chunk, 0.0);
        ProjectTraceOntoGrid(trace, first_sample, chunk);

        for (std::size_t out_offset = 0; out_offset < chunk_count; ++out_offset) {
            const std::size_t base = out_offset * factor + ANTI_ALIAS_SPLINE_PADDING;
            double acc = 0.0;
            for (std::size_t tap = 0; tap < tap_count; ++tap) {
                acc += taps[tap] * chunk[base + tap];
            }
            output.push_back(acc);
        }
    }

    return output;
}

} // namespace Core
