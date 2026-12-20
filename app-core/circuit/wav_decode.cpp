/**
 * @file    wav_decode.cpp
 * @brief   Decodes uncompressed PCM and IEEE-float RIFF/WAVE audio files into normalized mono sample vectors.
 */

#include "circuit/wav_decode.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <format>
#include <fstream>
#include <limits>
#include <optional>
#include <string_view>

namespace Core {

namespace {

constexpr std::size_t RIFF_HEADER_SIZE = 12;
constexpr std::size_t CHUNK_HEADER_SIZE = 8;
constexpr std::size_t FMT_MIN_SIZE = 16;
constexpr std::size_t FMT_EXTENSIBLE_SIZE = 40;
constexpr std::uint16_t WAVE_FORMAT_PCM = 1;
constexpr std::uint16_t WAVE_FORMAT_IEEE_FLOAT = 3;
constexpr std::uint16_t WAVE_FORMAT_EXTENSIBLE = 0xFFFE;

/// Common 12-byte tail of Microsoft KSDATAFORMAT_SUBTYPE_PCM and KSDATAFORMAT_SUBTYPE_IEEE_FLOAT GUIDs.
constexpr std::array<std::uint8_t, 12> WAVE_EXTENSIBLE_GUID_TAIL =
    {0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71};
constexpr std::array<std::uint16_t, 4> SUPPORTED_PCM_BITS = {8, 16, 24, 32};
constexpr std::array<std::uint16_t, 2> SUPPORTED_FLOAT_BITS = {32, 64};

enum class AudioSampleFormat {
    PCM,
    IEEE_FLOAT
};

struct WavFormat {
    AudioSampleFormat Format = AudioSampleFormat::PCM;
    std::uint16_t Channels = 0;
    std::uint32_t SampleRate = 0;
    std::uint16_t BitsPerSample = 0;
};

struct WavChunks {
    WavFormat Format;
    std::span<const std::byte> Data;
};

std::uint16_t ReadU16LE(const std::span<const std::byte> data, const std::size_t offset) {
    const auto b0 = std::to_integer<std::uint16_t>(data[offset]);
    const auto b1 = std::to_integer<std::uint16_t>(data[offset + 1]);
    return static_cast<std::uint16_t>(b0 | (b1 << 8U));
}

std::uint32_t ReadU32LE(const std::span<const std::byte> data, const std::size_t offset) {
    const auto b0 = std::to_integer<std::uint32_t>(data[offset]);
    const auto b1 = std::to_integer<std::uint32_t>(data[offset + 1]);
    const auto b2 = std::to_integer<std::uint32_t>(data[offset + 2]);
    const auto b3 = std::to_integer<std::uint32_t>(data[offset + 3]);
    return b0 | (b1 << 8U) | (b2 << 16U) | (b3 << 24U);
}

std::uint64_t ReadU64LE(const std::span<const std::byte> data, const std::size_t offset) {
    const std::uint64_t lo = ReadU32LE(data, offset);
    const std::uint64_t hi = ReadU32LE(data, offset + 4);
    return lo | (hi << 32U);
}

std::string_view FourCC(const std::span<const std::byte> data, const std::size_t offset) {
    return {reinterpret_cast<const char *>(data.data() + offset), 4};
}

std::expected<std::uint16_t, std::string> ResolveExtensibleFormat(const std::span<const std::byte> chunk) {
    if (chunk.size() < FMT_EXTENSIBLE_SIZE) {
        return std::unexpected("The extensible WAV fmt chunk is truncated");
    }
    const auto matches_tail = std::ranges::equal(chunk.subspan(28, WAVE_EXTENSIBLE_GUID_TAIL.size()),
                                                 WAVE_EXTENSIBLE_GUID_TAIL,
                                                 [](const std::byte raw, const std::uint8_t expected) {
                                                     return std::to_integer<std::uint8_t>(raw) == expected;
                                                 });
    if (!matches_tail) {
        return std::unexpected("Unsupported WAV extensible subformat");
    }
    const std::uint32_t subformat = ReadU32LE(chunk, 24);
    if (subformat != WAVE_FORMAT_PCM && subformat != WAVE_FORMAT_IEEE_FLOAT) {
        return std::unexpected("Only uncompressed PCM or IEEE float WAV files are supported");
    }
    return static_cast<std::uint16_t>(subformat);
}

std::expected<AudioSampleFormat, std::string> ResolveSampleFormat(const std::uint16_t format_code,
                                                                  const std::uint16_t bits_per_sample) {
    if (format_code == WAVE_FORMAT_PCM) {
        if (!std::ranges::contains(SUPPORTED_PCM_BITS, bits_per_sample)) {
            return std::unexpected(std::format("Unsupported PCM bit depth: {} bits", bits_per_sample));
        }
        return AudioSampleFormat::PCM;
    }
    if (format_code == WAVE_FORMAT_IEEE_FLOAT) {
        if (!std::ranges::contains(SUPPORTED_FLOAT_BITS, bits_per_sample)) {
            return std::unexpected(std::format("Unsupported IEEE float bit depth: {} bits", bits_per_sample));
        }
        return AudioSampleFormat::IEEE_FLOAT;
    }
    return std::unexpected("Only uncompressed PCM or IEEE float WAV files are supported");
}

std::expected<WavFormat, std::string> ParseFmtChunk(const std::span<const std::byte> chunk) {
    if (chunk.size() < FMT_MIN_SIZE) {
        return std::unexpected("The WAV fmt chunk is truncated");
    }
    std::uint16_t format_code = ReadU16LE(chunk, 0);
    if (format_code == WAVE_FORMAT_EXTENSIBLE) {
        const auto resolved = ResolveExtensibleFormat(chunk);
        if (!resolved) {
            return std::unexpected(resolved.error());
        }
        format_code = *resolved;
    }
    const std::uint16_t channels = ReadU16LE(chunk, 2);
    const std::uint32_t sample_rate = ReadU32LE(chunk, 4);
    const std::uint16_t bits_per_sample = ReadU16LE(chunk, 14);
    if (channels == 0 || sample_rate == 0
        || sample_rate > static_cast<std::uint32_t>(std::numeric_limits<int>::max())) {
        return std::unexpected("The WAV file has an invalid channel count or sample rate");
    }
    const auto sample_format = ResolveSampleFormat(format_code, bits_per_sample);
    if (!sample_format) {
        return std::unexpected(sample_format.error());
    }
    return WavFormat{
        .Format = *sample_format,
        .Channels = channels,
        .SampleRate = sample_rate,
        .BitsPerSample = bits_per_sample,
    };
}

std::expected<double, std::string>
DecodeSample(const std::span<const std::byte> data, const std::size_t offset, const WavFormat &format) {
    if (format.Format == AudioSampleFormat::PCM) {
        switch (format.BitsPerSample) {
        case 8: {
            const auto sample = std::to_integer<std::uint8_t>(data[offset]);
            return (static_cast<double>(sample) - 128.0) / 128.0;
        }
        case 16: {
            const auto sample = static_cast<std::int16_t>(ReadU16LE(data, offset));
            return static_cast<double>(sample) / 32768.0;
        }
        case 24: {
            const auto b0 = std::to_integer<std::uint32_t>(data[offset]);
            const auto b1 = std::to_integer<std::uint32_t>(data[offset + 1]);
            const auto b2 = std::to_integer<std::uint32_t>(data[offset + 2]);
            std::uint32_t raw = b0 | (b1 << 8U) | (b2 << 16U);
            if ((raw & 0x800000U) != 0U) {
                raw |= 0xFF000000U;
            }
            return static_cast<double>(static_cast<std::int32_t>(raw)) / 8388608.0;
        }
        case 32: {
            const auto sample = static_cast<std::int32_t>(ReadU32LE(data, offset));
            return static_cast<double>(sample) / 2147483648.0;
        }
        default:
            return std::unexpected("Unsupported PCM bit depth");
        }
    }

    if (format.BitsPerSample == 32) {
        const float sample = std::bit_cast<float>(ReadU32LE(data, offset));
        if (!std::isfinite(sample)) {
            return std::unexpected("The WAV file contains a non-finite sample");
        }
        return static_cast<double>(sample);
    }
    if (format.BitsPerSample == 64) {
        const double sample = std::bit_cast<double>(ReadU64LE(data, offset));
        if (!std::isfinite(sample)) {
            return std::unexpected("The WAV file contains a non-finite sample");
        }
        return sample;
    }
    return std::unexpected("Unsupported IEEE float bit depth");
}

std::expected<void, std::string> ProcessWavChunk(const std::string_view id,
                                                 const std::span<const std::byte> payload,
                                                 std::optional<WavFormat> &format,
                                                 std::optional<std::span<const std::byte>> &data_chunk) {
    if (id == "fmt ") {
        const auto parsed = ParseFmtChunk(payload);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        format = *parsed;
    } else if (id == "data" && !data_chunk) {
        data_chunk = payload;
    }
    return {};
}

std::expected<WavChunks, std::string> ExtractWavChunks(const std::span<const std::byte> bytes) {
    if (bytes.size() < RIFF_HEADER_SIZE || FourCC(bytes, 0) != "RIFF" || FourCC(bytes, 8) != "WAVE") {
        return std::unexpected("Not a valid RIFF/WAVE file");
    }
    std::optional<WavFormat> format;
    std::optional<std::span<const std::byte>> data_chunk;
    std::size_t offset = RIFF_HEADER_SIZE;

    while (offset + CHUNK_HEADER_SIZE <= bytes.size()) {
        const std::string_view id = FourCC(bytes, offset);
        const std::uint32_t chunk_size = ReadU32LE(bytes, offset + 4);
        const std::size_t payload_offset = offset + CHUNK_HEADER_SIZE;
        if (chunk_size > bytes.size() - payload_offset) {
            return std::unexpected("The WAV file ends inside a chunk");
        }
        if (const auto status = ProcessWavChunk(id, bytes.subspan(payload_offset, chunk_size), format, data_chunk);
            !status) {
            return std::unexpected(status.error());
        }
        const std::size_t padding = (chunk_size % 2U != 0U) ? 1U : 0U;
        if (bytes.size() - payload_offset - chunk_size < padding) {
            break;
        }
        offset = payload_offset + chunk_size + padding;
    }

    if (!format) {
        return std::unexpected("The WAV file has no fmt chunk");
    }
    if (!data_chunk) {
        return std::unexpected("The WAV file has no data chunk");
    }
    return WavChunks{.Format = *format, .Data = *data_chunk};
}

} // namespace

/**
 * @brief   Reads the entire contents of a file into a byte vector.
 * @param[in] path  Path to the file to read.
 * @return  The raw file bytes, or an error message if opening or reading fails.
 */
std::expected<std::vector<std::byte>, std::string> ReadBinaryFile(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        return std::unexpected(std::format("Could not open '{}'", path.string()));
    }
    const std::streamsize size = file.tellg();
    if (size < 0) {
        return std::unexpected(std::format("Could not read '{}'", path.string()));
    }
    std::vector<std::byte> buffer(static_cast<std::size_t>(size));
    file.seekg(0);
    if (size > 0 && !file.read(reinterpret_cast<char *>(buffer.data()), size)) {
        return std::unexpected(std::format("Could not read '{}'", path.string()));
    }
    return buffer;
}

