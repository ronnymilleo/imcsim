/**
 * @file    impulse_response.h
 * @brief   Cabinet/amp impulse response loading, Blackman-windowed sinc resampling, and overlap-add FFT convolution.
 */

#ifndef IMCSIM_IMPULSE_RESPONSE_H
#define IMCSIM_IMPULSE_RESPONSE_H

#include <cstddef>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Core {

/// Maximum permitted duration of an impulse response, in seconds, keeping memory and CPU cost bounded.
inline constexpr double MAX_IMPULSE_RESPONSE_DURATION_SECONDS = 2.0;
/// Display name of the bundled CC0 guitar cabinet impulse response.
inline constexpr std::string_view DEFAULT_CABINET_IR_NAME = "4x12 British (Greenback SM57)";

/**
 * @struct  ImpulseResponse
 * @brief   Mono finite impulse response decoded from a WAV file without amplitude renormalization.
 */
struct ImpulseResponse {
    std::string Name;            ///< Human-readable label (filename or built-in cabinet name).
    int SampleRateHz = 44'100;   ///< Native sample rate of `Samples`, in hertz.
    std::vector<double> Samples; ///< Mono impulse response taps in file-native amplitude scale.
    bool IsBuiltIn = false;      ///< True when loaded from the bundled default cabinet IR asset.

    /**
     * @brief   Checks whether two ImpulseResponse instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const ImpulseResponse &) const = default;
};

// Loading
[[nodiscard]] std::expected<ImpulseResponse, std::string> ParseImpulseResponseWav(std::span<const std::byte> bytes,
                                                                                  std::string name = {});
[[nodiscard]] std::expected<ImpulseResponse, std::string> LoadImpulseResponseFile(const std::filesystem::path &path);
[[nodiscard]] std::expected<ImpulseResponse, std::string> LoadDefaultCabinetIr();

// Resampling and convolution
[[nodiscard]] std::expected<ImpulseResponse, std::string> ResampleImpulseResponse(const ImpulseResponse &ir,
                                                                                  int target_sample_rate_hz);
[[nodiscard]] std::expected<std::vector<double>, std::string> ConvolveLinear(std::span<const double> signal,
                                                                             std::span<const double> kernel);

} // namespace Core

#endif // IMCSIM_IMPULSE_RESPONSE_H
