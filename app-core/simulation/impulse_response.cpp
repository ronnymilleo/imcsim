/**
 * @file    impulse_response.cpp
 * @brief   Cabinet/amp impulse response loading, Blackman-windowed sinc resampling, and overlap-add FFT convolution.
 */

#include "simulation/impulse_response.h"

#include "circuit/wav_decode.h"
#include "ir_files.h"
#include "simulation/fft.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <format>
#include <limits>
#include <numbers>
#include <utility>

namespace Core {

namespace {

/// Base half-width of the Blackman-windowed sinc kernel, in target-Nyquist zero-crossings.
constexpr double RESAMPLE_HALF_WIDTH_TAPS = 24.0;
/// Minimum FFT length used during overlap-add convolution.
constexpr std::size_t MIN_CONVOLUTION_FFT_SIZE = 4096;
/// Largest single-bit power of two representable in std::size_t.
constexpr std::size_t MAX_POWER_OF_TWO = std::size_t{1} << (std::numeric_limits<std::size_t>::digits - 1);

std::expected<void, std::string> ValidateImpulseResponse(const ImpulseResponse &ir) {
    if (ir.SampleRateHz <= 0) {
        return std::unexpected("The impulse response sample rate must be positive");
    }
    if (ir.Samples.empty()) {
        return std::unexpected("The impulse response contains no samples");
    }
    const double duration_seconds = static_cast<double>(ir.Samples.size()) / static_cast<double>(ir.SampleRateHz);
    if (duration_seconds > MAX_IMPULSE_RESPONSE_DURATION_SECONDS) {
        return std::unexpected(std::format("The impulse response exceeds the {:.1f} s duration limit ({:.2f} s)",
                                           MAX_IMPULSE_RESPONSE_DURATION_SECONDS,
                                           duration_seconds));
    }
    double peak = 0.0;
    for (const double sample : ir.Samples) {
        if (!std::isfinite(sample)) {
            return std::unexpected("The impulse response contains a non-finite sample");
        }
        peak = std::max(peak, std::abs(sample));
    }
    if (peak == 0.0) {
        return std::unexpected("The impulse response is silent");
    }
    return {};
}

std::expected<ImpulseResponse, std::string> BuildImpulseResponse(DecodedWav &&decoded, std::string name) {
    ImpulseResponse ir{
        .Name = std::move(name),
        .SampleRateHz = decoded.SampleRateHz,
        .Samples = std::move(decoded.Samples),
        .IsBuiltIn = false,
    };
    if (const auto valid = ValidateImpulseResponse(ir); !valid) {
        return std::unexpected(valid.error());
    }
    return ir;
}

bool AreAllFinite(const std::span<const double> values) {
    return std::ranges::all_of(values, [](const double sample) { return std::isfinite(sample); });
}

double BlackmanWindow(const double normalized_offset) {
    return 0.42 + 0.5 * std::cos(std::numbers::pi * normalized_offset)
         + 0.08 * std::cos(2.0 * std::numbers::pi * normalized_offset);
}

double Sinc(const double x) {
    if (std::abs(x) < 1e-12) {
        return 1.0;
    }
    const double pi_x = std::numbers::pi * x;
    return std::sin(pi_x) / pi_x;
}

std::expected<void, std::string> ValidateConvolutionInputs(const std::span<const double> signal,
                                                           const std::span<const double> kernel) {
    if (signal.empty() || kernel.empty()) {
        return std::unexpected("Convolution signal and kernel must both be non-empty");
    }
    if (!AreAllFinite(signal) || !AreAllFinite(kernel)) {
        return std::unexpected("Convolution inputs must contain only finite values");
    }
    if (kernel.size() > MAX_POWER_OF_TWO / 2) {
        return std::unexpected("The impulse response is too long for FFT convolution");
    }
    if (signal.size() > std::numeric_limits<std::size_t>::max() - kernel.size()) {
        return std::unexpected("Convolution output size overflows");
    }
    return {};
}

std::expected<void, std::string> ConvolveBlock(const std::span<const double> chunk,
                                               const std::vector<std::complex<double>> &kernel_fft,
                                               std::vector<std::complex<double>> &block_fft,
                                               const std::span<double> output_slice) {
    std::ranges::fill(block_fft, std::complex<double>{0.0, 0.0});
    for (std::size_t index = 0; index < chunk.size(); ++index) {
        block_fft[index] = chunk[index];
    }
    if (const auto status = ForwardFft(block_fft); !status) {
        return std::unexpected(status.error());
    }
    for (std::size_t index = 0; index < block_fft.size(); ++index) {
        block_fft[index] *= kernel_fft[index];
    }
    if (const auto status = InverseFft(block_fft); !status) {
        return std::unexpected(status.error());
    }
    for (std::size_t index = 0; index < output_slice.size(); ++index) {
        output_slice[index] += block_fft[index].real();
    }
    return {};
}

} // namespace

/**
 * @brief   Parses an uncompressed RIFF/WAVE buffer into a validated mono ImpulseResponse.
 * @details Preserves file-native tap magnitudes without L2 renormalization. Accepts single-sample Dirac deltas and
 *          rejects responses longer than MAX_IMPULSE_RESPONSE_DURATION_SECONDS or completely silent.
 * @param[in] bytes  Raw RIFF/WAVE file bytes.
 * @param[in] name   Optional display label stored on the returned ImpulseResponse.
 * @return  The decoded impulse response, or an error message if parsing or validation fails.
 */
std::expected<ImpulseResponse, std::string> ParseImpulseResponseWav(const std::span<const std::byte> bytes,
                                                                    std::string name) {
    auto decoded = DecodeWavBytes(bytes, MAX_WAV_SAMPLES, 1);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    return BuildImpulseResponse(std::move(*decoded), std::move(name));
}

/**
 * @brief   Reads and validates an uncompressed RIFF/WAVE impulse response file from disk.
 * @param[in] path  Path to the `.wav` impulse response file.
 * @return  The decoded impulse response named after `path.filename()`, or an error message on failure.
 */
std::expected<ImpulseResponse, std::string> LoadImpulseResponseFile(const std::filesystem::path &path) {
    auto decoded = DecodeWavFile(path, MAX_WAV_SAMPLES, 1);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    return BuildImpulseResponse(std::move(*decoded), path.filename().string());
}

/**
 * @brief   Decodes the bundled CC0 4x12 British guitar cabinet impulse response compiled into `imcsim-core-lib`.
 * @return  The built-in impulse response marked with `IsBuiltIn = true`, or an error message if decoding fails.
 */
std::expected<ImpulseResponse, std::string> LoadDefaultCabinetIr() {
    const std::span<const std::byte> bytes = std::as_bytes(std::span(DEFAULT_CABINET_IR_WAV));
    auto ir = ParseImpulseResponseWav(bytes, std::string(DEFAULT_CABINET_IR_NAME));
    if (!ir) {
        return std::unexpected(ir.error());
    }
    ir->IsBuiltIn = true;
    return ir;
}

/**
 * @brief   Resamples an impulse response to a target sample rate using Blackman-windowed sinc interpolation.
 * @details Scales the resampled taps by `input_rate / output_rate` so DC gain and passband magnitude `|H(f)|` stay
 *          invariant across sample-rate changes. Returns an exact copy when the sample rates already match.
 * @param[in] ir                    Source impulse response to resample.
 * @param[in] target_sample_rate_hz Desired output sample rate, in hertz; must be positive.
 * @return  Resampled impulse response preserving `Name` and `IsBuiltIn`, or an error message on invalid input.
 */
std::expected<ImpulseResponse, std::string> ResampleImpulseResponse(const ImpulseResponse &ir,
                                                                    const int target_sample_rate_hz) {
    if (const auto valid = ValidateImpulseResponse(ir); !valid) {
        return std::unexpected(valid.error());
    }
    if (target_sample_rate_hz <= 0) {
        return std::unexpected("The target sample rate must be positive");
    }
    if (ir.SampleRateHz == target_sample_rate_hz) {
        return ir;
    }

    const double in_rate = static_cast<double>(ir.SampleRateHz);
    const double out_rate = static_cast<double>(target_sample_rate_hz);
    const double ratio = in_rate / out_rate;
    const double cutoff = std::min(1.0, out_rate / in_rate);
    const double half_width = RESAMPLE_HALF_WIDTH_TAPS / cutoff;

    const double approx_length = static_cast<double>(ir.Samples.size()) * out_rate / in_rate;
    if (!std::isfinite(approx_length) || approx_length > static_cast<double>(MAX_WAV_SAMPLES)) {
        return std::unexpected(std::format("Resampled impulse response exceeds the {} sample limit", MAX_WAV_SAMPLES));
    }
    const std::size_t out_length = std::max<std::size_t>(1, static_cast<std::size_t>(std::llround(approx_length)));
    const auto max_source_index = static_cast<std::ptrdiff_t>(ir.Samples.size()) - 1;

    std::vector<double> output(out_length, 0.0);
    for (std::size_t out_index = 0; out_index < out_length; ++out_index) {
        const double center = static_cast<double>(out_index) * ratio;
        const auto first = std::max<std::ptrdiff_t>(0, static_cast<std::ptrdiff_t>(std::ceil(center - half_width)));
        const auto last =
            std::min<std::ptrdiff_t>(max_source_index, static_cast<std::ptrdiff_t>(std::floor(center + half_width)));
        double sum = 0.0;
        for (std::ptrdiff_t src_index = first; src_index <= last; ++src_index) {
            const double offset = center - static_cast<double>(src_index);
            const double normalized = offset / half_width;
            sum += ir.Samples[static_cast<std::size_t>(src_index)] * cutoff * Sinc(cutoff * offset)
                 * BlackmanWindow(normalized);
        }
        // Preserve continuous-time integral and passband frequency response magnitude across sample rates
        output[out_index] = sum * ratio;
    }

    return ImpulseResponse{
        .Name = ir.Name,
        .SampleRateHz = target_sample_rate_hz,
        .Samples = std::move(output),
        .IsBuiltIn = ir.IsBuiltIn,
    };
}

/**
 * @brief   Computes the exact linear convolution of `signal` and `kernel` using overlap-add radix-2 FFT blocks.
 * @details Neither input nor output is renormalized, so convolving with `[1.0]` returns `signal` unchanged.
 * @param[in] signal  Finite input signal sequence; must not be empty.
 * @param[in] kernel  Finite impulse response kernel; must not be empty.
 * @return  Linear convolution of length `signal.size() + kernel.size() - 1`, or an error message on invalid input.
 */
std::expected<std::vector<double>, std::string> ConvolveLinear(const std::span<const double> signal,
                                                               const std::span<const double> kernel) {
    if (const auto valid = ValidateConvolutionInputs(signal, kernel); !valid) {
        return std::unexpected(valid.error());
    }

    const std::size_t full_length = signal.size() + kernel.size() - 1;
    const std::size_t target_fft = std::max(MIN_CONVOLUTION_FFT_SIZE, NextPowerOfTwo(2 * kernel.size()));
    const std::size_t fft_size = full_length < target_fft ? NextPowerOfTwo(full_length) : target_fft;
    const std::size_t block_size = fft_size - kernel.size() + 1;

    std::vector<std::complex<double>> kernel_fft(fft_size, {0.0, 0.0});
    for (std::size_t index = 0; index < kernel.size(); ++index) {
        kernel_fft[index] = kernel[index];
    }
    if (const auto status = ForwardFft(kernel_fft); !status) {
        return std::unexpected(status.error());
    }

    std::vector<double> output(full_length, 0.0);
    std::vector<std::complex<double>> block_fft(fft_size, {0.0, 0.0});
    for (std::size_t offset = 0; offset < signal.size(); offset += block_size) {
        const std::size_t chunk_length = std::min(block_size, signal.size() - offset);
        const std::size_t write_length = std::min(fft_size, full_length - offset);
        const auto status = ConvolveBlock(signal.subspan(offset, chunk_length),
                                          kernel_fft,
                                          block_fft,
                                          std::span<double>(output).subspan(offset, write_length));
        if (!status) {
            return std::unexpected(status.error());
        }
    }
    return output;
}

} // namespace Core
