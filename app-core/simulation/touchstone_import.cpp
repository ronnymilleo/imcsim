/**
 * @file    touchstone_import.cpp
 * @brief   Reads the S-parameters of a one-port or two-port network from a Touchstone version 1 file (.s1p, .s2p).
 */

#include "simulation/touchstone_import.h"

#include "simulation/touchstone_format.h"
#include "spice/spice_text.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <complex>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace Core {

namespace {

/// The only network whose file may add noise parameters after its S-parameters, as version 1 allows.
constexpr int PORTS_WITH_NOISE_DATA = 2;

/**
 * @struct  OptionLine
 * @brief   What the option line says, with the defaults of the format for what it leaves out.
 */
struct OptionLine {
    TouchstoneFrequencyUnit Unit = TouchstoneFrequencyUnit::GHZ;
    TouchstoneFormat Format = TouchstoneFormat::MAGNITUDE_ANGLE;
    double ReferenceOhms = 50.0;
};

/**
 * @struct  FileNumber
 * @brief   One number of the data, with the line it is on, so a problem names the line.
 */
struct FileNumber {
    double Value = 0.0;
    int Line = 0;
};

/**
 * @struct  FileContents
 * @brief   The option line and the numbers of the data, in file order.
 */
struct FileContents {
    OptionLine Options;
    std::vector<FileNumber> Numbers;
};

/**
 * @brief   Reads a number such as "1.5", "-3E-2" or "+0.25"; nothing for anything else.
 */
std::optional<double> ParseNumber(std::string_view text) {
    if (text.starts_with('+')) {
        text.remove_prefix(1);
    }
    double value = 0.0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size() || !std::isfinite(value)) {
        return std::nullopt;
    }
    return value;
}

std::string_view StripComment(const std::string_view line) {
    return line.substr(0, line.find('!'));
}

/**
 * @brief   Reads one word of the option line into the options.
 * @param[in]     word     The word, in capitals.
 * @param[in]     next     The word after it, which "R" takes as its impedance; empty at the end of the line.
 * @param[in,out] options  Options that receive what the word says.
 * @return  True when the word was "R" and used the next word too, or why the word cannot be read.
 */
std::expected<bool, std::string> ReadOption(const std::string &word, const std::string &next, OptionLine &options) {
    if (const std::optional<TouchstoneFrequencyUnit> unit = ParseTouchstoneUnit(word)) {
        options.Unit = *unit;
        return false;
    }
    if (const std::optional<TouchstoneFormat> format = ParseTouchstoneFormat(word)) {
        options.Format = *format;
        return false;
    }
    if (word == "S") {
        return false;
    }
    if (word == "Y" || word == "Z" || word == "H" || word == "G") {
        return std::unexpected(std::format("it holds {}-parameters, and only S-parameter files are read", word));
    }
    if (word == "R") {
        const std::optional<double> ohms = ParseNumber(next);
        if (!ohms || *ohms <= 0.0) {
            return std::unexpected("the reference impedance after R is not a positive number");
        }
        options.ReferenceOhms = *ohms;
        return true;
    }
    return std::unexpected(std::format("\"{}\" is not a frequency unit, S, MA, DB, RI or R", word));
}

/**
 * @brief   Reads the option line, the words after "#".
 */
std::expected<OptionLine, std::string> ParseOptionLine(const std::string_view line, const int line_number) {
    const std::vector<std::string> words = SplitWords(ToUpper(line.substr(1)));
    OptionLine options;
    for (std::size_t index = 0; index < words.size(); ++index) {
        const std::string next = index + 1 < words.size() ? words[index + 1] : std::string();
        const std::expected<bool, std::string> read = ReadOption(words[index], next, options);
        if (!read) {
            return std::unexpected(std::format("Line {}: {}", line_number, read.error()));
        }
        if (*read) {
            ++index;
        }
    }
    return options;
}

/**
 * @brief   Splits the file into its option line and the numbers of its data, leaving the comments out.
 * @details Only the first option line counts, as the format says; any later one is skipped.
 */
std::expected<FileContents, std::string> ReadContents(const std::string_view text) {
    FileContents contents;
    bool has_options = false;
    const std::vector<std::string> lines = SplitLines(text);
    for (std::size_t index = 0; index < lines.size(); ++index) {
        const int line_number = static_cast<int>(index) + 1;
        const std::string_view line = Trim(StripComment(lines[index]));
        if (line.starts_with('[')) {
            return std::unexpected(
                std::format("Line {}: keywords in brackets belong to Touchstone 2.0, and only version 1 files are read",
                            line_number));
        }
        if (line.starts_with('#')) {
            if (!has_options) {
                const auto options = ParseOptionLine(line, line_number);
                if (!options) {
                    return std::unexpected(options.error());
                }
                contents.Options = *options;
                has_options = true;
            }
            continue;
        }
        for (const std::string &word : SplitWords(line)) {
            const std::optional<double> value = ParseNumber(word);
            if (!value) {
                return std::unexpected(std::format("Line {}: \"{}\" is not a number", line_number, word));
            }
            contents.Numbers.push_back({.Value = *value, .Line = line_number});
        }
    }
    return contents;
}

