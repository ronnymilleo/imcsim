/**
 * @file    touchstone_format.h
 * @brief   What the Touchstone version 1 format says, shared by its reader and its writer: the frequency units, the
 *          number formats, the order of a two-port line and the ".sNp" extension.
 */

#ifndef IMCSIM_TOUCHSTONE_FORMAT_H
#define IMCSIM_TOUCHSTONE_FORMAT_H

#include <array>
#include <complex>
#include <optional>
#include <string>
#include <string_view>

namespace Core {

/**
 * @enum    TouchstoneFormat
 * @brief   How each complex value is written: real and imaginary parts, magnitude and angle, or decibels and angle.
 */
enum class TouchstoneFormat {
    REAL_IMAGINARY,
    MAGNITUDE_ANGLE,
    DECIBEL_ANGLE
};

/**
 * @enum    TouchstoneFrequencyUnit
 * @brief   The unit the frequencies of the file are written in.
 */
enum class TouchstoneFrequencyUnit {
    HZ,
    KHZ,
    MHZ,
    GHZ
};

/**
 * @struct  TouchstoneEntry
 * @brief   Row and column of an entry of the matrix, counted from 1.
 */
struct TouchstoneEntry {
    int Row = 1;
    int Column = 1;

    /**
     * @brief   Checks whether two TouchstoneEntry instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const TouchstoneEntry &) const = default;
};

/// Every unit and format, in the order the export popup lists them.
inline constexpr std::array<TouchstoneFrequencyUnit, 4> TOUCHSTONE_UNITS = {TouchstoneFrequencyUnit::HZ,
                                                                            TouchstoneFrequencyUnit::KHZ,
                                                                            TouchstoneFrequencyUnit::MHZ,
                                                                            TouchstoneFrequencyUnit::GHZ};
inline constexpr std::array<TouchstoneFormat, 3> TOUCHSTONE_FORMATS = {TouchstoneFormat::REAL_IMAGINARY,
                                                                       TouchstoneFormat::MAGNITUDE_ANGLE,
                                                                       TouchstoneFormat::DECIBEL_ANGLE};

// Frequency units
const char *GetTouchstoneUnitName(TouchstoneFrequencyUnit unit);
double GetTouchstoneHertzPerUnit(TouchstoneFrequencyUnit unit);
[[nodiscard]] std::optional<TouchstoneFrequencyUnit> ParseTouchstoneUnit(std::string_view name);

// Number formats
const char *GetTouchstoneFormatName(TouchstoneFormat format);
[[nodiscard]] std::optional<TouchstoneFormat> ParseTouchstoneFormat(std::string_view name);
std::array<double, 2> ToTouchstonePair(std::complex<double> value, TouchstoneFormat format);
std::complex<double> FromTouchstonePair(double first, double second, TouchstoneFormat format);

// Matrix order
TouchstoneEntry GetTouchstoneEntry(int port_count, int position);

// File names
std::string GetTouchstoneExtension(int port_count);
[[nodiscard]] std::optional<int> GetTouchstoneFilePortCount(std::string_view file_name);

} // namespace Core

#endif // IMCSIM_TOUCHSTONE_FORMAT_H
