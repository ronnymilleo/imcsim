/**
 * @file    decibels.cpp
 * @brief   Converts power ratios to decibels and back, and powers in dBm to milliwatts and back.
 */

#include "circuit/decibels.h"

#include <cmath>

namespace Core {

namespace {

/// Decibels per decade of a power ratio.
constexpr double DECIBELS_PER_DECADE = 10.0;

} // namespace

/**
 * @brief   Converts a power ratio to decibels, \f$10 \log_{10} r\f$; a power in milliwatts gives dBm.
 * @param[in] power_ratio  Ratio of two powers, above zero.
 * @return  The ratio in decibels; minus infinity for a ratio of zero.
 */
double DecibelsFromPowerRatio(const double power_ratio) {
    return DECIBELS_PER_DECADE * std::log10(power_ratio);
}

/**
 * @brief   Converts decibels to a power ratio, \f$10^{d/10}\f$; a power in dBm gives milliwatts.
 * @param[in] decibels  Ratio in decibels.
 * @return  The power ratio.
 */
double PowerRatioFromDecibels(const double decibels) {
    return std::pow(10.0, decibels / DECIBELS_PER_DECADE);
}

} // namespace Core
