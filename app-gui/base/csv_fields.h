/**
 * @file    csv_fields.h
 * @brief   Writes the fields of a CSV table: text quoted when it needs to be, and numbers that read back unchanged.
 */

#ifndef IMCSIM_CSV_FIELDS_H
#define IMCSIM_CSV_FIELDS_H

#include <string>
#include <string_view>

namespace GUI {

// Fields
std::string QuoteCsvField(std::string_view text);
std::string FormatCsvNumber(double value);

} // namespace GUI

#endif // IMCSIM_CSV_FIELDS_H
