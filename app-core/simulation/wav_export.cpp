/**
 * @file    wav_export.cpp
 * @brief   Resamples non-uniform transient traces to uniform audio buffers and encodes mono RIFF/WAVE files.
 */

#include "simulation/wav_export.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <string_view>

namespace Core {

namespace {

constexpr std::uint16_t MONO_CHANNELS = 1;
constexpr std::uint16_t WAVE_FORMAT_PCM = 1;
constexpr std::uint16_t WAVE_FORMAT_IEEE_FLOAT = 3;
constexpr std::uint32_t FMT_CHUNK_SIZE = 16;
constexpr std::size_t RIFF_HEADER_BYTES = 44;
constexpr std::size_t PCM16_BYTES_PER_SAMPLE = 2;
constexpr std::size_t FLOAT32_BYTES_PER_SAMPLE = 4;
constexpr double PCM16_MAX_MAGNITUDE = 32767.0;
constexpr double DECIBELS_PER_AMPLITUDE_DECADE = 20.0;

struct KnotSeries {
    std::vector<double> OwnedTimes;
    std::vector<double> OwnedValues;
    std::span<const double> Times;
    std::span<const double> Values;
};

struct ResampleStats {
    double DcOffsetRemoved = 0.0;
    double ScaleFactor = 1.0;
    std::size_t ClippedSamples = 0;
};

struct SignalLevels {
    double Peak = 0.0;
    double Rms = 0.0;
};

struct SourceSpanStats {
    std::size_t SampleCount = 0;
    double EffectiveRateHz = 0.0;
};

SignalLevels MeasureSignalLevels(const std::span<const double> samples) {
    if (samples.empty()) {
        return {};
    }
    double peak = 0.0;
    double sum_squares = 0.0;
    for (const double value : samples) {
        peak = std::max(peak, std::abs(value));
        sum_squares += value * value;
    }
    return {
        .Peak = peak,
        .Rms = std::sqrt(sum_squares / static_cast<double>(samples.size())),
    };
}

SourceSpanStats MeasureSourceSpan(const std::span<const double> times, const double from_time, const double to_time) {
    SourceSpanStats stats;
    double first_time = 0.0;
    double last_time = 0.0;
    for (const double time : times) {
        if (time < from_time) {
            continue;
        }
        if (time > to_time) {
            break;
        }
        if (stats.SampleCount == 0) {
            first_time = time;
        }
        last_time = time;
        ++stats.SampleCount;
    }
    if (stats.SampleCount >= 2 && last_time > first_time) {
        stats.EffectiveRateHz = static_cast<double>(stats.SampleCount - 1) / (last_time - first_time);
    }
    return stats;
}

double ComputeSampleTime(const double from_time, const std::size_t index, const int sample_rate_hz) {
    return from_time + static_cast<double>(index) / static_cast<double>(sample_rate_hz);
}

std::expected<void, std::string> ValidateTrace(const std::span<const double> times,
                                               const std::span<const double> values) {
    if (times.size() != values.size()) {
        return std::unexpected("The trace times and values must have the same length");
    }
    if (times.size() < 2) {
        return std::unexpected("The trace needs at least two points to export audio");
    }
    for (std::size_t index = 0; index < times.size(); ++index) {
        if (!std::isfinite(times[index]) || !std::isfinite(values[index])) {
            return std::unexpected("The trace contains a non-finite time or value");
        }
        if (index > 0 && times[index] < times[index - 1]) {
            return std::unexpected("The trace times must be non-decreasing");
        }
    }
    if (times.back() <= times.front()) {
        return std::unexpected("The trace must cover a positive time span");
    }
    return {};
}

std::expected<void, std::string> ValidateOptions(const WavExportOptions &options) {
    if (options.SampleRateHz <= 0) {
        return std::unexpected("The sample rate must be positive");
    }
    switch (options.Interpolation) {
    case WavInterpolation::LINEAR:
    case WavInterpolation::CUBIC:
        break;
    default:
        return std::unexpected("Unsupported WAV interpolation mode");
    }
    switch (options.ScalingMode) {
    case WavScalingMode::PEAK_NORMALIZE:
        if (!std::isfinite(options.TargetHeadroomDb) || options.TargetHeadroomDb > 0.0) {
            return std::unexpected("Target headroom must be finite and at most 0 dBFS");
        }
        return {};
    case WavScalingMode::FIXED_FULL_SCALE:
        if (!std::isfinite(options.FullScaleVoltage) || options.FullScaleVoltage <= 0.0) {
            return std::unexpected("Full-scale level must be finite and positive");
        }
        return {};
    default:
        return std::unexpected("Unsupported WAV scaling mode");
    }
}

std::expected<std::size_t, std::string>
ComputeSampleCount(const double from_time, const double to_time, const int sample_rate_hz) {
    if (!std::isfinite(from_time) || !std::isfinite(to_time) || to_time <= from_time) {
        return std::unexpected("The export time span must have finite endpoints with end > start");
    }
    const double approx_intervals = (to_time - from_time) * static_cast<double>(sample_rate_hz);
    if (!std::isfinite(approx_intervals) || approx_intervals < 0.0) {
        return std::unexpected("The export time span is invalid");
    }
    if (approx_intervals > static_cast<double>(MAX_WAV_EXPORT_SAMPLES)) {
        return std::unexpected(std::format("The exported WAV exceeds the {} sample limit", MAX_WAV_EXPORT_SAMPLES));
    }
    std::size_t count = static_cast<std::size_t>(std::floor(approx_intervals)) + 1;
    if (count > 1 && ComputeSampleTime(from_time, count - 1, sample_rate_hz) > to_time) {
        --count;
    }
    while (count <= MAX_WAV_EXPORT_SAMPLES && ComputeSampleTime(from_time, count, sample_rate_hz) <= to_time) {
        ++count;
    }
    if (count == 0 || count > MAX_WAV_EXPORT_SAMPLES) {
        return std::unexpected(std::format("The exported WAV exceeds the {} sample limit", MAX_WAV_EXPORT_SAMPLES));
    }
    return count;
}

bool HasDuplicateTimes(const std::span<const double> times) {
    for (std::size_t index = 1; index < times.size(); ++index) {
        if (times[index] == times[index - 1]) {
            return true;
        }
    }
    return false;
}

/**
 * @brief   Collapses consecutive identical timestamps by averaging their values so every knot interval has positive
 *          width.
 */
KnotSeries BuildKnotSeries(const std::span<const double> times, const std::span<const double> values) {
    KnotSeries knots;
    if (!HasDuplicateTimes(times)) {
        knots.Times = times;
        knots.Values = values;
        return knots;
    }
    knots.OwnedTimes.reserve(times.size());
    knots.OwnedValues.reserve(values.size());
    std::size_t index = 0;
    while (index < times.size()) {
        const double current_time = times[index];
        double sum = 0.0;
        std::size_t count = 0;
        while (index < times.size() && times[index] == current_time) {
            sum += values[index];
            ++count;
            ++index;
        }
        knots.OwnedTimes.push_back(current_time);
        knots.OwnedValues.push_back(sum / static_cast<double>(count));
    }
    knots.Times = knots.OwnedTimes;
    knots.Values = knots.OwnedValues;
    return knots;
}

double ComputeEndpointSlope(const double h_edge, const double h_next, const double d_edge, const double d_next) {
    double slope = ((2.0 * h_edge + h_next) * d_edge - h_edge * d_next) / (h_edge + h_next);
    if (slope == 0.0 || (slope > 0.0) != (d_edge > 0.0)) {
        return 0.0;
    }
    if ((d_edge > 0.0) != (d_next > 0.0) && std::abs(slope) > 3.0 * std::abs(d_edge)) {
        slope = 3.0 * d_edge;
    }
    return slope;
}

/**
 * @brief   Computes non-uniform PCHIP (monotone cubic Hermite) slopes so cubic resampling avoids overshoot.
 */
std::vector<double> ComputePchipSlopes(const std::span<const double> times, const std::span<const double> values) {
    const std::size_t count = times.size();
    std::vector<double> slopes(count, 0.0);
    if (count < 2) {
        return slopes;
    }
    if (count == 2) {
        const double secant = (values[1] - values[0]) / (times[1] - times[0]);
        slopes[0] = secant;
        slopes[1] = secant;
        return slopes;
    }

    const std::size_t segments = count - 1;
    std::vector<double> widths(segments);
    std::vector<double> deltas(segments);
    for (std::size_t index = 0; index < segments; ++index) {
        widths[index] = times[index + 1] - times[index];
        deltas[index] = (values[index + 1] - values[index]) / widths[index];
    }

    slopes[0] = ComputeEndpointSlope(widths[0], widths[1], deltas[0], deltas[1]);
    slopes[count - 1] =
        ComputeEndpointSlope(widths[segments - 1], widths[segments - 2], deltas[segments - 1], deltas[segments - 2]);
    for (std::size_t index = 1; index < segments; ++index) {
        const double prev_delta = deltas[index - 1];
        const double next_delta = deltas[index];
        if (prev_delta == 0.0 || next_delta == 0.0 || (prev_delta > 0.0) != (next_delta > 0.0)) {
            slopes[index] = 0.0;
            continue;
        }
        const double w1 = 2.0 * widths[index] + widths[index - 1];
        const double w2 = widths[index] + 2.0 * widths[index - 1];
        slopes[index] = (w1 + w2) / (w1 / prev_delta + w2 / next_delta);
    }
    return slopes;
}

double EvaluateLinear(const std::span<const double> times,
                      const std::span<const double> values,
                      const std::size_t segment,
                      const double time) {
    const double width = times[segment + 1] - times[segment];
    const double fraction = (time - times[segment]) / width;
    return values[segment] + fraction * (values[segment + 1] - values[segment]);
}

double EvaluateCubic(const std::span<const double> times,
                     const std::span<const double> values,
                     const std::span<const double> slopes,
                     const std::size_t segment,
                     const double time) {
    const double width = times[segment + 1] - times[segment];
    const double u = (time - times[segment]) / width;
    const double u2 = u * u;
    const double u3 = u2 * u;
    const double h00 = 2.0 * u3 - 3.0 * u2 + 1.0;
    const double h10 = u3 - 2.0 * u2 + u;
    const double h01 = -2.0 * u3 + 3.0 * u2;
    const double h11 = u3 - u2;
    return h00 * values[segment] + h10 * width * slopes[segment] + h01 * values[segment + 1]
         + h11 * width * slopes[segment + 1];
}

std::vector<double> ResampleUniform(const KnotSeries &knots,
                                    const double from_time,
                                    const std::size_t sample_count,
                                    const WavExportOptions &options) {
    const std::vector<double> slopes = options.Interpolation == WavInterpolation::CUBIC
                                         ? ComputePchipSlopes(knots.Times, knots.Values)
                                         : std::vector<double>{};
    std::vector<double> output;
    output.reserve(sample_count);
    const std::size_t last_segment = knots.Times.size() - 2;
    std::size_t segment = 0;

    for (std::size_t index = 0; index < sample_count; ++index) {
        const double target = std::clamp(ComputeSampleTime(from_time, index, options.SampleRateHz),
                                         knots.Times.front(),
                                         knots.Times.back());
        while (segment < last_segment && knots.Times[segment + 1] < target) {
            ++segment;
        }
        const double value = options.Interpolation == WavInterpolation::CUBIC
                               ? EvaluateCubic(knots.Times, knots.Values, slopes, segment, target)
                               : EvaluateLinear(knots.Times, knots.Values, segment, target);
        output.push_back(value);
    }
    return output;
}

double RemoveMean(std::vector<double> &samples) {
    double sum = 0.0;
    for (const double value : samples) {
        sum += value;
    }
    const double mean = sum / static_cast<double>(samples.size());
    for (double &value : samples) {
        value -= mean;
    }
    return mean;
}

ResampleStats
ScaleToFloat(const std::vector<double> &raw_samples, const WavExportOptions &options, std::vector<float> &output) {
    ResampleStats stats;
    output.reserve(raw_samples.size());

    if (options.ScalingMode == WavScalingMode::PEAK_NORMALIZE) {
        double peak = 0.0;
        for (const double value : raw_samples) {
            peak = std::max(peak, std::abs(value));
        }
        if (peak == 0.0) {
            stats.ScaleFactor = 0.0;
            output.assign(raw_samples.size(), 0.0f);
            return stats;
        }
        const double target_peak = std::pow(10.0, options.TargetHeadroomDb / DECIBELS_PER_AMPLITUDE_DECADE);
        stats.ScaleFactor = target_peak / peak;
        for (const double value : raw_samples) {
            output.push_back(static_cast<float>(std::clamp(value * stats.ScaleFactor, -1.0, 1.0)));
        }
        return stats;
    }

    stats.ScaleFactor = 1.0 / options.FullScaleVoltage;
    for (const double value : raw_samples) {
        const double scaled = value * stats.ScaleFactor;
        if (std::abs(scaled) > 1.0) {
            ++stats.ClippedSamples;
        }
        output.push_back(static_cast<float>(std::clamp(scaled, -1.0, 1.0)));
    }
    return stats;
}

void AppendFourCC(std::vector<std::byte> &bytes, const std::string_view id) {
    for (const char ch : id) {
        bytes.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
    }
}

void AppendU16LE(std::vector<std::byte> &bytes, const std::uint16_t value) {
    bytes.push_back(static_cast<std::byte>(value & 0xFFU));
    bytes.push_back(static_cast<std::byte>((value >> 8U) & 0xFFU));
}

void AppendU32LE(std::vector<std::byte> &bytes, const std::uint32_t value) {
    bytes.push_back(static_cast<std::byte>(value & 0xFFU));
    bytes.push_back(static_cast<std::byte>((value >> 8U) & 0xFFU));
    bytes.push_back(static_cast<std::byte>((value >> 16U) & 0xFFU));
    bytes.push_back(static_cast<std::byte>((value >> 24U) & 0xFFU));
}

std::expected<void, std::string> ValidateBufferForEncoding(const AudioBuffer &buffer, const WavBitDepth bit_depth) {
    if (buffer.SampleRateHz <= 0) {
        return std::unexpected("The audio buffer sample rate must be positive");
    }
    if (buffer.Samples.empty()) {
        return std::unexpected("The audio buffer has no samples to encode");
    }
    if (buffer.Samples.size() > MAX_WAV_EXPORT_SAMPLES) {
        return std::unexpected(std::format("The audio buffer exceeds the {} sample limit", MAX_WAV_EXPORT_SAMPLES));
    }
    switch (bit_depth) {
    case WavBitDepth::PCM_16:
    case WavBitDepth::FLOAT_32:
        break;
    default:
        return std::unexpected("Unsupported WAV bit depth");
    }
    for (const float sample : buffer.Samples) {
        if (!std::isfinite(sample)) {
            return std::unexpected("The audio buffer contains a non-finite sample");
        }
    }
    return {};
}

} // namespace

/**
 * @brief   Resamples a transient trace onto a uniform mono audio buffer in `[-1, 1]`.
 * @details Duplicate timestamps are collapsed by averaging their values before interpolation. Cubic mode uses
 *          monotone PCHIP slopes over the actual non-uniform intervals to avoid overshoot. When an impulse response is
 *          supplied, it is resampled to `options.SampleRateHz`, convolved after optional DC removal, and truncated to
 *          the original trace length before scaling so playback timing stays intact.
 * @param[in] times             Non-decreasing timestamps of the transient trace, in seconds.
 * @param[in] values            Trace samples matching `times`.
 * @param[in] from_time         Start of the uniform audio grid, in seconds.
 * @param[in] to_time           End of the uniform audio grid, in seconds.
 * @param[in] options           Sample rate, interpolation, DC-offset removal, and scaling settings.
 * @param[in] impulse_response  Optional cabinet/amp IR to convolve with the trace, or null to leave the trace dry.
 * @return  The normalized audio buffer, or an error message if the trace, span, options, or IR are invalid.
 */
std::expected<AudioBuffer, std::string> ResampleTraceToAudio(const std::span<const double> times,
                                                             const std::span<const double> values,
                                                             const double from_time,
                                                             const double to_time,
                                                             const WavExportOptions &options,
                                                             const ImpulseResponse *impulse_response) {
    if (const auto valid = ValidateTrace(times, values); !valid) {
        return std::unexpected(valid.error());
    }
    if (const auto valid = ValidateOptions(options); !valid) {
        return std::unexpected(valid.error());
    }
    const auto sample_count = ComputeSampleCount(from_time, to_time, options.SampleRateHz);
    if (!sample_count) {
        return std::unexpected(sample_count.error());
    }

    const SourceSpanStats source_stats = MeasureSourceSpan(times, from_time, to_time);
    const KnotSeries knots = BuildKnotSeries(times, values);
    std::vector<double> resampled = ResampleUniform(knots, from_time, *sample_count, options);
    const SignalLevels raw_pre_ir = MeasureSignalLevels(resampled);
    const double dc_removed = options.RemoveDcOffset ? RemoveMean(resampled) : 0.0;
    const SignalLevels pre_ir_ac = options.RemoveDcOffset ? MeasureSignalLevels(resampled) : raw_pre_ir;

    if (impulse_response != nullptr) {
        const auto resampled_ir = ResampleImpulseResponse(*impulse_response, options.SampleRateHz);
        if (!resampled_ir) {
            return std::unexpected(resampled_ir.error());
        }
        auto convolved = ConvolveLinear(resampled, resampled_ir->Samples);
        if (!convolved) {
            return std::unexpected(convolved.error());
        }
        convolved->resize(resampled.size());
        resampled = std::move(*convolved);
    }

    AudioBuffer buffer;
    buffer.SampleRateHz = options.SampleRateHz;
    const ResampleStats stats = ScaleToFloat(resampled, options, buffer.Samples);
    buffer.ScaleFactor = stats.ScaleFactor;
    buffer.DcOffsetRemoved = dc_removed;
    buffer.ClippedSamples = stats.ClippedSamples;
    buffer.RawPreIrPeak = raw_pre_ir.Peak;
    buffer.RawPreIrRms = raw_pre_ir.Rms;
    buffer.PreIrAcPeak = pre_ir_ac.Peak;
    buffer.PreIrAcRms = pre_ir_ac.Rms;
    buffer.SourceSampleCount = source_stats.SampleCount;
    buffer.SourceEffectiveRateHz = source_stats.EffectiveRateHz;
    return buffer;
}

/**
 * @brief   Encodes a normalized mono AudioBuffer into a little-endian RIFF/WAVE byte vector.
 * @param[in] buffer     Uniform mono audio buffer with finite samples in `[-1, 1]`.
 * @param[in] bit_depth  Target sample representation (16-bit signed PCM or 32-bit IEEE float).
 * @return  Complete RIFF/WAVE file bytes, or an error message if the buffer or bit depth is invalid.
 */
std::expected<std::vector<std::byte>, std::string> EncodeWav(const AudioBuffer &buffer, const WavBitDepth bit_depth) {
    if (const auto valid = ValidateBufferForEncoding(buffer, bit_depth); !valid) {
        return std::unexpected(valid.error());
    }

    const bool is_float = bit_depth == WavBitDepth::FLOAT_32;
    const std::size_t bytes_per_sample = is_float ? FLOAT32_BYTES_PER_SAMPLE : PCM16_BYTES_PER_SAMPLE;
    const std::uint64_t data_size_u64 =
        static_cast<std::uint64_t>(buffer.Samples.size()) * static_cast<std::uint64_t>(bytes_per_sample);
    if (data_size_u64 > static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max()) - RIFF_HEADER_BYTES) {
        return std::unexpected("The encoded WAV file exceeds the 4 GiB RIFF size limit");
    }

