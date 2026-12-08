/**
 * @file    transfer_function_sources.h
 * @brief   Shared SPICE parser helpers that lower `LAPLACE` and `ZDOMAIN` controlled sources into `CircuitBuilder`.
 */

#ifndef NODALYS_PARSER_TRANSFER_FUNCTION_SOURCES_H
#define NODALYS_PARSER_TRANSFER_FUNCTION_SOURCES_H

#include "nodalys/circuit_builder.h"
#include "nodalys/types.h"
#include "parser/syntax/spice_values.h"

#include <cstddef>
#include <expected>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace Nodalys {

/// Maps a SPICE node name to its builder `NodeId`.
using TransferNodeResolver = std::function<NodeId(std::string_view)>;
/// Maps a SPICE voltage-source name referenced via `i(<name>)` to its builder source name.
using TransferSourceResolver = std::function<std::expected<std::string, std::string>(std::string_view)>;

// Controlled transfer-function lowering
[[nodiscard]] std::expected<void, std::string> AddLaplaceSource(CircuitBuilder &builder,
                                                                const std::string &name,
                                                                bool is_voltage,
                                                                std::string_view line_text,
                                                                const TransferNodeResolver &resolve_node,
                                                                const ParameterLookup &lookup,
                                                                const TransferSourceResolver &resolve_source);

[[nodiscard]] std::expected<void, std::string> AddZDomainSource(CircuitBuilder &builder,
                                                                const std::string &name,
                                                                bool is_voltage,
                                                                const std::vector<std::string> &tokens,
                                                                std::size_t first_node,
                                                                const TransferNodeResolver &resolve_node,
                                                                const ParameterLookup &lookup);

} // namespace Nodalys

#endif // NODALYS_PARSER_TRANSFER_FUNCTION_SOURCES_H
