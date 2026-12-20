/**
 * @file    fft.cpp
 * @brief   In-place iterative radix-2 Cooley-Tukey fast Fourier transform and power-of-two sizing helper.
 */

#include "simulation/fft.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>
#include <utility>

namespace Core {

namespace {

std::expected<void, std::string> TransformRadix2(const std::span<std::complex<double>> values, const bool is_inverse) {
    const std::size_t count = values.size();
    if (count == 0 || !std::has_single_bit(count)) {
        return std::unexpected("FFT length must be a non-zero power of two");
    }
    if (count == 1) {
        return {};
    }

    for (std::size_t index = 1, reversed = 0; index < count; ++index) {
        std::size_t bit = count >> 1;
        for (; (reversed & bit) != 0; bit >>= 1) {
            reversed ^= bit;
        }
        reversed ^= bit;
        if (index < reversed) {
            std::swap(values[index], values[reversed]);
        }
    }

    const double sign = is_inverse ? 2.0 : -2.0;
    for (std::size_t length = 2; length <= count; length <<= 1) {
        const std::size_t half = length >> 1;
        const double angle = sign * std::numbers::pi / static_cast<double>(length);
        // Computing each twiddle directly avoids cumulative multiplication drift on large transforms
        for (std::size_t offset = 0; offset < half; ++offset) {
            const double theta = angle * static_cast<double>(offset);
            const std::complex<double> twiddle(std::cos(theta), std::sin(theta));
            for (std::size_t start = 0; start < count; start += length) {
                const std::complex<double> even = values[start + offset];
                const std::complex<double> odd = values[start + offset + half] * twiddle;
                values[start + offset] = even + odd;
                values[start + offset + half] = even - odd;
            }
        }
    }

    if (is_inverse) {
        const double scale = 1.0 / static_cast<double>(count);
        for (std::complex<double> &value : values) {
            value *= scale;
        }
    }
    return {};
}

} // namespace

/**
 * @brief   Returns the smallest power of two greater than or equal to `max(value, 1)`.
 * @param[in] value  Minimum required size.
 * @return  The next power of two (at least 1).
 */
std::size_t NextPowerOfTwo(const std::size_t value) {
    return std::bit_ceil(std::max<std::size_t>(value, 1));
}

/**
 * @brief   Computes the unnormalized in-place forward discrete Fourier transform using radix-2 Cooley-Tukey.
 * @param[in,out] values  Complex input sequence transformed in place; length must be a non-zero power of two.
 * @return  Empty value on success, or an error message if the span is empty or not a power of two.
 */
std::expected<void, std::string> ForwardFft(const std::span<std::complex<double>> values) {
    return TransformRadix2(values, false);
}

/**
 * @brief   Computes the normalized in-place inverse discrete Fourier transform using radix-2 Cooley-Tukey.
 * @param[in,out] values  Complex spectrum transformed in place; length must be a non-zero power of two.
 * @return  Empty value on success, or an error message if the span is empty or not a power of two.
 * @note    Divides by `values.size()` so `InverseFft(ForwardFft(x))` recovers `x`.
 */
std::expected<void, std::string> InverseFft(const std::span<std::complex<double>> values) {
    return TransformRadix2(values, true);
}

} // namespace Core
