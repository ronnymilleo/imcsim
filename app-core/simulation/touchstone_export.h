/**
 * @file    touchstone_export.h
 * @brief   Writes an S-parameter result as a Touchstone version 1 file, the .sNp text that network analyzers and RF
 *          tools read.
 * @details Pure text. Its reader is touchstone_import.h, and both take what the format says from touchstone_format.h.
 *          The file holds one reference impedance, so a result whose ports differ is refused.
 */

#ifndef IMCSIM_TOUCHSTONE_EXPORT_H
#define IMCSIM_TOUCHSTONE_EXPORT_H

#include "simulation/simulation_results.h"
#include "simulation/touchstone_format.h"
#include <expected>
#include <string>

namespace Core {

/**
 * @struct  TouchstoneOptions
 * @brief   The format and frequency unit of the file; the defaults are the ones most tools write.
 */
struct TouchstoneOptions {
    TouchstoneFrequencyUnit Unit = TouchstoneFrequencyUnit::GHZ;
    TouchstoneFormat Format = TouchstoneFormat::MAGNITUDE_ANGLE;

    /**
     * @brief   Checks whether two TouchstoneOptions instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const TouchstoneOptions &) const = default;
};

// File
[[nodiscard]] std::expected<std::string, std::string> FormatTouchstone(const SParameters &result,
                                                                       const TouchstoneOptions &options);

} // namespace Core

#endif // IMCSIM_TOUCHSTONE_EXPORT_H
