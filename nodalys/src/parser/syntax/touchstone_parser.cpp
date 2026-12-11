/**
 * @file    touchstone_parser.cpp
 * @brief   Reads S-parameters from Touchstone version 1 files (.s1p, .s2p, .sNp) and parses port counts from filenames.
 */

#include "parser/syntax/touchstone_parser.h"

#include "parser/syntax/spice_text.h"
#include "text/text_case.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <complex>
#include <cstddef>
#include <format>
#include <numbers>
#include <system_error>
#include <utility>
#include <vector>

namespace Nodalys {

namespace {

constexpr int MAX_FILE_PORTS = 99;
constexpr std::size_t MAX_TOUCHSTONE_POINTS = 100'000;
/// Only two-port Touchstone version 1 files may append noise parameters after the S-parameter table.
constexpr int PORTS_WITH_NOISE_DATA = 2;
constexpr std::size_t NOISE_NUMBERS_PER_POINT = 5;
constexpr double DEFAULT_REFERENCE_OHMS = 50.0;
constexpr double DEGREES_TO_RADIANS = std::numbers::pi / 180.0;
constexpr double DECIBELS_PER_DECADE = 20.0;

enum class TouchstoneFrequencyUnit {
    HZ,
    KHZ,
    MHZ,
    GHZ
};

enum class TouchstoneFormat {
    REAL_IMAGINARY,
    MAGNITUDE_ANGLE,
    DECIBEL_ANGLE
};

enum class PointFrequencyAction {
    ACCEPT,
    STOP_BEFORE_NOISE
};

struct UnitTraits {
    TouchstoneFrequencyUnit Unit;
    std::string_view Name;
    double HertzPerUnit;
};

struct FormatTraits {
    TouchstoneFormat Format;
    std::string_view Code;
};

struct OptionLine {
    TouchstoneFrequencyUnit Unit = TouchstoneFrequencyUnit::GHZ;
    TouchstoneFormat Format = TouchstoneFormat::MAGNITUDE_ANGLE;
    double ReferenceOhms = DEFAULT_REFERENCE_OHMS;
};

struct FileNumber {
    double Value = 0.0;
    int Line = 0;
};

struct FileContents {
    OptionLine Options;
    std::vector<FileNumber> Numbers;
};

constexpr auto UNIT_TRAITS = std::to_array<UnitTraits>({
    {.Unit = TouchstoneFrequencyUnit::HZ, .Name = "HZ", .HertzPerUnit = 1.0},
    {.Unit = TouchstoneFrequencyUnit::KHZ, .Name = "KHZ", .HertzPerUnit = 1e3},
    {.Unit = TouchstoneFrequencyUnit::MHZ, .Name = "MHZ", .HertzPerUnit = 1e6},
    {.Unit = TouchstoneFrequencyUnit::GHZ, .Name = "GHZ", .HertzPerUnit = 1e9},
});

constexpr auto FORMAT_TRAITS = std::to_array<FormatTraits>({
    {.Format = TouchstoneFormat::REAL_IMAGINARY, .Code = "RI"},
    {.Format = TouchstoneFormat::MAGNITUDE_ANGLE, .Code = "MA"},
    {.Format = TouchstoneFormat::DECIBEL_ANGLE, .Code = "DB"},
});

std::vector<std::string_view> SplitLines(const std::string_view text) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find('\n', start);
        lines.push_back(text.substr(start, end == std::string_view::npos ? end : end - start));
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }
    return lines;
}

std::vector<std::string_view> SplitWords(const std::string_view line) {
    std::vector<std::string_view> words;
    std::size_t index = 0;
    while (index < line.size()) {
        while (index < line.size() && std::isspace(static_cast<unsigned char>(line[index])) != 0) {
            ++index;
        }
        const std::size_t start = index;
        while (index < line.size() && std::isspace(static_cast<unsigned char>(line[index])) == 0) {
            ++index;
        }
        if (index > start) {
            words.push_back(line.substr(start, index - start));
        }
    }
    return words;
}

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

double GetHertzPerUnit(const TouchstoneFrequencyUnit unit) {
    const auto traits = std::ranges::find(UNIT_TRAITS, unit, &UnitTraits::Unit);
    return traits != UNIT_TRAITS.end() ? traits->HertzPerUnit : 1.0;
}

std::optional<TouchstoneFrequencyUnit> ParseUnit(const std::string_view word) {
    const auto traits = std::ranges::find(UNIT_TRAITS, word, &UnitTraits::Name);
    return traits != UNIT_TRAITS.end() ? std::optional(traits->Unit) : std::nullopt;
}

std::optional<TouchstoneFormat> ParseFormat(const std::string_view word) {
    const auto traits = std::ranges::find(FORMAT_TRAITS, word, &FormatTraits::Code);
    return traits != FORMAT_TRAITS.end() ? std::optional(traits->Format) : std::nullopt;
}

