/**
 * @file    laplace_expression.h
 * @brief   Parses continuous-time rational Laplace \f$H(s)\f$ expressions into ascending polynomial coefficients.
 */

#ifndef NODALYS_PARSER_LAPLACE_EXPRESSION_H
#define NODALYS_PARSER_LAPLACE_EXPRESSION_H

#include "nodalys/types.h"
#include "parser/syntax/spice_values.h"

#include <expected>
#include <string>
#include <string_view>

namespace Nodalys {

// Laplace expressions
[[nodiscard]] std::expected<LaplaceSourceParameters, std::string>
ParseLaplaceExpression(std::string_view text, const ParameterLookup &lookup = {});

} // namespace Nodalys

#endif // NODALYS_PARSER_LAPLACE_EXPRESSION_H
