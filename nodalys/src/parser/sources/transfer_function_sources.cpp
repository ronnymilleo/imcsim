/**
 * @file    transfer_function_sources.cpp
 * @brief   Shared SPICE parser helpers that lower `LAPLACE` and `ZDOMAIN` controlled sources into `CircuitBuilder`.
 */

#include "parser/sources/transfer_function_sources.h"

#include "nodalys/expression.h"
#include "parser/syntax/expression_references.h"
#include "parser/syntax/laplace_expression.h"
#include "parser/syntax/spice_text.h"
#include "parser/syntax/transfer_function_parser.h"
#include "text/text_case.h"

#include <format>
#include <optional>
#include <utility>

namespace Nodalys {

namespace {

bool IsSingleVoltageReference(const std::string_view text) {
    const std::string_view trimmed = TrimSpaces(text);
    if (trimmed.size() < 4 || ToUpper(trimmed.substr(0, 2)) != "V(" || trimmed.back() != ')') {
        return false;
    }
    int depth = 0;
    for (std::size_t i = 1; i < trimmed.size(); ++i) {
        if (trimmed[i] == '(') {
            ++depth;
        } else if (trimmed[i] == ')' && --depth == 0) {
            return i + 1 == trimmed.size();
        }
    }
    return false;
}

std::expected<std::pair<NodeId, NodeId>, std::string>
ResolveLaplaceControlNodes(CircuitBuilder &builder,
                           const std::string &name,
                           const LaplaceSourceSyntax &syntax,
                           const TransferNodeResolver &resolve_node,
                           const ParameterLookup &lookup,
                           const TransferSourceResolver &resolve_source) {
    if (syntax.HasControlNodes) {
        return std::pair{resolve_node(syntax.CtrlPos), resolve_node(syntax.CtrlNeg)};
    }
    const std::string substituted = lookup ? SubstituteParameters(StripValueBrackets(syntax.ControlExpression), lookup)
                                           : std::string(StripValueBrackets(syntax.ControlExpression));
    const auto expression = Expression::Parse(substituted);
    if (!expression) {
        return std::unexpected(
            std::format("{}: invalid control expression '{}': {}", name, syntax.ControlExpression, expression.error()));
    }
    if (IsSingleVoltageReference(substituted) && expression->GetInputs().size() == 1
        && expression->GetInputs().front().Type == ExpressionInput::Kind::VOLTAGE) {
        const ExpressionInput &input = expression->GetInputs().front();
        const NodeId ctrl_pos = resolve_node(input.First);
        const NodeId ctrl_neg = input.Second.empty() ? GROUND_NODE : resolve_node(input.Second);
        return std::pair{ctrl_pos, ctrl_neg};
    }
    const auto rewritten = RewriteExpressionReferences(substituted, *expression, resolve_node, resolve_source);
    if (!rewritten) {
        return std::unexpected(std::format("{}: {}", name, rewritten.error()));
    }
    const NodeId aux_node = builder.AddNode();
    builder.AddBehavioralVoltage(name + ".ctrl", aux_node, GROUND_NODE, *rewritten);
    return std::pair{aux_node, GROUND_NODE};
}

} // namespace

/**
 * @brief   Parses and adds a `LAPLACE` controlled voltage or current source from its SPICE line.
 * @param[in,out] builder         Target circuit builder.
 * @param[in]     name            Element designator.
 * @param[in]     is_voltage      True for `E`, false for `G`.
 * @param[in]     line_text       Raw logical SPICE line.
 * @param[in]     resolve_node    Maps SPICE node names to builder `NodeId` values.
 * @param[in]     lookup          Optional subcircuit parameter lookup.
 * @param[in]     resolve_source  Resolves `i(<source>)` references in complex control expressions.
 * @return  Empty expected on success, or a diagnostic parse error.
 */
std::expected<void, std::string> AddLaplaceSource(CircuitBuilder &builder,
                                                  const std::string &name,
                                                  const bool is_voltage,
                                                  const std::string_view line_text,
                                                  const TransferNodeResolver &resolve_node,
                                                  const ParameterLookup &lookup,
                                                  const TransferSourceResolver &resolve_source) {
    const auto syntax = ParseLaplaceSourceLine(line_text);
    if (!syntax) {
        return std::unexpected(std::format("{}: {}", name, syntax.error()));
    }
    const auto control_nodes = ResolveLaplaceControlNodes(builder, name, *syntax, resolve_node, lookup, resolve_source);
    if (!control_nodes) {
        return std::unexpected(control_nodes.error());
    }
    const ParameterLookup guarded_lookup =
        lookup ? ParameterLookup([&lookup](const std::string &param_name) -> std::optional<double> {
            return param_name == "S" ? std::nullopt : lookup(param_name);
        })
               : ParameterLookup{};
    const auto params = ParseLaplaceExpression(syntax->LaplaceExpression, guarded_lookup);
    if (!params) {
        return std::unexpected(std::format("{}: {}", name, params.error()));
    }
    const NodeId out_pos = resolve_node(syntax->OutPos);
    const NodeId out_neg = resolve_node(syntax->OutNeg);
    if (is_voltage) {
        builder.AddLaplaceVoltage(name, out_pos, out_neg, control_nodes->first, control_nodes->second, *params);
    } else {
        builder.AddLaplaceCurrent(name, out_pos, out_neg, control_nodes->first, control_nodes->second, *params);
    }
    return {};
}

/**
 * @brief   Parses and adds a `ZDOMAIN` controlled voltage or current source from tokenized SPICE arguments.
 * @param[in,out] builder       Target circuit builder.
 * @param[in]     name          Element designator.
 * @param[in]     is_voltage    True for `E`, false for `G`.
 * @param[in]     tokens        Tokenized SPICE line.
 * @param[in]     first_node    Index of the first node token (`out+`).
 * @param[in]     resolve_node  Maps SPICE node names to builder `NodeId` values.
 * @param[in]     lookup        Optional subcircuit parameter lookup.
 * @return  Empty expected on success, or a diagnostic parse error.
 */
std::expected<void, std::string> AddZDomainSource(CircuitBuilder &builder,
                                                  const std::string &name,
                                                  const bool is_voltage,
                                                  const std::vector<std::string> &tokens,
                                                  const std::size_t first_node,
                                                  const TransferNodeResolver &resolve_node,
                                                  const ParameterLookup &lookup) {
    if (tokens.size() <= first_node + 4) {
        return std::unexpected(std::format("{}: malformed ZDOMAIN source", name));
    }
    const auto params = ParseZDomainArguments(tokens, first_node + 5, lookup);
    if (!params) {
        return std::unexpected(std::format("{}: {}", name, params.error()));
    }
    const NodeId out_pos = resolve_node(tokens[first_node]);
    const NodeId out_neg = resolve_node(tokens[first_node + 1]);
    const NodeId ctrl_pos = resolve_node(tokens[first_node + 2]);
    const NodeId ctrl_neg = resolve_node(tokens[first_node + 3]);
    if (is_voltage) {
        builder.AddZDomainVoltage(name, out_pos, out_neg, ctrl_pos, ctrl_neg, *params);
    } else {
        builder.AddZDomainCurrent(name, out_pos, out_neg, ctrl_pos, ctrl_neg, *params);
    }
    return {};
}

} // namespace Nodalys
