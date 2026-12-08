/**
 * @file    subcircuit_table_sources.h
 * @brief   Piecewise-linear `TABLE` controlled-source lowering for subcircuits kept as SPICE text.
 */

#ifndef NODALYS_PARSER_SUBCIRCUIT_TABLE_SOURCES_H
#define NODALYS_PARSER_SUBCIRCUIT_TABLE_SOURCES_H

#include "parser/syntax/element_arguments.h"
#include <expected>
#include <string>

namespace Nodalys {

// Table controlled sources
[[nodiscard]] std::expected<void, std::string> AddTableControlledLine(const ElementLine &element, bool is_voltage);

} // namespace Nodalys

#endif // NODALYS_PARSER_SUBCIRCUIT_TABLE_SOURCES_H
