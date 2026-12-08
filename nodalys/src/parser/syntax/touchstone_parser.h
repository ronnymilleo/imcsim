/**
 * @file    touchstone_parser.h
 * @brief   Reads S-parameters from Touchstone version 1 files (.s1p, .s2p, .sNp) and parses port counts from filenames.
 */

#ifndef NODALYS_PARSER_TOUCHSTONE_PARSER_H
#define NODALYS_PARSER_TOUCHSTONE_PARSER_H

#include "nodalys/types.h"

#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace Nodalys {

// File names
[[nodiscard]] std::optional<int> GetTouchstoneFilePortCount(std::string_view file_name);

// Parsing
[[nodiscard]] std::expected<SParameterBlockParameters, std::string> ParseTouchstone(std::string_view text,
                                                                                    int port_count);

} // namespace Nodalys

#endif // NODALYS_PARSER_TOUCHSTONE_PARSER_H
