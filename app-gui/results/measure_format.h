/**
 * @file    measure_format.h
 * @brief   How a measured value is written: with a SPICE suffix, or with two fixed decimals for the units that read
 *          better that way.
 * @details Pure functions with no ImGui, so the tests run them.
 */

#ifndef IMCSIM_MEASURE_FORMAT_H
#define IMCSIM_MEASURE_FORMAT_H

#include <string>
#include <string_view>

namespace GUI {

// Units
bool IsFixedMeasureUnit(std::string_view unit);

// Formatting
std::string FormatQuantity(double value, std::string_view unit);
std::string FormatFixed(double value, std::string_view unit);
std::string FormatMeasureNumber(double value, std::string_view unit);
std::string FormatMeasureValue(double value, std::string_view unit);

} // namespace GUI

#endif // IMCSIM_MEASURE_FORMAT_H
