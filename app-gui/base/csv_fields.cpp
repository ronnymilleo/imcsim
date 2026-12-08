/**
 * @file    csv_fields.cpp
 * @brief   Writes the fields of a CSV table: text quoted when it needs to be, and numbers that read back unchanged.
 */

#include "base/csv_fields.h"

#include <cmath>
#include <format>

namespace GUI {

/**
 * @brief   Quotes a field that holds a separator, a quote or a line break, doubling its quotes, as RFC 4180 asks.
 * @param[in] text  Text of the field, unescaped.
 * @return  The text as it is when it needs no quotes, else the text in quotes.
 */
std::string QuoteCsvField(const std::string_view text) {
    if (text.find_first_of(",\"\r\n") == std::string_view::npos) {
        return std::string(text);
    }
    std::string quoted = "\"";
    for (const char character : text) {
        quoted += character;
        if (character == '"') {
            quoted += '"';
        }
    }
    return quoted + "\"";
}

/**
 * @brief   Writes a number as the shortest text that reads back as the same number, with no scale suffix.
 * @param[in] value  Number to write.
 * @return  Such as "4700" or "1e-06"; empty for a value that is not finite, such as a missing sample.
 */
std::string FormatCsvNumber(const double value) {
    return std::isfinite(value) ? std::format("{}", value) : "";
}

} // namespace GUI
