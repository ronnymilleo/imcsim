/**
 * @file    pwl_import.cpp
 * @brief   Reads piecewise linear (PWL) source points from CSV tables and uncompressed WAV audio files.
 */

#include "circuit/pwl_import.h"

#include "circuit/wav_pwl.h"
#include "spice/spice_text.h"
#include "spice/spice_value.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace Core {

namespace {

constexpr std::string_view UTF8_BOM = "\xEF\xBB\xBF";

std::string_view TrimCell(std::string_view text) {
    text = Trim(text);
    if (text.size() >= 2 && text.front() == '"' && text.back() == '"') {
        text.remove_prefix(1);
        text.remove_suffix(1);
        text = Trim(text);
    }
    return text;
}

std::optional<char> FindCsvDelimiter(const std::string_view line) {
    for (const char delimiter : {',', ';', '\t'}) {
        if (line.find(delimiter) != std::string_view::npos) {
            return delimiter;
        }
    }
    return std::nullopt;
}

std::vector<std::string_view> SplitCsvColumns(const std::string_view line) {
    std::vector<std::string_view> columns;
    const std::optional<char> delimiter = FindCsvDelimiter(line);
    if (!delimiter) {
        std::size_t pos = 0;
        while (pos < line.size()) {
            while (pos < line.size() && std::isspace(static_cast<unsigned char>(line[pos])) != 0) {
                ++pos;
            }
            if (pos >= line.size()) {
                break;
            }
            const std::size_t start = pos;
            while (pos < line.size() && std::isspace(static_cast<unsigned char>(line[pos])) == 0) {
                ++pos;
            }
            columns.push_back(TrimCell(line.substr(start, pos - start)));
        }
        return columns;
    }

    std::size_t start = 0;
    bool in_quotes = false;
    for (std::size_t index = 0; index < line.size(); ++index) {
        if (line[index] == '"') {
            in_quotes = !in_quotes;
        } else if (!in_quotes && line[index] == *delimiter) {
            columns.push_back(TrimCell(line.substr(start, index - start)));
            start = index + 1;
        }
    }
    columns.push_back(TrimCell(line.substr(start)));
    return columns;
}

std::optional<PWLPoint> ParseCsvRow(const std::string_view line) {
    const std::vector<std::string_view> columns = SplitCsvColumns(line);
    if (columns.size() < 2) {
        return std::nullopt;
    }
    const std::optional<double> time = ParseValue(columns[0], "");
    const std::optional<double> value = ParseValue(columns[1], "");
    if (!time || !value || !std::isfinite(*time) || !std::isfinite(*value)) {
        return std::nullopt;
    }
    return PWLPoint{.Time = *time, .Value = *value};
}

bool IsCsvIgnoredLine(const std::string_view trimmed) {
    return trimmed.empty() || trimmed.starts_with('#') || trimmed.starts_with("//");
}

std::expected<void, std::string> AppendCsvRow(const std::string_view trimmed,
                                              const std::size_t line_number,
                                              bool &skipped_header,
                                              std::vector<PWLPoint> &points) {
    const std::optional<PWLPoint> point = ParseCsvRow(trimmed);
    if (!point) {
        if (points.empty() && !skipped_header) {
            skipped_header = true;
            return {};
        }
        return std::unexpected(std::format("Invalid time/value pair on line {}", line_number));
    }
    if (point->Time < 0.0) {
        return std::unexpected(std::format("Negative time on line {}", line_number));
    }
    if (!points.empty() && point->Time <= points.back().Time) {
        return std::unexpected(std::format("Times must strictly increase (line {})", line_number));
    }
    points.push_back(*point);
    return {};
}

std::string LowerExtension(const std::filesystem::path &path) {
    std::string ext = path.extension().string();
    std::ranges::transform(ext, ext.begin(), [](const unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return ext;
}

int GetReconstructionFactor(const WavReconstruction reconstruction) {
    switch (reconstruction) {
    case WavReconstruction::LINEAR:
        return 1;
    case WavReconstruction::BAND_LIMITED_4X:
        return WAV_BAND_LIMITED_FACTOR;
    default:
        return 0;
    }
}

} // namespace

/**
 * @brief   Parses time/value pairs from CSV or whitespace-delimited text into PWL points.
 * @details Skips empty lines, `#` or `//` comments, UTF-8 BOM, and at most one non-numeric header row. Supports
 *          comma, semicolon, tab, or space separators and SPICE scale suffixes on either column.
 * @param[in] text  CSV or table text to parse.
 * @return  The validated PWL points, or an error describing the line or constraint that failed.
 */
std::expected<std::vector<PWLPoint>, std::string> ParsePWLCSV(std::string_view text) {
    if (text.starts_with(UTF8_BOM)) {
        text.remove_prefix(UTF8_BOM.size());
    }

    std::vector<PWLPoint> points;
    bool skipped_header = false;
    std::size_t line_number = 0;
    std::size_t pos = 0;

    while (pos <= text.size()) {
        const std::size_t end = text.find('\n', pos);
        std::string_view line = end == std::string_view::npos ? text.substr(pos) : text.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        ++line_number;

        const std::string_view trimmed = Trim(line);
        if (!IsCsvIgnoredLine(trimmed)) {
            if (const auto status = AppendCsvRow(trimmed, line_number, skipped_header, points); !status) {
                return std::unexpected(status.error());
            }
        }
        if (end == std::string_view::npos) {
            break;
        }
        pos = end + 1;
    }

    if (points.size() < 2) {
        return std::unexpected("The CSV file needs at least two time/value points");
    }
    return points;
}

/**
 * @brief   Decodes an uncompressed PCM or IEEE-float WAV byte buffer into PWL points.
 * @details Multi-channel audio is averaged to mono, normalized to `[-1, 1]`, and scaled by `peak_amplitude`.
 * @param[in] bytes           Raw bytes of the RIFF/WAVE file.
 * @param[in] peak_amplitude  Full-scale amplitude multiplying the normalized samples.
 * @param[in] reconstruction  Rule for converting decoded frames to PWL points.
 * @return  The decoded PWL points starting at `t = 0`, or an error if the WAV is malformed or unsupported.
 */
std::expected<std::vector<PWLPoint>, std::string> ParsePWLWAV(const std::span<const std::byte> bytes,
                                                              const double peak_amplitude,
                                                              const WavReconstruction reconstruction) try {
    const int factor = GetReconstructionFactor(reconstruction);
    if (factor == 0) {
        return std::unexpected("Unsupported WAV reconstruction mode");
    }
    if (!std::isfinite(peak_amplitude) || peak_amplitude <= 0.0) {
        return std::unexpected("The WAV peak amplitude must be positive");
    }
    const auto decoded = DecodeWavBytes(bytes, GetWavPWLFrameLimit(factor));
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    return BuildWavPWLPoints(*decoded, peak_amplitude, factor);
} catch (const std::bad_alloc &) {
    return std::unexpected("Not enough memory for WAV import");
}

/**
 * @brief   Reads a CSV or whitespace-delimited file from disk into PWL points.
 * @param[in] path  Path to the CSV file.
 * @return  The parsed PWL points, or an error message.
 */
std::expected<std::vector<PWLPoint>, std::string> LoadPWLCSVFile(const std::filesystem::path &path) {
    const auto bytes = ReadBinaryFile(path);
    if (!bytes) {
        return std::unexpected(bytes.error());
    }
    const std::string_view text(reinterpret_cast<const char *>(bytes->data()), bytes->size());
    return ParsePWLCSV(text);
}

/**
 * @brief   Reads an uncompressed WAV audio file from disk into PWL points.
 * @param[in] path            Path to the WAV file.
 * @param[in] peak_amplitude  Full-scale amplitude multiplying the normalized samples.
 * @param[in] reconstruction  Rule for converting decoded frames to PWL points.
 * @return  The decoded PWL points, or an error message.
 */
std::expected<std::vector<PWLPoint>, std::string>
LoadPWLWAVFile(const std::filesystem::path &path, const double peak_amplitude, const WavReconstruction reconstruction) {
    auto imported = LoadPWLWAVFileWithMetadata(path, peak_amplitude, reconstruction);
    if (!imported) {
        return std::unexpected(imported.error());
    }
    return std::move(imported->Points);
}

/**
 * @brief   Reads an uncompressed WAV audio file from disk into PWL points along with its import metadata.
 * @param[in] path            Path to the WAV file.
 * @param[in] peak_amplitude  Full-scale amplitude multiplying the normalized samples.
 * @param[in] reconstruction  Rule for converting decoded frames to PWL points.
 * @return  Decoded PWL points, native sample rate, and applied peak scale, or an error message.
 */
std::expected<PwlWavImport, std::string> LoadPWLWAVFileWithMetadata(const std::filesystem::path &path,
                                                                    const double peak_amplitude,
                                                                    const WavReconstruction reconstruction) try {
    const int factor = GetReconstructionFactor(reconstruction);
    if (factor == 0) {
        return std::unexpected("Unsupported WAV reconstruction mode");
    }
    if (!std::isfinite(peak_amplitude) || peak_amplitude <= 0.0) {
        return std::unexpected("The WAV peak amplitude must be positive");
    }
    const auto decoded = DecodeWavFile(path, GetWavPWLFrameLimit(factor));
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    auto points = BuildWavPWLPoints(*decoded, peak_amplitude, factor);
    if (!points) {
        return std::unexpected(points.error());
    }
    return PwlWavImport{
        .Points = std::move(*points),
        .SampleRateHz = decoded->SampleRateHz,
        .PeakAmplitude = peak_amplitude,
        .Reconstruction = reconstruction,
    };
} catch (const std::bad_alloc &) {
    return std::unexpected("Not enough memory for WAV import");
} catch (const std::length_error &) {
    return std::unexpected("The WAV file is too large to read");
}

/**
 * @brief   Reads either a WAV file (by `.wav` extension) or a CSV/text table into PWL points.
 * @param[in] path                Path to the file.
 * @param[in] wav_peak_amplitude  Full-scale amplitude used when the file is a WAV recording.
 * @return  The imported PWL points, or an error message.
 */
std::expected<std::vector<PWLPoint>, std::string> LoadPWLFile(const std::filesystem::path &path,
                                                              const double wav_peak_amplitude) {
    if (LowerExtension(path) == ".wav") {
        return LoadPWLWAVFile(path, wav_peak_amplitude);
    }
    return LoadPWLCSVFile(path);
}

} // namespace Core