std::complex<double> FromTouchstonePair(const double first, const double second, const TouchstoneFormat format) {
    switch (format) {
    case TouchstoneFormat::MAGNITUDE_ANGLE: {
        const double radians = second * DEGREES_TO_RADIANS;
        return {first * std::cos(radians), first * std::sin(radians)};
    }
    case TouchstoneFormat::DECIBEL_ANGLE: {
        const double magnitude = std::pow(10.0, first / DECIBELS_PER_DECADE);
        const double radians = second * DEGREES_TO_RADIANS;
        return {magnitude * std::cos(radians), magnitude * std::sin(radians)};
    }
    case TouchstoneFormat::REAL_IMAGINARY:
    default:
        return {first, second};
    }
}

std::pair<int, int> GetEntryCoordinates(const int port_count, const int position) {
    const int major = position / port_count + 1;
    const int minor = position % port_count + 1;
    // Two-port Touchstone version 1 writes S11 S21 S12 S22 (column-major); all other sizes are row-major
    if (port_count == PORTS_WITH_NOISE_DATA) {
        return {minor, major};
    }
    return {major, minor};
}

std::expected<bool, std::string>
ReadOption(const std::string_view word, const std::string_view next, OptionLine &options) {
    if (const std::optional<TouchstoneFrequencyUnit> unit = ParseUnit(word)) {
        options.Unit = *unit;
        return false;
    }
    if (const std::optional<TouchstoneFormat> format = ParseFormat(word)) {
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

std::expected<OptionLine, std::string> ParseOptionLine(const std::string_view line, const int line_number) {
    const std::string upper = ToUpper(line.substr(1));
    const std::vector<std::string_view> words = SplitWords(upper);
    OptionLine options;
    for (std::size_t index = 0; index < words.size(); ++index) {
        const std::string_view next = index + 1 < words.size() ? words[index + 1] : std::string_view();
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

std::expected<FileContents, std::string> ReadContents(const std::string_view text) {
    FileContents contents;
    bool has_options = false;
    const std::vector<std::string_view> lines = SplitLines(text);
    for (std::size_t index = 0; index < lines.size(); ++index) {
        const int line_number = static_cast<int>(index) + 1;
        const std::string_view line = TrimSpaces(StripComment(lines[index]));
        if (line.empty()) {
            continue;
        }
        if (line.starts_with('[')) {
            return std::unexpected(
                std::format("Line {}: keywords in brackets belong to Touchstone 2.0, and only version 1 files are read",
                            line_number));
        }
        if (line.starts_with('#')) {
            if (!has_options) {
                const std::expected<OptionLine, std::string> options = ParseOptionLine(line, line_number);
                if (!options) {
                    return std::unexpected(options.error());
                }
                contents.Options = *options;
                has_options = true;
            }
            continue;
        }
        for (const std::string_view word : SplitWords(line)) {
            const std::optional<double> value = ParseNumber(word);
            if (!value) {
                return std::unexpected(std::format("Line {}: \"{}\" is not a number", line_number, word));
            }
            contents.Numbers.push_back({.Value = *value, .Line = line_number});
        }
    }
    return contents;
}

bool IsTrailingNoiseBlock(const std::vector<FileNumber> &numbers,
                          const std::size_t start,
                          const double hertz_per_unit) {
    const std::size_t remaining = numbers.size() - start;
    if (remaining == 0 || remaining % NOISE_NUMBERS_PER_POINT != 0) {
        return false;
    }
    std::optional<double> previous_hz;
    for (std::size_t index = start; index < numbers.size(); index += NOISE_NUMBERS_PER_POINT) {
        const double frequency_hz = numbers[index].Value * hertz_per_unit;
        if (!std::isfinite(frequency_hz) || frequency_hz < 0.0 || (previous_hz && frequency_hz <= *previous_hz)) {
            return false;
        }
        previous_hz = frequency_hz;
    }
    return true;
}

std::expected<SParameterPoint, std::string> ReadPoint(const std::vector<FileNumber> &numbers,
                                                      const std::size_t start,
                                                      const int port_count,
                                                      const OptionLine &options) {
    const auto ports = static_cast<std::size_t>(port_count);
    SParameterPoint point{.FrequencyHz = numbers[start].Value * GetHertzPerUnit(options.Unit), .Matrix = {}};
    point.Matrix.resize(ports * ports);
    for (int position = 0; position < port_count * port_count; ++position) {
        const std::size_t pair = start + 1 + 2 * static_cast<std::size_t>(position);
        const std::complex<double> value =
            FromTouchstonePair(numbers[pair].Value, numbers[pair + 1].Value, options.Format);
        if (!std::isfinite(value.real()) || !std::isfinite(value.imag())) {
            return std::unexpected(
                std::format("Line {}: S-parameter value overflows to a non-finite number", numbers[pair].Line));
        }
        const auto [row, column] = GetEntryCoordinates(port_count, position);
        const auto index = static_cast<std::size_t>((row - 1) * port_count + column - 1);
        point.Matrix[index] = value;
    }
    return point;
}

std::expected<PointFrequencyAction, std::string> CheckPointFrequency(const std::vector<FileNumber> &numbers,
                                                                     const std::size_t start,
                                                                     const int port_count,
                                                                     const double hertz_per_unit,
                                                                     const std::vector<SParameterPoint> &points) {
    const double frequency_hz = numbers[start].Value * hertz_per_unit;
    if (!std::isfinite(frequency_hz)) {
        return std::unexpected(std::format("Line {}: the frequency is not a finite number", numbers[start].Line));
    }
    if (frequency_hz < 0.0) {
        return std::unexpected(std::format("Line {}: the frequency is negative", numbers[start].Line));
    }
    if (!points.empty() && frequency_hz <= points.back().FrequencyHz) {
        if (port_count == PORTS_WITH_NOISE_DATA && IsTrailingNoiseBlock(numbers, start, hertz_per_unit)) {
            return PointFrequencyAction::STOP_BEFORE_NOISE;
        }
        return std::unexpected(std::format("Line {}: the frequencies do not increase", numbers[start].Line));
    }
    return PointFrequencyAction::ACCEPT;
}

std::expected<std::vector<SParameterPoint>, std::string> ReadPoints(const FileContents &contents,
                                                                    const int port_count) {
    const std::vector<FileNumber> &numbers = contents.Numbers;
    const auto numbers_per_point = static_cast<std::size_t>(1 + 2 * port_count * port_count);
    const double hertz_per_unit = GetHertzPerUnit(contents.Options.Unit);
    std::vector<SParameterPoint> points;
    for (std::size_t start = 0; start < numbers.size(); start += numbers_per_point) {
        const auto action = CheckPointFrequency(numbers, start, port_count, hertz_per_unit, points);
        if (!action) {
            return std::unexpected(action.error());
        }
        if (*action == PointFrequencyAction::STOP_BEFORE_NOISE) {
            break;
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
        std::expected<SParameterPoint, std::string> point = ReadPoint(numbers, start, port_count, contents.Options);
        if (!point) {
            return std::unexpected(point.error());
        }
        points.push_back(std::move(*point));
    }
    if (points.empty()) {
        return std::unexpected("The file has no S-parameters");
    }
    return points;
}

} // namespace

/**
 * @brief   Reads the port count encoded in a Touchstone file extension such as `.s1p`, `.s2p`, or `.s4p`.
 * @param[in] file_name  File name or path to inspect.
 * @return  Port count in `1..99` when the extension matches `.sNp` (case-insensitive), or empty otherwise.
 */
std::optional<int> GetTouchstoneFilePortCount(const std::string_view file_name) {
    const std::size_t slash = file_name.find_last_of("/\\");
    const std::string_view base = slash == std::string_view::npos ? file_name : file_name.substr(slash + 1);
    const std::size_t dot = base.rfind('.');
    if (dot == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string extension = ToLower(base.substr(dot + 1));
    if (extension.size() < 3 || !extension.starts_with('s') || !extension.ends_with('p')) {
        return std::nullopt;
    }
    const std::string_view digits = std::string_view(extension).substr(1, extension.size() - 2);
    int ports = 0;
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), ports);
    if (error != std::errc{} || end != digits.data() + digits.size() || ports < 1 || ports > MAX_FILE_PORTS) {
        return std::nullopt;
    }
    return ports;
}

/**
 * @brief   Parses S-parameters from Touchstone version 1 text into an `SParameterBlockParameters` table.
 * @param[in] text        Full contents of the Touchstone v1 file.
 * @param[in] port_count  Number of ports of the network (`>= 1`).
 * @return  Parsed reference impedance and row-major scattering matrices at strictly increasing frequencies in Hertz,
 *          or an error message naming the line and cause on failure.
 */
std::expected<SParameterBlockParameters, std::string> ParseTouchstone(const std::string_view text,
                                                                      const int port_count) {
    if (port_count < 1) {
        return std::unexpected("An S-parameter Touchstone file needs at least one port");
    }
    const std::expected<FileContents, std::string> contents = ReadContents(text);
    if (!contents) {
        return std::unexpected(contents.error());
    }
    std::expected<std::vector<SParameterPoint>, std::string> points = ReadPoints(*contents, port_count);
    if (!points) {
        return std::unexpected(points.error());
    }
    return SParameterBlockParameters{.ReferenceOhms = contents->Options.ReferenceOhms, .Points = std::move(*points)};
}

} // namespace Nodalys
