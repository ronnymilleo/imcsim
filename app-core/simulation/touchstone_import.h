/**
 * @file    touchstone_import.h
 * @brief   Reads the S-parameters of a one-port or two-port network from a Touchstone version 1 file (.s1p, .s2p).
 * @details Pure text, with no file access: the caller reads the file. Its writer is touchstone_export.h, and both
 *          take what the format says from touchstone_format.h. The option line "# <unit> S <MA|DB|RI> R <Z0>"
 *          sets the frequency unit, the number format and the reference impedance, with the defaults of the format
 *          (GHz, MA, 50 Ohm) for what it leaves out. A two-port lists S11 S21 S12 S22 on each frequency, and the noise
 *          parameters some two-port files add after the S-parameters are skipped.
 */

#ifndef IMCSIM_TOUCHSTONE_IMPORT_H
#define IMCSIM_TOUCHSTONE_IMPORT_H

#include "circuit/components/touchstone_block.h"
#include <cstddef>
#include <expected>
#include <string>
#include <string_view>

namespace Core {

/// Most frequencies read from one file, so a damaged or huge file cannot fill the memory and the schematic.
inline constexpr std::size_t MAX_TOUCHSTONE_POINTS = 100'000;

// Reading
[[nodiscard]] std::expected<TouchstoneData, std::string> ParseTouchstone(std::string_view text, int port_count);

} // namespace Core

#endif // IMCSIM_TOUCHSTONE_IMPORT_H
