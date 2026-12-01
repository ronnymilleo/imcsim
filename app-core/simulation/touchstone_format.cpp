/**
 * @file    touchstone_format.cpp
 * @brief   What the Touchstone version 1 format says, shared by its reader and its writer: the frequency units, the
 *          number formats, the order of a two-port line and the ".sNp" extension.
 */

#include "simulation/touchstone_format.h"

#include "simulation/s_parameters.h"
#include "spice/spice_text.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <numbers>
#include <system_error>

namespace Core {

namespace {

constexpr double DEGREES_TO_RADIANS = std::numbers::pi / 180.0;
/// Decibels of a magnitude, as the DB format writes it: \f$20 \log_{10} |S|\f$.
constexpr double DECIBELS_PER_DECADE = 20.0;
/// The most ports the extension ".sNp" of a version 1 file is read with.
constexpr int MAX_FILE_PORTS = 99;
/// Ports whose matrix a version 1 file writes in the column order S11 S21 S12 S22 instead of row by row.
constexpr int PORTS_IN_COLUMN_ORDER = 2;

/**
 * @struct  UnitTraits
 * @brief   How a frequency unit is written and how many hertz it is.
 */
struct UnitTraits {
    TouchstoneFrequencyUnit Unit;
    const char *Name; ///< As the writer writes it; the reader takes it in any case.
    double HertzPerUnit;
};

/**
 * @struct  FormatTraits
 * @brief   The code a number format is written with on the option line.
 */
struct FormatTraits {
    TouchstoneFormat Format;
    const char *Code;
};

constexpr auto UNIT_TRAITS = std::to_array<UnitTraits>({
    {.Unit = TouchstoneFrequencyUnit::HZ, .Name = "Hz", .HertzPerUnit = 1.0},
    {.Unit = TouchstoneFrequencyUnit::KHZ, .Name = "kHz", .HertzPerUnit = 1e3},
    {.Unit = TouchstoneFrequencyUnit::MHZ, .Name = "MHz", .HertzPerUnit = 1e6},
    {.Unit = TouchstoneFrequencyUnit::GHZ, .Name = "GHz", .HertzPerUnit = 1e9},
});

constexpr auto FORMAT_TRAITS = std::to_array<FormatTraits>({
    {.Format = TouchstoneFormat::REAL_IMAGINARY, .Code = "RI"},
    {.Format = TouchstoneFormat::MAGNITUDE_ANGLE, .Code = "MA"},
    {.Format = TouchstoneFormat::DECIBEL_ANGLE, .Code = "DB"},
});

/**
 * @brief   The traits of a unit; Hz for a value outside the enumeration.
 */
const UnitTraits &GetUnitTraits(const TouchstoneFrequencyUnit unit) {
    const auto traits = std::ranges::find(UNIT_TRAITS, unit, &UnitTraits::Unit);
    return traits != UNIT_TRAITS.end() ? *traits : UNIT_TRAITS.front();
}

/**
 * @brief   The traits of a format; RI for a value outside the enumeration.
 */
const FormatTraits &GetFormatTraits(const TouchstoneFormat format) {
    const auto traits = std::ranges::find(FORMAT_TRAITS, format, &FormatTraits::Format);
    return traits != FORMAT_TRAITS.end() ? *traits : FORMAT_TRAITS.front();
}

} // namespace

/**
 * @brief   Names a frequency unit as the option line writes it.
 * @param[in] unit  Unit of the frequencies.
 * @return  "Hz", "kHz", "MHz" or "GHz".
 */
const char *GetTouchstoneUnitName(const TouchstoneFrequencyUnit unit) {
    return GetUnitTraits(unit).Name;
}

/**
 * @brief   Tells how many hertz a frequency unit is.
 * @param[in] unit  Unit of the frequencies.
 * @return  1, 1e3, 1e6 or 1e9.
 */
double GetTouchstoneHertzPerUnit(const TouchstoneFrequencyUnit unit) {
    return GetUnitTraits(unit).HertzPerUnit;
}

/**
 * @brief   Reads a frequency unit of the option line, in any case.
 * @param[in] name  Such as "GHz" or "MHZ".
 * @return  The unit, or nothing for a word that is not one.
 */
std::optional<TouchstoneFrequencyUnit> ParseTouchstoneUnit(const std::string_view name) {
    const std::string upper = ToUpper(name);
    const auto traits =
        std::ranges::find_if(UNIT_TRAITS, [&upper](const UnitTraits &unit) { return ToUpper(unit.Name) == upper; });
    return traits != UNIT_TRAITS.end() ? std::optional(traits->Unit) : std::nullopt;
}

/**
 * @brief   Names a number format with the code of the option line.
 * @param[in] format  Format of the values.
 * @return  "RI", "MA" or "DB".
 */
const char *GetTouchstoneFormatName(const TouchstoneFormat format) {
    return GetFormatTraits(format).Code;
}

/**
 * @brief   Reads a number format code of the option line, in any case.
 * @param[in] name  Such as "MA" or "ri".
 * @return  The format, or nothing for a word that is not one.
 */
std::optional<TouchstoneFormat> ParseTouchstoneFormat(const std::string_view name) {
    const std::string upper = ToUpper(name);
    const auto traits =
        std::ranges::find_if(FORMAT_TRAITS, [&upper](const FormatTraits &format) { return format.Code == upper; });
    return traits != FORMAT_TRAITS.end() ? std::optional(traits->Format) : std::nullopt;
}

/**
 * @brief   Gives the two numbers a value is written as.
 * @param[in] value   Complex value.
 * @param[in] format  Format of the file.
 * @return  The real and imaginary parts, the magnitude and the angle in degrees, or the decibels and the angle.
 */
std::array<double, 2> ToTouchstonePair(const std::complex<double> value, const TouchstoneFormat format) {
    switch (format) {
    case TouchstoneFormat::MAGNITUDE_ANGLE:
        return {std::abs(value), ToDegrees(value)};
    case TouchstoneFormat::DECIBEL_ANGLE:
        return {ToDecibels(value), ToDegrees(value)};
    case TouchstoneFormat::REAL_IMAGINARY:
    default:
        return {value.real(), value.imag()};
    }
}

/**
 * @brief   Reads the value two numbers of the file stand for, the inverse of ToTouchstonePair().
 * @param[in] first   Real part, magnitude or decibels.
 * @param[in] second  Imaginary part or angle in degrees.
 * @param[in] format  Format of the file.
 * @return  The complex value.
 */
std::complex<double> FromTouchstonePair(const double first, const double second, const TouchstoneFormat format) {
    switch (format) {
    case TouchstoneFormat::MAGNITUDE_ANGLE:
        return std::polar(first, second * DEGREES_TO_RADIANS);
    case TouchstoneFormat::DECIBEL_ANGLE:
        return std::polar(std::pow(10.0, first / DECIBELS_PER_DECADE), second * DEGREES_TO_RADIANS);
    case TouchstoneFormat::REAL_IMAGINARY:
    default:
        return {first, second};
    }
}

/**
 * @brief   Tells which entry of the matrix a position of a frequency holds, after the frequency itself.
 * @param[in] port_count  Ports of the network.
 * @param[in] position    Position of the pair of numbers, from 0.
 * @return  The entry: a two-port is written column by column, S11 S21 S12 S22, and any other matrix row by row.
 */
TouchstoneEntry GetTouchstoneEntry(const int port_count, const int position) {
    const int major = position / port_count + 1;
    const int minor = position % port_count + 1;
    if (port_count == PORTS_IN_COLUMN_ORDER) {
        return {.Row = minor, .Column = major};
    }
    return {.Row = major, .Column = minor};
}

/**
 * @brief   Gives the extension of a Touchstone file, which counts the ports.
 * @param[in] port_count  Number of ports.
 * @return  ".s2p" for two ports, ".s3p" for three, and so on.
 */
std::string GetTouchstoneExtension(const int port_count) {
    return std::format(".s{}p", port_count);
}

/**
 * @brief   Tells how many ports a Touchstone file has from its name, as its extension counts them.
 * @param[in] file_name  Name or path of the file, such as "filter.s2p".
 * @return  1 for ".s1p", 2 for ".s2p" and so on, in either case; nothing for another extension.
 */
std::optional<int> GetTouchstoneFilePortCount(const std::string_view file_name) {
    const std::size_t dot = file_name.rfind('.');
    if (dot == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string extension = ToLower(file_name.substr(dot + 1));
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

} // namespace Core