    const auto data_size = static_cast<std::uint32_t>(data_size_u64);
    const auto riff_size = static_cast<std::uint32_t>(RIFF_HEADER_BYTES - 8U + data_size);
    const auto sample_rate = static_cast<std::uint32_t>(buffer.SampleRateHz);
    const auto block_align = static_cast<std::uint16_t>(MONO_CHANNELS * bytes_per_sample);
    const std::uint32_t byte_rate = sample_rate * block_align;
    const auto bits_per_sample = static_cast<std::uint16_t>(bytes_per_sample * 8U);
    const std::uint16_t format_tag = is_float ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_PCM;

    std::vector<std::byte> bytes;
    bytes.reserve(RIFF_HEADER_BYTES + data_size);
    AppendFourCC(bytes, "RIFF");
    AppendU32LE(bytes, riff_size);
    AppendFourCC(bytes, "WAVE");
    AppendFourCC(bytes, "fmt ");
    AppendU32LE(bytes, FMT_CHUNK_SIZE);
    AppendU16LE(bytes, format_tag);
    AppendU16LE(bytes, MONO_CHANNELS);
    AppendU32LE(bytes, sample_rate);
    AppendU32LE(bytes, byte_rate);
    AppendU16LE(bytes, block_align);
    AppendU16LE(bytes, bits_per_sample);
    AppendFourCC(bytes, "data");
    AppendU32LE(bytes, data_size);