/**
 * @brief   Decodes an uncompressed PCM or IEEE-float RIFF/WAVE byte buffer into mono-averaged samples.
 * @details Supports 8/16/24/32-bit PCM, 32/64-bit IEEE float, and WAVE_FORMAT_EXTENSIBLE wrappers. Multi-channel
 *          audio is averaged to mono without altering overall amplitude.
 * @param[in] bytes       Raw bytes of the RIFF/WAVE file.
 * @param[in] max_frames  Maximum permitted number of audio frames.
 * @param[in] min_frames  Minimum required number of audio frames.
 * @return  The decoded metadata and mono samples, or an error if the buffer is malformed or unsupported.
 */
std::expected<DecodedWav, std::string>
DecodeWavBytes(const std::span<const std::byte> bytes, const std::size_t max_frames, const std::size_t min_frames) {
    const auto chunks = ExtractWavChunks(bytes);
    if (!chunks) {
        return std::unexpected(chunks.error());
    }
    const WavFormat &format = chunks->Format;
    const std::span<const std::byte> data = chunks->Data;
    const std::size_t bytes_per_sample = format.BitsPerSample / 8U;
    const std::size_t frame_bytes = bytes_per_sample * format.Channels;
    const std::size_t frames = data.size() / frame_bytes;
    if (frames < min_frames) {
        return std::unexpected(min_frames == 1
                                   ? "The WAV file contains no audio frames"
                                   : std::format("The WAV file needs at least {} audio frames", min_frames));
    }
    if (frames > max_frames) {
        return std::unexpected(
            std::format("The WAV file exceeds the {} sample limit ({} samples)", max_frames, frames));
    }

    DecodedWav decoded{
        .SampleRateHz = static_cast<int>(format.SampleRate),
        .Channels = format.Channels,
        .BitsPerSample = format.BitsPerSample,
        .Samples = {},
    };
    decoded.Samples.reserve(frames);
    for (std::size_t frame = 0; frame < frames; ++frame) {
        double sum = 0.0;
        const std::size_t frame_offset = frame * frame_bytes;
        for (std::uint16_t ch = 0; ch < format.Channels; ++ch) {
            const auto sample = DecodeSample(data, frame_offset + ch * bytes_per_sample, format);
            if (!sample) {
                return std::unexpected(sample.error());
            }
            sum += *sample;
        }
        decoded.Samples.push_back(sum / static_cast<double>(format.Channels));
    }
    return decoded;
}

/**
 * @brief   Reads and decodes an uncompressed PCM or IEEE-float RIFF/WAVE file from disk.
 * @param[in] path        Path to the WAV file.
 * @param[in] max_frames  Maximum permitted number of audio frames.
 * @param[in] min_frames  Minimum required number of audio frames.
 * @return  The decoded metadata and mono samples, or an error message on failure.
 */
std::expected<DecodedWav, std::string>
DecodeWavFile(const std::filesystem::path &path, const std::size_t max_frames, const std::size_t min_frames) {
    const auto bytes = ReadBinaryFile(path);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    return DecodeWavBytes(*bytes, max_frames, min_frames);
}

} // namespace Core
