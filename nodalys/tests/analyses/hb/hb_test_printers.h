/**
 * @file    hb_test_printers.h
 * @brief   Catch2 string formatters for two-tone harmonic balance types.
 */

#ifndef NODALYS_HB_TEST_PRINTERS_H
#define NODALYS_HB_TEST_PRINTERS_H

#include "analyses/hb/hb_mixing.h"
#include "nodalys/results.h"
#include <catch2/catch_tostring.hpp>
#include <format>
#include <string>

/**
 * @struct  Catch::StringMaker<Nodalys::MixingProduct>
 * @brief   Formats a mixing product order pair for Catch2 failure messages.
 */
template <>
struct Catch::StringMaker<Nodalys::MixingProduct> {
    /**
     * @brief   Formats a mixing product as `(m1, m2)`.
     * @param[in] value  Mixing product to format.
     * @return  Order pair text.
     */
    static std::string convert(const Nodalys::MixingProduct &value) { // NOLINT(readability-identifier-naming)
        return std::format("({}, {})", value.Tone1Order, value.Tone2Order);
    }
};

/**
 * @struct  Catch::StringMaker<Nodalys::SourceTone>
 * @brief   Formats a source tone assignment for Catch2 failure messages.
 */
template <>
struct Catch::StringMaker<Nodalys::SourceTone> {
    /**
     * @brief   Formats a source tone assignment with its tone index and harmonic number.
     * @param[in] value  Source tone assignment to format.
     * @return  Description text.
     */
    static std::string convert(const Nodalys::SourceTone &value) { // NOLINT(readability-identifier-naming)
        return std::format("(tone={}, harmonic={})", value.Tone, value.Harmonic);
    }
};

#endif // NODALYS_HB_TEST_PRINTERS_H
