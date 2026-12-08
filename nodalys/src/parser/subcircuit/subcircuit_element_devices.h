/**
 * @file    subcircuit_element_devices.h
 * @brief   Semiconductor element handlers for subcircuits kept as SPICE text.
 */

#ifndef NODALYS_PARSER_SUBCIRCUIT_ELEMENT_DEVICES_H
#define NODALYS_PARSER_SUBCIRCUIT_ELEMENT_DEVICES_H

#include "parser/syntax/element_arguments.h"
#include <expected>
#include <string>

namespace Nodalys {

// Semiconductor element handlers
[[nodiscard]] std::expected<void, std::string> AddDiodeLine(const ElementLine &element);
[[nodiscard]] std::expected<void, std::string> AddBjtLine(const ElementLine &element);
[[nodiscard]] std::expected<void, std::string> AddJfetLine(const ElementLine &element);
[[nodiscard]] std::expected<void, std::string> AddMesfetLine(const ElementLine &element);
[[nodiscard]] std::expected<void, std::string> AddMosfetLine(const ElementLine &element);

} // namespace Nodalys

#endif // NODALYS_PARSER_SUBCIRCUIT_ELEMENT_DEVICES_H
