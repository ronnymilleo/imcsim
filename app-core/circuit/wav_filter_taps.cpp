/**
 * @file    wav_filter_taps.cpp
 * @brief   Blackman-Harris windowed-sinc FIR tap design for WAV resampling.
 */

#include "circuit/wav_filter_taps.h"

#include <cmath>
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

} // namespace

/**
 * @brief   Designs a normalized 4-term Blackman-Harris windowed-sinc low-pass FIR filter for WAV resampling.
 * @param[in] tap_count          Number of FIR coefficients (odd values yield integer oversampled group delay).
 * @param[in] cutoff_ratio       Cutoff frequency as a fraction of the base sample rate.
 * @param[in] oversample_factor  Oversampling ratio relative to the base sample rate.
 * @return  Filter taps normalized to exact unity DC gain, or empty when `tap_count` is zero.
 */
std::vector<double>
BuildBlackmanHarrisSincTaps(const std::size_t tap_count, const double cutoff_ratio, const int oversample_factor) {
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

} // namespace Core
