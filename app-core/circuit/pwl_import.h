/**
 * @file    pwl_import.h
 * @brief   Reads piecewise linear (PWL) source points from CSV tables and uncompressed WAV audio files.
 */

#ifndef IMCSIM_PWL_IMPORT_H
#define IMCSIM_PWL_IMPORT_H

#include "circuit/components/source.h"
#include "circuit/wav_decode.h"
#include <cstddef>
#include <expected>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Core {

/**
 * @struct  PwlWavImport
 * @brief   PWL points decoded from a WAV file together with the import scaling and native sample rate.
 */
struct PwlWavImport {
    std::vector<PWLPoint> Points;
    int SampleRateHz = 0;
    double PeakAmplitude = 1.0;
};

// Parsing from memory
[[nodiscard]] std::expected<std::vector<PWLPoint>, std::string> ParsePWLCSV(std::string_view text);
[[nodiscard]] std::expected<std::vector<PWLPoint>, std::string> ParsePWLWAV(std::span<const std::byte> bytes,
                                                                            double peak_amplitude = 1.0);

// Loading from disk
[[nodiscard]] std::expected<std::vector<PWLPoint>, std::string> LoadPWLCSVFile(const std::filesystem::path &path);
[[nodiscard]] std::expected<std::vector<PWLPoint>, std::string> LoadPWLWAVFile(const std::filesystem::path &path,
                                                                               double peak_amplitude = 1.0);
[[nodiscard]] std::expected<PwlWavImport, std::string> LoadPWLWAVFileWithMetadata(const std::filesystem::path &path,
                                                                                  double peak_amplitude = 1.0);
[[nodiscard]] std::expected<std::vector<PWLPoint>, std::string> LoadPWLFile(const std::filesystem::path &path,
                                                                            double wav_peak_amplitude = 1.0);

} // namespace Core

#endif // IMCSIM_PWL_IMPORT_H
