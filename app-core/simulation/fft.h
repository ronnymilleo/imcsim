/**
 * @file    fft.h
 * @brief   In-place iterative radix-2 Cooley-Tukey fast Fourier transform and power-of-two sizing helper.
 */

#ifndef IMCSIM_FFT_H
#define IMCSIM_FFT_H

#include <complex>
#include <cstddef>
#include <expected>
#include <span>
#include <string>

namespace Core {

// Sizing
[[nodiscard]] std::size_t NextPowerOfTwo(std::size_t value);

// Transforms
[[nodiscard]] std::expected<void, std::string> ForwardFft(std::span<std::complex<double>> values);
[[nodiscard]] std::expected<void, std::string> InverseFft(std::span<std::complex<double>> values);

} // namespace Core

#endif // IMCSIM_FFT_H
