/**
 * @file    netlist_directive_sources.h
 * @brief   Source-lookup helpers used by SPICE `.pz` and `.sens ... ac` directives.
 */

#ifndef NODALYS_PARSER_NETLIST_DIRECTIVE_SOURCES_H
#define NODALYS_PARSER_NETLIST_DIRECTIVE_SOURCES_H

#include "parser/netlist/netlist_context.h"
#include "parser/netlist/netlist_deck.h"
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace Nodalys {

[[nodiscard]] std::expected<std::string, std::string>
FindAcSensitivityInput(const std::vector<DeckLine> &circuit_lines);
[[nodiscard]] std::optional<std::string>
FindSourceBetween(const DeckContext &context, const std::string &positive, const std::string &negative);

} // namespace Nodalys

#endif // NODALYS_PARSER_NETLIST_DIRECTIVE_SOURCES_H
