/**
 * @file    spice_value.cpp
 * @brief   Reads and writes component values with scale suffixes, such as "4.7k" or "100n".
 */

#include "spice/spice_value.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <format>

namespace Core {

namespace {

/**
 * @struct  ScaleSuffix
 * @brief   A scale suffix as the user types it, the same suffix as SPICE reads it, and its factor.
 * @details The user side is case sensitive (M is mega, m is milli). SPICE ignores case and reads M as milli,
 *          so mega must be written "Meg" in netlists.
 */
struct ScaleSuffix {
    std::string_view Text;
    std::string_view SpiceText;
    double Factor;
};

/// Ordered from largest to smallest so formatting can pick the first one that fits.
constexpr auto SUFFIXES = std::to_array<ScaleSuffix>({
    {"T", "T", 1e12},
    {"G", "G", 1e9},
    {"M", "Meg", 1e6},
    {"k", "k", 1e3},
    {"", "", 1.0},
    {"m", "m", 1e-3},
    {"u", "u", 1e-6},
    {"n", "n", 1e-9},
    {"p", "p", 1e-12},
    {"f", "f", 1e-15},
});

/// The micro sign, as typed on many keyboards, encoded in UTF-8.
constexpr std::string_view MICRO_SIGN = "\xC2\xB5";

std::string_view Trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
        text.remove_suffix(1);
    }
    return text;
}

/**
 * @brief   Such a value would read like "9.9e-05f" with the smallest suffix, so it is written in exponent notation
 *          instead.
 */
bool IsBelowSuffixes(const double value) {
    return std::abs(value) < SUFFIXES.back().Factor;
}

/// Significant digits of a formatted value: enough for a reading, few enough to scan.
constexpr int SIGNIFICANT_DIGITS = 4;

/**
 * @brief   Rounds a value to the significant digits it is written with, before its suffix is chosen, so 0.99999 reads
 *          "1" and not "1000m".
 */
double RoundToSignificant(const double value) {
    if (value == 0.0 || !std::isfinite(value)) {
        return value;
    }
    const double exponent = std::floor(std::log10(std::abs(value)));
    const double step = std::pow(10.0, exponent - (SIGNIFICANT_DIGITS - 1));
    return std::round(value / step) * step;
}

const ScaleSuffix &ChooseSuffix(const double value) {
    const double magnitude = std::abs(value);
    for (const ScaleSuffix &suffix : SUFFIXES) {
        if (magnitude >= suffix.Factor) {
            return suffix;
        }
    }
    return SUFFIXES.back();
}

} // namespace

/**
 * @brief   Parses a value typed by the user.
 * @param[in] text  A number, optionally followed by a case-sensitive scale suffix (T, G, M, k, m, u or the
 *                  micro sign, n, p, f) and then optionally by the unit, such as "4.7k", "1M" or "100nF". A
 *                  whole number may also put its decimals after the suffix, as resistor codes do: "4k7" is 4.7k.
 * @param[in] unit  The only unit accepted after the suffix, such as "Ohm"; anything else makes the text invalid,
 *                  so a wrong-case suffix like "10K" is rejected instead of silently read as 10.
 * @return  The value, or no value when the text is not valid.
 */
std::optional<double> ParseValue(const std::string_view text, const std::string_view unit) {
    const std::string_view trimmed = Trim(text);
    double number = 0.0;
    const auto [rest_begin, error] = std::from_chars(trimmed.data(), trimmed.data() + trimmed.size(), number);
    if (error != std::errc{} || !std::isfinite(number)) {
        return std::nullopt;
    }

    const auto number_length = static_cast<std::size_t>(rest_begin - trimmed.data());
    const std::string_view number_text = trimmed.substr(0, number_length);
    std::string_view rest = trimmed.substr(number_length);
    double factor = 1.0;
    bool has_suffix = true;
    if (rest.starts_with(MICRO_SIGN)) {
        factor = 1e-6;
        rest.remove_prefix(MICRO_SIGN.size());
    } else {
        has_suffix = false;
        for (const ScaleSuffix &suffix : SUFFIXES) {
            // Every text starts with the empty suffix, which stands for no scaling
            if (!suffix.Text.empty() && rest.starts_with(suffix.Text)) {
                factor = suffix.Factor;
                rest.remove_prefix(suffix.Text.size());
                has_suffix = true;
                break;
            }
        }
    }

    // Decimals after the suffix, as in "4k7", only follow a whole number, so "4.7k7" stays invalid
    const std::size_t decimals_end = rest.find_first_not_of("0123456789");
    const std::string_view decimals = rest.substr(0, decimals_end);
    if (has_suffix && !decimals.empty() && number_text.find_first_not_of("-0123456789") == std::string_view::npos) {
        double digits = 0.0;
        std::from_chars(decimals.data(), decimals.data() + decimals.size(), digits);
        const double fraction = digits / std::pow(10.0, static_cast<double>(decimals.size()));
        number += number_text.starts_with('-') ? -fraction : fraction;
        rest.remove_prefix(decimals.size());
    }

    if (!rest.empty() && rest != unit) {
        return std::nullopt;
    }
    return number * factor;
}

