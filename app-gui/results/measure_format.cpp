/**
 * @file    measure_format.cpp
 * @brief   How a measured value is written: with a SPICE suffix, or with two fixed decimals for the units that read
 *          better that way.
 */

#include "results/measure_format.h"

#include "spice/spice_value.h"
#include <format>

namespace GUI {

namespace {

/// Decimals of a value written with fixed decimals, such as "-3.01dB".
constexpr int FIXED_DECIMALS = 2;

} // namespace

/**
 * @brief   Checks whether a measurement unit reads best with two fixed decimals instead of SPICE suffixes.
 * @param[in] unit  Unit string such as "dB", "°" or "%".
 * @return  True for decibels, degrees and percentages.
 */
bool IsFixedMeasureUnit(const std::string_view unit) {
    return unit == "dB" || unit == "°" || unit == "%";
}

/**
 * @brief   Writes a measured value with four significant digits, a SPICE suffix and its unit, such as "4.700kOhm".
 * @param[in] value  Numeric quantity to format.
 * @param[in] unit   Unit suffix appended after the SPICE scale prefix; empty for none.
 * @return  Formatted measurement string with unit.
 */
std::string FormatQuantity(const double value, const std::string_view unit) {
    return std::format("{}{}", Core::FormatMeasurement(value), unit);
}

/**
 * @brief   Writes a value with two decimals and its unit: decibels and degrees read better with fixed decimals than
 *          with SPICE suffixes, which would show 500m dB.
 * @param[in] value  Numeric value to format.
 * @param[in] unit   Unit suffix appended directly after the two-decimal number; empty for none.
 * @return  Fixed two-decimal string with unit.
 */
std::string FormatFixed(const double value, const std::string_view unit) {
    return std::format("{}{}", Core::FormatFixed(value, FIXED_DECIMALS), unit);
}

/**
 * @brief   Writes the number of a measured value the way its unit reads best, without the unit, for a table that gives
 *          the unit in a column of its own.
 * @param[in] value  Numeric value to format.
 * @param[in] unit   Unit of the value, which picks the way; empty for a dimensionless ratio.
 * @return  Such as "-3.01" for decibels or "4.700k" for volts.
 */
std::string FormatMeasureNumber(const double value, const std::string_view unit) {
    return IsFixedMeasureUnit(unit) ? FormatFixed(value, "") : FormatQuantity(value, "");
}

/**
 * @brief   Writes a measured value the way its unit reads best: two fixed decimals for decibels, degrees and
 *          percentages, a SPICE suffix for the others.
 * @param[in] value  Numeric value to format.
 * @param[in] unit   Unit of the value, which picks the way and is appended to the number; empty for a dimensionless
 *                   ratio.
 * @return  Such as "-3.01dB", "4.700kV" or "1.500".
 */
std::string FormatMeasureValue(const double value, const std::string_view unit) {
    return FormatMeasureNumber(value, unit) + std::string(unit);
}

} // namespace GUI
