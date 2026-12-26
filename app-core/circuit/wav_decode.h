/**
 * @file    wav_decode.h
 * @brief   Decodes uncompressed PCM and IEEE-float RIFF/WAVE audio files into normalized mono sample vectors.
 */

#ifndef IMCSIM_WAV_DECODE_H
#define IMCSIM_WAV_DECODE_H

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace Core {

/// Largest number of frames accepted from a WAV file, avoiding unbounded memory use on very long recordings.
inline constexpr std::size_t MAX_WAV_SAMPLES = 10'000'000;

/**
 * @struct  DecodedWav
 * @brief   Metadata and mono-averaged normalized sample data decoded from a RIFF/WAVE file.
 */
struct DecodedWav {
    int SampleRateHz = 0;            ///< Sample rate in hertz.
    std::uint16_t Channels = 0;      ///< Original channel count before averaging to mono.
    std::uint16_t BitsPerSample = 0; ///< Bit depth per sample inside the source file.
    std::vector<double> Samples;     ///< Mono-averaged samples normalized to `[-1, 1]` for PCM.
};

// File I/O
[[nodiscard]] std::expected<std::vector<std::byte>, std::string> ReadBinaryFile(const std::filesystem::path &path);

// Decoding
[[nodiscard]] std::expected<DecodedWav, std::string>
DecodeWavBytes(std::span<const std::byte> bytes, std::size_t max_frames = MAX_WAV_SAMPLES, std::size_t min_frames = 2);
[[nodiscard]] std::expected<DecodedWav, std::string>
DecodeWavFile(const std::filesystem::path &path, std::size_t max_frames = MAX_WAV_SAMPLES, std::size_t min_frames = 2);

} // namespace Core

#endif // IMCSIM_WAV_DECODE_H