/**
 * @brief   Reads the matrix of one frequency, which starts at a number of the data.
 * @details GetTouchstoneEntry() gives the entry of each pair; the matrix is stored row by row.
 */
SParameterPoint ReadPoint(const std::vector<FileNumber> &numbers,
                          const std::size_t start,
                          const int port_count,
                          const OptionLine &options) {
    const auto ports = static_cast<std::size_t>(port_count);
    SParameterPoint point{.FrequencyHz = numbers[start].Value * GetTouchstoneHertzPerUnit(options.Unit), .Matrix = {}};
    point.Matrix.resize(ports * ports);
    for (int position = 0; position < port_count * port_count; ++position) {
        const std::size_t pair = start + 1 + 2 * static_cast<std::size_t>(position);
        const TouchstoneEntry entry = GetTouchstoneEntry(port_count, position);
        const auto index = static_cast<std::size_t>((entry.Row - 1) * port_count + entry.Column - 1);
        point.Matrix[index] = FromTouchstonePair(numbers[pair].Value, numbers[pair + 1].Value, options.Format);
    }
    return point;
}

/**
 * @brief   Reads the matrices of the data, frequency after frequency.
 * @details A frequency that does not increase ends the S-parameters of a two-port, since the noise parameters that
 *          may follow start again from a lower frequency; anywhere else it is an error.
 */
std::expected<std::vector<SParameterPoint>, std::string> ReadPoints(const FileContents &contents,
                                                                    const int port_count) {
    const std::vector<FileNumber> &numbers = contents.Numbers;
    const auto numbers_per_point = static_cast<std::size_t>(1 + 2 * port_count * port_count);
    std::vector<SParameterPoint> points;
    for (std::size_t start = 0; start < numbers.size(); start += numbers_per_point) {
        const double frequency_hz = numbers[start].Value * GetTouchstoneHertzPerUnit(contents.Options.Unit);
        if (!points.empty() && frequency_hz <= points.back().FrequencyHz) {
            if (port_count == PORTS_WITH_NOISE_DATA) {
                break;
            }
            return std::unexpected(std::format("Line {}: the frequencies do not increase", numbers[start].Line));
        }
        if (frequency_hz < 0.0) {
            return std::unexpected(std::format("Line {}: the frequency is negative", numbers[start].Line));
        }
        if (numbers.size() - start < numbers_per_point) {
            return std::unexpected(std::format("Line {}: the last frequency has {} numbers, and a {}-port needs {}",
                                               numbers[start].Line,
                                               numbers.size() - start,
                                               port_count,
                                               numbers_per_point));
        }
        if (points.size() == MAX_TOUCHSTONE_POINTS) {
            return std::unexpected(std::format("The file has more than {} frequencies", MAX_TOUCHSTONE_POINTS));
        }
        points.push_back(ReadPoint(numbers, start, port_count, contents.Options));
    }
    if (points.empty()) {
        return std::unexpected("The file has no S-parameters");
    }
    return points;
}

} // namespace

/**
 * @brief   Reads the S-parameters of a Touchstone version 1 file.
 * @param[in] text        Contents of the file.
 * @param[in] port_count  Ports of the network, which the extension of the file gives: 1 or 2.
 * @return  The reference impedance and one matrix per frequency, in hertz and row by row, or why the file cannot be
 *          read, naming the line: Y-, Z-, H- or G-parameters, a word that is not a number, frequencies that do not
 *          increase, a frequency with numbers missing, or no data at all.
 */
std::expected<TouchstoneData, std::string> ParseTouchstone(const std::string_view text, const int port_count) {
    const std::expected<FileContents, std::string> contents = ReadContents(text);
    if (!contents) {
        return std::unexpected(contents.error());
    }
    std::expected<std::vector<SParameterPoint>, std::string> points = ReadPoints(*contents, port_count);
    if (!points) {
        return std::unexpected(points.error());
    }
    return TouchstoneData{.ReferenceOhms = contents->Options.ReferenceOhms, .Points = std::move(*points)};
}

} // namespace Core
