/**
 * @file    s_parameter_table.cpp
 * @brief   Reads the scattering matrix of a tabulated N-port at any frequency: interpolated between the points of the
 *          table, held at its edges, and made real for the DC operating point.
 */

#include "devices/passive/s_parameter_table.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <numbers>

namespace Nodalys {

namespace {

constexpr double FULL_TURN_RADIANS = 2.0 * std::numbers::pi;

/**
 * @brief   Interpolates one entry between two points along a straight line in magnitude and in phase.
 * @details The phase takes the shorter way around, so a phase that wraps from -179 to +179 degrees between two points
 *          moves by 2 degrees and not by 358; this is the same as interpolating the unwrapped phase. A delay, whose
 *          phase turns steadily, keeps its magnitude between the points, which interpolating the real and imaginary
 *          parts would shrink. An entry that is zero at one end takes the phase of the other end.
 */
std::complex<double> InterpolatePolar(const std::complex<double> low, const std::complex<double> high, const double t) {
    const double low_magnitude = std::abs(low);
    const double high_magnitude = std::abs(high);
    const double magnitude = low_magnitude + t * (high_magnitude - low_magnitude);
    if (low_magnitude == 0.0) {
        return std::polar(magnitude, std::arg(high));
    }
    if (high_magnitude == 0.0) {
        return std::polar(magnitude, std::arg(low));
    }
    const double turn = std::remainder(std::arg(high) - std::arg(low), FULL_TURN_RADIANS);
    return std::polar(magnitude, std::arg(low) + t * turn);
}

} // namespace

/**
 * @brief   Reads the scattering matrix of the table at a frequency.
 * @param[in] params        Table with at least one point, at strictly increasing frequencies.
 * @param[in] frequency_hz  Frequency to read at, in Hertz.
 * @return  The matrix row by row: the matrix of the point at that frequency, an interpolation between the two points
 *          around it, or the matrix of the first or the last point when the frequency is below or above the table.
 */
std::vector<std::complex<double>> InterpolateScattering(const SParameterBlockParameters &params,
                                                        const double frequency_hz) {
    const std::vector<SParameterPoint> &points = params.Points;
    const auto above = std::ranges::upper_bound(points, frequency_hz, {}, &SParameterPoint::FrequencyHz);
    if (above == points.begin()) {
        return points.front().Matrix;
    }
    if (above == points.end()) {
        return points.back().Matrix;
    }
    const SParameterPoint &low = *std::prev(above);
    const SParameterPoint &high = *above;
    const double t = (frequency_hz - low.FrequencyHz) / (high.FrequencyHz - low.FrequencyHz);
    std::vector<std::complex<double>> matrix(low.Matrix.size());
    for (std::size_t index = 0; index < matrix.size(); ++index) {
        matrix[index] = InterpolatePolar(low.Matrix[index], high.Matrix[index], t);
    }
    return matrix;
}

/**
 * @brief   Gives the real scattering matrix the DC operating point stamps.
 * @details A DC solve is real, so it cannot take a complex matrix. The real part of the lowest point is the measured
 *          DC when the table starts at 0 Hz, where a passive network is real anyway, and otherwise the closest real
 *          matrix to the lowest measurement: an entry that has turned little there keeps nearly all of its magnitude,
 *          and one near 90 degrees, such as the transmission of a series capacitor, falls toward the zero it has at DC.
 * @param[in] params  Table with at least one point.
 * @return  The real part of each entry of the first point, row by row.
 */
std::vector<double> GetDcScattering(const SParameterBlockParameters &params) {
    const std::vector<std::complex<double>> &first = params.Points.front().Matrix;
    std::vector<double> matrix(first.size());
    std::ranges::transform(first, matrix.begin(), [](const std::complex<double> value) { return value.real(); });
    return matrix;
}

} // namespace Nodalys
