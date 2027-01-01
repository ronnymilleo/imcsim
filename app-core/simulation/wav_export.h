/**
 * @file    wav_export.h
 * @brief   Resamples non-uniform transient traces to uniform audio buffers and encodes mono RIFF/WAVE files.
 * @details Pure data and encoding with no GUI dependencies, so both file export and future audio playback can reuse
 *          AudioBuffer and ResampleTraceToAudio().
 */

#ifndef IMCSIM_WAV_EXPORT_H
#define IMCSIM_WAV_EXPORT_H

#include "circuit/pwl_import.h"
#include "simulation/impulse_response.h"
#include <array>
#include <cstddef>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace Core {

/// Sample rates offered for WAV audio export, in hertz.
inline constexpr std::array<int, 2> WAV_SAMPLE_RATES = {44'100, 48'000};
/// Largest number of samples written to a WAV buffer, matching the WAV importer limit.
inline constexpr std::size_t MAX_WAV_EXPORT_SAMPLES = MAX_WAV_SAMPLES;

/**
 * @enum    WavBitDepth
 * @brief   Sample encoding used inside the RIFF/WAVE data chunk.
 */
enum class WavBitDepth {
    PCM_16,  ///< Signed 16-bit integer PCM (format tag 1).
    FLOAT_32 ///< 32-bit IEEE floating-point PCM (format tag 3).
};

/**
 * @enum    WavInterpolation
 * @brief   Interpolation method used to resample a non-uniform transient onto a uniform audio grid.
 */
enum class WavInterpolation {
    LINEAR, ///< Piecewise linear interpolation between neighboring samples.
    CUBIC   ///< Monotone cubic Hermite (PCHIP) interpolation using actual time intervals.
};

/**
 * @enum    WavScalingMode
 * @brief   How trace amplitude is mapped onto the normalized audio range `[-1, 1]`.
 */
enum class WavScalingMode {
    PEAK_NORMALIZE,  ///< Scales the largest absolute sample to TargetHeadroomDb below 0 dBFS.
    FIXED_FULL_SCALE ///< Divides by FullScaleVoltage, counting and clamping samples outside `[-1, 1]`.
};

/**
 * @struct  WavExportOptions
 * @brief   Resampling, scaling, and encoding settings for transient audio export.
 */
struct WavExportOptions {
    int SampleRateHz = 44'100;
    WavBitDepth BitDepth = WavBitDepth::PCM_16;
    WavInterpolation Interpolation = WavInterpolation::LINEAR;
    bool RemoveDcOffset = true;   ///< Subtracts the mean of the resampled signal before scaling.
    bool AntiAliasFilter = false; ///< Enables continuous prefiltering and FIR decimation before scaling.
    WavScalingMode ScalingMode = WavScalingMode::PEAK_NORMALIZE;
    double TargetHeadroomDb = -1.0; ///< Target peak level in dBFS for peak normalization; must be finite and <= 0.
    double FullScaleVoltage = 1.0;  ///< Reference full-scale magnitude for fixed scaling; must be finite and > 0.

    /**
     * @brief   Checks whether two WavExportOptions instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const WavExportOptions &) const = default;
};

/**
 * @struct  AudioBuffer
 * @brief   Uniformly sampled mono audio normalized to `[-1, 1]`, reusable for file encoding and playback.
 */
struct AudioBuffer {
    int SampleRateHz = 44'100;
    std::vector<float> Samples;
    double ScaleFactor = 1.0;       ///< Multiplicative gain applied after optional DC removal; 0 for silent traces.
    double DcOffsetRemoved = 0.0;   ///< Mean subtracted before scaling, or 0 when DC removal is disabled.
    std::size_t ClippedSamples = 0; ///< Number of samples clamped to `[-1, 1]` under fixed full-scale scaling.
    /// Max absolute value of the uniform resampled trace before DC removal and IR convolution.
    double RawPreIrPeak = 0.0;
    double RawPreIrRms = 0.0;          ///< RMS of the uniform resampled trace before DC removal and IR convolution.
    double PreIrAcPeak = 0.0;          ///< Max absolute value after optional DC removal and before IR convolution.
    double PreIrAcRms = 0.0;           ///< RMS after optional DC removal and before IR convolution.
    std::size_t SourceSampleCount = 0; ///< Number of raw transient knots falling within `[from_time, to_time]`.
    /// Mean effective source sample rate across `[from_time, to_time]`, or 0 when unavailable.
    double SourceEffectiveRateHz = 0.0;
};

/**
 * @struct  WavExportResult
 * @brief   Encoded WAV bytes together with summary metadata from resampling and scaling.
 */
struct WavExportResult {
    std::vector<std::byte> Bytes;
    std::size_t SampleCount = 0;
    std::size_t ClippedSamples = 0;
    double ScaleFactor = 1.0;
    double DcOffsetRemoved = 0.0;
    double RawPreIrPeak = 0.0;
    double RawPreIrRms = 0.0;
    double PreIrAcPeak = 0.0;
    double PreIrAcRms = 0.0;
    std::size_t SourceSampleCount = 0;
    double SourceEffectiveRateHz = 0.0;
};

// Resampling and encoding
[[nodiscard]] std::expected<AudioBuffer, std::string>
ResampleTraceToAudio(std::span<const double> times,
                     std::span<const double> values,
                     double from_time,
                     double to_time,
                     const WavExportOptions &options,
                     const ImpulseResponse *impulse_response = nullptr);
[[nodiscard]] std::expected<std::vector<std::byte>, std::string> EncodeWav(const AudioBuffer &buffer,
                                                                           WavBitDepth bit_depth);
[[nodiscard]] std::expected<WavExportResult, std::string>
ExportTraceToWav(std::span<const double> times,
                 std::span<const double> values,
                 double from_time,
                 double to_time,
                 const WavExportOptions &options,
                 const ImpulseResponse *impulse_response = nullptr);

} // namespace Core

#endif // IMCSIM_WAV_EXPORT_H
