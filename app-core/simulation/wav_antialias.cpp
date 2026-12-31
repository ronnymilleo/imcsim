/**
 * @file    wav_antialias.cpp
 * @brief   Oversampled Blackman-Harris FIR decimation filter for anti-aliased transient-to-WAV resampling.
 */

#include "simulation/wav_antialias.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace Core {

namespace {

constexpr double SINC_ZERO_THRESHOLD = 1e-12;
constexpr double BLACKMAN_HARRIS_A0 = 0.35875;
constexpr double BLACKMAN_HARRIS_A1 = 0.48829;
constexpr double BLACKMAN_HARRIS_A2 = 0.14128;
constexpr double BLACKMAN_HARRIS_A3 = 0.01168;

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

std::size_t FindInitialSegment(const std::span<const double> times, const double target) {
    const std::size_t last_segment = times.size() - 2;
    const auto upper = std::lower_bound(times.begin() + 1, times.end(), target);
    const std::size_t index = static_cast<std::size_t>(upper - times.begin());
    if (index == 0) {
        return 0;
    }
    return std::min(index - 1, last_segment);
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
    const double u2 = u * u;
    const double u3 = u2 * u;
    const double h00 = 2.0 * u3 - 3.0 * u2 + 1.0;
    const double h10 = u3 - 2.0 * u2 + u;
    const double h01 = -2.0 * u3 + 3.0 * u2;
    const double h11 = u3 - u2;
    return h00 * values[segment] + h10 * width * pchip_slopes[segment] + h01 * values[segment + 1]
         + h11 * width * pchip_slopes[segment + 1];
}

/**
 * @brief   Resamples a trace onto an 8x oversampled grid, applies the symmetric Blackman-Harris FIR filter in bounded
 *          chunks, and decimates back to the output sample rate with zero group-delay shift.
 * @details Each FIR evaluation is centered directly on `t_n = from_time + n / sample_rate_hz`, offsetting the
 *          oversampled read window by `half = (ANTI_ALIAS_FIR_TAPS - 1) / 2`. Outside `[from_time, to_time]` actual
 *          trace knots are sampled when present; past `[times.front(), times.back()]` boundary values are held so DC
 *          has exact unity gain and short clips keep their exact sample count.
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

    const std::vector<double> taps = BuildAntiAliasFilterTaps();
    const std::size_t tap_count = taps.size();
    const std::size_t half = (tap_count - 1) / 2;
    const auto factor_sz = static_cast<std::size_t>(ANTI_ALIAS_OVERSAMPLE_FACTOR);
    const auto factor_i64 = static_cast<std::int64_t>(ANTI_ALIAS_OVERSAMPLE_FACTOR);
    const auto half_i64 = static_cast<std::int64_t>(half);
    const auto tap_count_i64 = static_cast<std::int64_t>(tap_count);
    const double oversampled_rate_hz =
        static_cast<double>(sample_rate_hz) * static_cast<double>(ANTI_ALIAS_OVERSAMPLE_FACTOR);
    const std::size_t last_segment = times.size() - 2;
    const double min_time = times.front();
    const double max_time = times.back();

    std::vector<double> output;
    output.reserve(sample_count);

    const std::size_t max_chunk_out = std::min(sample_count, ANTI_ALIAS_CHUNK_OUTPUT_SAMPLES);
    std::vector<double> scratch;
    scratch.reserve((max_chunk_out - 1) * factor_sz + tap_count);

    for (std::size_t chunk_start = 0; chunk_start < sample_count; chunk_start += ANTI_ALIAS_CHUNK_OUTPUT_SAMPLES) {
        const std::size_t chunk_count = std::min(ANTI_ALIAS_CHUNK_OUTPUT_SAMPLES, sample_count - chunk_start);
        const std::int64_t os_start = static_cast<std::int64_t>(chunk_start) * factor_i64 - half_i64;
        const std::int64_t os_end =
            static_cast<std::int64_t>(chunk_start + chunk_count - 1) * factor_i64 - half_i64 + tap_count_i64;
        const auto os_count = static_cast<std::size_t>(os_end - os_start);

        scratch.clear();
        const double first_target =
            std::clamp(from_time + static_cast<double>(os_start) / oversampled_rate_hz, min_time, max_time);
        std::size_t segment = FindInitialSegment(times, first_target);

        for (std::size_t os_offset = 0; os_offset < os_count; ++os_offset) {
            const std::int64_t os_index = os_start + static_cast<std::int64_t>(os_offset);
            const double target =
                std::clamp(from_time + static_cast<double>(os_index) / oversampled_rate_hz, min_time, max_time);
            while (segment < last_segment && times[segment + 1] < target) {
                ++segment;
            }
            scratch.push_back(EvaluateTraceSegment(times, values, pchip_slopes, segment, target, interpolation));
        }

        for (std::size_t out_offset = 0; out_offset < chunk_count; ++out_offset) {
            const std::size_t base = out_offset * factor_sz;
            double acc = 0.0;
            for (std::size_t tap = 0; tap < tap_count; ++tap) {
                acc += taps[tap] * scratch[base + tap];
            }
            output.push_back(acc);
        }
    }

    return output;
}

} // namespace Core
