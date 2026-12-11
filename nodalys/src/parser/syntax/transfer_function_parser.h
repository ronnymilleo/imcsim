/**
 * @file    transfer_function_parser.h
 * @brief   Parses SPICE `LAPLACE` / `ZDOMAIN` controlled-source statements and coefficient lists.
 */

#ifndef NODALYS_PARSER_TRANSFER_FUNCTION_PARSER_H
#define NODALYS_PARSER_TRANSFER_FUNCTION_PARSER_H

#include "nodalys/types.h"
#include "parser/syntax/spice_values.h"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace Nodalys {

/**
 * @struct  LaplaceSourceSyntax
 * @brief   Parsed syntax of a SPICE `E`/`G` `LAPLACE` statement before node and parameter resolution.
 */
struct LaplaceSourceSyntax {
    std::string OutPos;
    std::string OutNeg;
    bool HasControlNodes = false; ///< True for `<out+> <out-> <in+> <in-> LAPLACE <expr>`.
    std::string CtrlPos;
    std::string CtrlNeg;
    std::string ControlExpression; ///< Present when `HasControlNodes` is false (`LAPLACE {V(in+, in-)} = <expr>`).
    std::string LaplaceExpression;
};

// Parsing
[[nodiscard]] std::expected<std::vector<double>, std::string> ParseCoefficientList(std::string_view text,
                                                                                   const ParameterLookup &lookup = {});
[[nodiscard]] std::expected<LaplaceSourceSyntax, std::string> ParseLaplaceSourceLine(std::string_view line);
[[nodiscard]] std::vector<std::string> ListLaplaceElementNodes(std::string_view line);
[[nodiscard]] std::expected<ZDomainSourceParameters, std::string>
ParseZDomainArguments(const std::vector<std::string> &tokens,
                      std::size_t first_option,
                      const ParameterLookup &lookup = {});

} // namespace Nodalys

#endif // NODALYS_PARSER_TRANSFER_FUNCTION_PARSER_H
