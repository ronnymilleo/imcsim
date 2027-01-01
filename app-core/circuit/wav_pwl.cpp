/**
 * @file    wav_pwl.cpp
 * @brief   Reconstruction of decoded WAV samples as piecewise linear source points.
 */

#include "circuit/wav_pwl.h"

#include "circuit/wav_filter_taps.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <new>
#include <span>

namespace Core {

namespace {

constexpr int NATIVE_INTERVALS_PER_KERNEL = 16;
constexpr int MAX_RECONSTRUCTION_FACTOR = 8;
constexpr double CUTOFF_AS_NATIVE_RATE_FRACTION = 0.43;

struct SincPhase {
    std::array<double, NATIVE_INTERVALS_PER_KERNEL + 1> Taps{};
    std::size_t Count = 0;
    double Gain = 1.0;
};

using SincPhases = std::array<SincPhase, MAX_RECONSTRUCTION_FACTOR>;

SincPhases BuildSincPhases(const int factor) {
    const auto stride = static_cast<std::size_t>(factor);
    const std::vector<double> taps =
        BuildBlackmanHarrisSincTaps(NATIVE_INTERVALS_PER_KERNEL * stride + 1, CUTOFF_AS_NATIVE_RATE_FRACTION, factor);
    SincPhases phases{};
    for (std::size_t phase = 0; phase < stride; ++phase) {
        SincPhase &branch = phases[phase];
        double sum = 0.0;
        for (std::size_t index = phase; index < taps.size(); index += stride) {
            branch.Taps[branch.Count++] = taps[index];
            sum += taps[index];
        }
        branch.Gain = 1.0 / sum;
    }
    return phases;
}

/**
 * @brief   Centers the filter on the requested native-frame index and phase without adding group delay.
 * @details The first and last sample are extended outside the clip so every phase can keep unity DC gain.
 */
double ReconstructSample(const std::span<const double> samples, const std::size_t frame, const SincPhase &branch) {
    constexpr int HALF_KERNEL = NATIVE_INTERVALS_PER_KERNEL / 2;
    const auto base = static_cast<std::ptrdiff_t>(frame) + HALF_KERNEL;
    const auto last = static_cast<std::ptrdiff_t>(samples.size() - 1);
    double value = 0.0;
    for (std::size_t tap = 0; tap < branch.Count; ++tap) {
        const auto index =
            static_cast<std::size_t>(std::clamp(base - static_cast<std::ptrdiff_t>(tap), std::ptrdiff_t{0}, last));
        value += samples[index] * branch.Taps[tap];
    }
    return value * branch.Gain;
}

void AppendRawPoints(std::vector<PWLPoint> &points, const DecodedWav &decoded, const double peak_amplitude) {
    const double sample_period = 1.0 / static_cast<double>(decoded.SampleRateHz);
    for (std::size_t frame = 0; frame < decoded.Samples.size(); ++frame) {
        points.push_back(
            {.Time = static_cast<double>(frame) * sample_period, .Value = decoded.Samples[frame] * peak_amplitude});
    }
}

void AppendSincPoints(std::vector<PWLPoint> &points,
                      const DecodedWav &decoded,
                      const double peak_amplitude,
                      const int reconstruction_factor) {
    const auto factor = static_cast<std::size_t>(reconstruction_factor);
    const SincPhases phases = BuildSincPhases(reconstruction_factor);
    const std::size_t point_count = (decoded.Samples.size() - 1) * factor + 1;
    const double point_period = 1.0 / static_cast<double>(decoded.SampleRateHz) / static_cast<double>(factor);
    for (std::size_t point = 0; point < point_count; ++point) {
        points.push_back({
            .Time = static_cast<double>(point) * point_period,
            .Value = ReconstructSample(decoded.Samples, point / factor, phases[point % factor]) * peak_amplitude,
        });
    }
}

} // namespace

/**
 * @brief   Reconstructs normalized WAV samples as PWL points with the given full-scale amplitude.
 * @details With factor one, each native frame becomes a point. Higher factors use a Blackman-Harris
 *          windowed-sinc kernel with 16 native-frame intervals of support and unity DC gain per phase. The
 *          first and last point times are unchanged, and their values are evaluated by the same filter.
 * @param[in] decoded                Audio with a positive native rate and at least two mono samples.
 * @param[in] peak_amplitude         Positive full-scale amplitude in the unit of the source.
 * @param[in] reconstruction_factor  PWL intervals per native interval, between one and eight.
 * @return  PWL points, or an error if the requested table is invalid, too large, or cannot be allocated.
 */
std::expected<std::vector<PWLPoint>, std::string>
BuildWavPWLPoints(const DecodedWav &decoded, const double peak_amplitude, const int reconstruction_factor) try {
    const std::size_t frame_limit = GetWavPWLFrameLimit(reconstruction_factor);
    if (decoded.Samples.size() < 2 || decoded.SampleRateHz <= 0 || frame_limit == 0) {
        return std::unexpected("Invalid WAV samples, sample rate, or reconstruction factor");
    }
    if (!std::isfinite(peak_amplitude) || peak_amplitude <= 0.0) {
        return std::unexpected("The WAV peak amplitude must be positive");
    }
    if (decoded.Samples.size() > frame_limit) {
        return std::unexpected(std::format("The WAV file would exceed the {} PWL point limit", MAX_WAV_SAMPLES));
    }
    const auto factor = static_cast<std::size_t>(reconstruction_factor);
    std::vector<PWLPoint> points;
    points.reserve((decoded.Samples.size() - 1) * factor + 1);
    if (factor == 1) {
        AppendRawPoints(points, decoded, peak_amplitude);
    } else {
        AppendSincPoints(points, decoded, peak_amplitude, reconstruction_factor);
        if (!std::ranges::all_of(points, [](const PWLPoint &point) { return std::isfinite(point.Value); })) {
            return std::unexpected("Band-limited WAV reconstruction produced a non-finite value");
        }
    }
    return points;
} catch (const std::bad_alloc &) {
    return std::unexpected("Not enough memory for WAV import");
}

/**
 * @brief   Returns the native frame limit that keeps the expanded PWL point count bounded.
 * @param[in] reconstruction_factor  PWL intervals per native interval.
 * @return  Maximum frame count for the factor, or zero if the factor is unsupported.
 */
std::size_t GetWavPWLFrameLimit(const int reconstruction_factor) {
    if (reconstruction_factor < 1 || reconstruction_factor > MAX_RECONSTRUCTION_FACTOR) {
        return 0;
    }
    return (MAX_WAV_SAMPLES - 1) / static_cast<std::size_t>(reconstruction_factor) + 1;
}

} // namespace Core