    for (const float sample : buffer.Samples) {
        const float clamped = std::clamp(sample, -1.0f, 1.0f);
        if (is_float) {
            AppendU32LE(bytes, std::bit_cast<std::uint32_t>(clamped));
        } else {
            const long quantized = std::lround(static_cast<double>(clamped) * PCM16_MAX_MAGNITUDE);
            const auto pcm = static_cast<std::int16_t>(std::clamp<long>(quantized,
                                                                        -static_cast<long>(PCM16_MAX_MAGNITUDE),
                                                                        static_cast<long>(PCM16_MAX_MAGNITUDE)));
            AppendU16LE(bytes, static_cast<std::uint16_t>(pcm));
        }
    }
    return bytes;
}

/**
 * @brief   Resamples a transient trace and encodes it directly as a mono RIFF/WAVE file.
 * @param[in] times             Non-decreasing timestamps of the transient trace, in seconds.
 * @param[in] values            Trace samples matching `times`.
 * @param[in] from_time         Start of the uniform audio grid, in seconds.
 * @param[in] to_time           End of the uniform audio grid, in seconds.
 * @param[in] options           Resampling, scaling, and encoding options.
 * @param[in] impulse_response  Optional cabinet/amp IR to convolve before scaling, or null to export dry.
 * @return  Encoded WAV bytes with export statistics, or an error message on invalid input.
 */
std::expected<WavExportResult, std::string> ExportTraceToWav(const std::span<const double> times,
                                                             const std::span<const double> values,
                                                             const double from_time,
                                                             const double to_time,
                                                             const WavExportOptions &options,
                                                             const ImpulseResponse *impulse_response) {
    const auto buffer = ResampleTraceToAudio(times, values, from_time, to_time, options, impulse_response);
    if (!buffer) {
        return std::unexpected(buffer.error());
    }
    auto bytes = EncodeWav(*buffer, options.BitDepth);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    return WavExportResult{
        .Bytes = std::move(*bytes),
        .SampleCount = buffer->Samples.size(),
        .ClippedSamples = buffer->ClippedSamples,
        .ScaleFactor = buffer->ScaleFactor,
        .DcOffsetRemoved = buffer->DcOffsetRemoved,
        .RawPreIrPeak = buffer->RawPreIrPeak,
        .RawPreIrRms = buffer->RawPreIrRms,
        .PreIrAcPeak = buffer->PreIrAcPeak,
        .PreIrAcRms = buffer->PreIrAcRms,
        .SourceSampleCount = buffer->SourceSampleCount,
        .SourceEffectiveRateHz = buffer->SourceEffectiveRateHz,
    };
}

} // namespace Core