/**
 * @brief   Formats a value for the user, with the suffix that keeps the number between 1 and 1000.
 * @param[in] value  Value to format.
 * @return  Text such as "4.7k", "1M" or "100n", with up to four significant digits, or exponent notation such as
 *          "9.9e-20" below the femto range. ParseValue() reads it back.
 */
std::string FormatValue(const double value) {
    if (value == 0.0) {
        return "0";
    }
    if (IsBelowSuffixes(value)) {
        return std::format("{:.4g}", value);
    }
    const ScaleSuffix &suffix = ChooseSuffix(RoundToSignificant(value));
    return std::format("{:.4g}{}", value / suffix.Factor, suffix.Text);
}

/**
 * @brief   Formats a value for a SPICE netlist.
 * @param[in] value  Value to format.
 * @return  A round-tripping number with an engineering suffix when scaling is lossless.
 * @note    SPICE reads "M" as milli, so mega is written "Meg".
 */
std::string FormatSpiceValue(const double value) {
    const ScaleSuffix &suffix = ChooseSuffix(value);
    const std::string plain = std::format("{}", value);
    if (suffix.SpiceText.empty() || IsBelowSuffixes(value)) {
        return plain;
    }
    // Scaling can lose a bit even when every digit of the mantissa is written
    const double scaled = value / suffix.Factor;
    if (std::abs(scaled) >= 1e3 || scaled * suffix.Factor != value) {
        return plain;
    }
    std::string mantissa = std::format("{}", scaled);
    if (mantissa.size() > plain.size()) {
        return plain;
    }
    mantissa += suffix.SpiceText;
    return mantissa;
}

/**
 * @brief   Formats a value with a fixed number of decimals, for readouts such as decibels and degrees.
 * @param[in] value     Value to format.
 * @param[in] decimals  Digits after the decimal point.
 * @return  Text such as "-3.01"; a negative value that rounds to zero reads "0.00", never "-0.00".
 */
std::string FormatFixed(const double value, const int decimals) {
    std::string text = std::format("{:.{}f}", value, decimals);
    if (text.starts_with('-') && text.find_first_not_of("-0.") == std::string::npos) {
        text.erase(0, 1);
    }
    return text;
}

/**
 * @brief   Formats a measured value with four significant digits, trailing zeros included, so the readings of a table
 *          line up and compare at a glance.
 * @param[in] value  Value to format.
 * @return  Text such as "1.000", "862.2m" or "27.50k"; "0" for zero, and exponent notation such as "9.900e-20" below
 *          the femto range. ParseValue() reads it back.
 */
std::string FormatMeasurement(const double value) {
    if (value == 0.0) {
        return "0";
    }
    if (IsBelowSuffixes(value)) {
        return std::format("{:.{}e}", value, SIGNIFICANT_DIGITS - 1);
    }
    const double rounded = RoundToSignificant(value);
    const ScaleSuffix &suffix = ChooseSuffix(rounded);
    const double scaled = rounded / suffix.Factor;
    // One to three digits sit before the point, so the rest of the four go after it
    const int integer_digits = static_cast<int>(std::floor(std::log10(std::abs(scaled)))) + 1;
    const int decimals = std::max(0, SIGNIFICANT_DIGITS - integer_digits);
    return std::format("{:.{}f}{}", scaled, decimals, suffix.Text);
}

} // namespace Core
