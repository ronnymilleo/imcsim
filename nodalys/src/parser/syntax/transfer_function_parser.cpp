/**
 * @file    transfer_function_parser.cpp
 * @brief   Parses SPICE `LAPLACE` / `ZDOMAIN` controlled-source statements and coefficient lists.
 */

#include "parser/syntax/transfer_function_parser.h"

#include "nodalys/expression.h"
#include "parser/syntax/element_arguments.h"
#include "parser/syntax/spice_text.h"
#include "text/spice_number.h"
#include "text/text_case.h"

#include <cctype>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Nodalys {

namespace {

std::size_t FindMatchingClose(const std::string_view text, const std::size_t start, const char open, const char close) {
    int depth = 0;
    for (std::size_t i = start; i < text.size(); ++i) {
        if (text[i] == open) {
            ++depth;
        } else if (text[i] == close && --depth == 0) {
            return i;
        }
    }
    return std::string_view::npos;
}

std::string_view StripParensOrBraces(std::string_view text) {
    text = TrimSpaces(text);
    while (text.size() >= 2
           && ((text.front() == '(' && text.back() == ')') || (text.front() == '{' && text.back() == '}'))) {
        if (FindMatchingClose(text, 0, text.front(), text.back()) != text.size() - 1) {
            break;
        }
        text = TrimSpaces(text.substr(1, text.size() - 2));
    }
    return text;
}

bool IsLineDelimiter(const char ch) {
    return std::isspace(static_cast<unsigned char>(ch)) != 0 || ch == ',';
}

std::string_view NextToken(const std::string_view text, std::size_t &pos) {
    while (pos < text.size() && IsLineDelimiter(text[pos])) {
        ++pos;
    }
    const std::size_t start = pos;
    int depth = 0;
    while (pos < text.size()) {
        if (text[pos] == '(' || text[pos] == '{') {
            ++depth;
        } else if ((text[pos] == ')' || text[pos] == '}') && depth > 0) {
            --depth;
        } else if (depth == 0 && IsLineDelimiter(text[pos])) {
            break;
        }
        ++pos;
    }
    return text.substr(start, pos - start);
}

std::expected<std::pair<std::string_view, std::string_view>, std::string>
ExtractBareControl(const std::string_view after_laplace) {
    std::size_t end = 0;
    int depth = 0;
    while (end < after_laplace.size()) {
        if (after_laplace[end] == '(' || after_laplace[end] == '{') {
            ++depth;
        } else if ((after_laplace[end] == ')' || after_laplace[end] == '}') && depth > 0) {
            --depth;
        } else if (depth == 0 && (after_laplace[end] == '=' || IsLineDelimiter(after_laplace[end]))) {
            break;
        }
        ++end;
    }
    return std::pair{TrimSpaces(after_laplace.substr(0, end)), TrimSpaces(after_laplace.substr(end))};
}

std::expected<std::pair<std::string_view, std::string_view>, std::string>
SplitControlAndLaplace(std::string_view after_laplace) {
    after_laplace = TrimSpaces(after_laplace);
    if (after_laplace.empty()) {
        return std::unexpected("LAPLACE source is missing its control expression and transfer function");
    }
    std::string_view control;
    std::string_view rest;
    if (after_laplace.front() == '{' || after_laplace.front() == '(') {
        const char close = after_laplace.front() == '{' ? '}' : ')';
        const std::size_t end = FindMatchingClose(after_laplace, 0, after_laplace.front(), close);
        if (end == std::string_view::npos) {
            return std::unexpected("LAPLACE control expression has no closing delimiter");
        }
        control = TrimSpaces(after_laplace.substr(1, end - 1));
        rest = TrimSpaces(after_laplace.substr(end + 1));
    } else {
        const auto bare = ExtractBareControl(after_laplace);
        control = bare->first;
        rest = bare->second;
    }
    if (control.empty()) {
        return std::unexpected("LAPLACE source needs a non-empty control expression");
    }
    if (rest.starts_with('=')) {
        rest = TrimSpaces(rest.substr(1));
    }
    if (rest.empty()) {
        return std::unexpected("LAPLACE source is missing its H(s) transfer-function expression");
    }
    return std::pair{control, rest};
}

std::expected<LaplaceSourceSyntax, std::string> ParseTwoNodeLaplace(const std::string_view line,
                                                                    const std::string_view out_pos,
                                                                    const std::string_view out_neg,
                                                                    const std::string_view third,
                                                                    const std::string_view keyword) {
    const auto keyword_pos = static_cast<std::size_t>(third.data() - line.data());
    const auto split = SplitControlAndLaplace(line.substr(keyword_pos + keyword.size()));
    if (!split) {
        return std::unexpected(split.error());
    }
    return LaplaceSourceSyntax{.OutPos = std::string(out_pos),
                               .OutNeg = std::string(out_neg),
                               .HasControlNodes = false,
                               .ControlExpression = std::string(split->first),
                               .LaplaceExpression = std::string(split->second)};
}

std::expected<LaplaceSourceSyntax, std::string> ParseFourNodeLaplace(const std::string_view line,
                                                                     const std::string_view out_pos,
                                                                     const std::string_view out_neg,
                                                                     const std::string_view ctrl_pos,
                                                                     const std::string_view ctrl_neg,
                                                                     const std::string_view fifth,
                                                                     const std::string_view keyword) {
    const auto keyword_pos = static_cast<std::size_t>(fifth.data() - line.data());
    std::string_view expr = TrimSpaces(line.substr(keyword_pos + keyword.size()));
    if (expr.starts_with('=')) {
        expr = TrimSpaces(expr.substr(1));
    }
    if (expr.empty()) {
        return std::unexpected("LAPLACE source is missing its H(s) transfer-function expression");
    }
    return LaplaceSourceSyntax{.OutPos = std::string(out_pos),
                               .OutNeg = std::string(out_neg),
                               .HasControlNodes = true,
                               .CtrlPos = std::string(ctrl_pos),
                               .CtrlNeg = std::string(ctrl_neg),
                               .LaplaceExpression = std::string(expr)};
}

double EvaluateCoeffNumber(const std::string_view token, const ParameterLookup &lookup, std::string &error) {
    if (lookup) {
        const auto evaluated = EvaluateValue(token, lookup);
        if (evaluated) {
            return *evaluated;
        }
        error = evaluated.error();
        return 0.0;
    }
    if (const std::optional<double> val = ParseSpiceNumber(token)) {
        return *val;
    }
    error = std::format("'{}' is not a valid coefficient", token);
    return 0.0;
}

} // namespace

/**
 * @brief   Parses a comma- or space-separated list of coefficients (optionally enclosed in `(...)` or `{...}`).
 * @param[in] text    Raw list text such as `(1, -0.5)` or `0.5 0.5`.
 * @param[in] lookup  Optional parameter resolver for subcircuit `.param` expressions.
 * @return  Parsed finite coefficient vector, or a diagnostic parse error.
 */
std::expected<std::vector<double>, std::string> ParseCoefficientList(const std::string_view text,
                                                                     const ParameterLookup &lookup) {
    const std::string_view inner = StripParensOrBraces(text);
    if (inner.empty()) {
        return std::unexpected("coefficient list cannot be empty");
    }
    std::vector<double> values;
    std::size_t pos = 0;
    while (pos < inner.size()) {
        while (pos < inner.size() && IsLineDelimiter(inner[pos])) {
            ++pos;
        }
        if (pos >= inner.size()) {
            break;
        }
        const std::size_t start = pos;
        int depth = 0;
        while (pos < inner.size()) {
            if (inner[pos] == '(' || inner[pos] == '{') {
                ++depth;
            } else if ((inner[pos] == ')' || inner[pos] == '}') && depth > 0) {
                --depth;
            } else if (depth == 0 && IsLineDelimiter(inner[pos])) {
                break;
            }
            ++pos;
        }
        const std::string_view item = TrimSpaces(inner.substr(start, pos - start));
        std::string err;
        const double value = EvaluateCoeffNumber(item, lookup, err);
        if (!err.empty()) {
            return std::unexpected(err);
        }
        values.push_back(value);
    }
    if (values.empty()) {
        return std::unexpected("coefficient list cannot be empty");
    }
    return values;
}

/**
 * @brief   Parses a SPICE `E` or `G` `LAPLACE` element line in either 2-node control-expression or 4-node form.
 * @param[in] line  Raw logical SPICE line.
 * @return  Extracted node names, control expression, and Laplace expression, or a parse error.
 */
std::expected<LaplaceSourceSyntax, std::string> ParseLaplaceSourceLine(const std::string_view line) {
    std::size_t pos = 0;
    const std::string_view name = NextToken(line, pos);
    const std::string_view out_pos = NextToken(line, pos);
    const std::string_view out_neg = NextToken(line, pos);
    const std::string_view third = NextToken(line, pos);
    if (name.empty() || out_pos.empty() || out_neg.empty() || third.empty()) {
        return std::unexpected(std::format("Malformed LAPLACE source: '{}'", line));
    }
    constexpr std::string_view KEYWORD = "LAPLACE";
    if (ToUpper(third).starts_with(KEYWORD)) {
        return ParseTwoNodeLaplace(line, out_pos, out_neg, third, KEYWORD);
    }
    const std::string_view fourth = NextToken(line, pos);
    const std::string_view fifth = NextToken(line, pos);
    if (fourth.empty() || !ToUpper(fifth).starts_with(KEYWORD)) {
        return std::unexpected(std::format("Malformed LAPLACE source: '{}'", line));
    }
    return ParseFourNodeLaplace(line, out_pos, out_neg, third, fourth, fifth, KEYWORD);
}

/**
 * @brief   Lists node names referenced by a `LAPLACE` controlled source line before node IDs are assigned.
 * @param[in] line  Raw logical SPICE line.
 * @return  Output and control node names referenced by the statement.
 */
std::vector<std::string> ListLaplaceElementNodes(const std::string_view line) {
    const auto syntax = ParseLaplaceSourceLine(line);
    if (!syntax) {
        return {};
    }
    std::vector<std::string> nodes = {syntax->OutPos, syntax->OutNeg};
    if (syntax->HasControlNodes) {
        nodes.push_back(syntax->CtrlPos);
        nodes.push_back(syntax->CtrlNeg);
        return nodes;
    }
    if (const auto expr = Expression::Parse(syntax->ControlExpression)) {
        for (const ExpressionInput &input : expr->GetInputs()) {
            if (input.Type == ExpressionInput::Kind::VOLTAGE) {
                nodes.push_back(input.First);
                nodes.push_back(input.Second);
            }
        }
    }
    return nodes;
}

/**
 * @brief   Parses `FS=<hz> NUM=(b0,b1,...) DEN=(a0,a1,...)` arguments of a `ZDOMAIN` controlled source.
 * @param[in] tokens        Tokenized element line.
 * @param[in] first_option  Index of the first option token after `ZDOMAIN`.
 * @param[in] lookup        Optional parameter resolver for subcircuit `.param` expressions.
 * @return  Populated `ZDomainSourceParameters`, or a diagnostic parse error.
 */
std::expected<ZDomainSourceParameters, std::string> ParseZDomainArguments(const std::vector<std::string> &tokens,
                                                                          const std::size_t first_option,
                                                                          const ParameterLookup &lookup) {
    const Arguments args = SplitArguments(tokens, first_option);
    if (!args.Positional.empty()) {
        return std::unexpected(std::format("unexpected argument '{}' on ZDOMAIN source", args.Positional.front()));
    }
    if (const auto ok = CheckOptions(args, {"FS", "NUM", "DEN"}); !ok) {
        return std::unexpected(ok.error());
    }
    if (!args.Options.contains("NUM") || !args.Options.contains("DEN")) {
        return std::unexpected("ZDOMAIN source requires both NUM=(...) and DEN=(...)");
    }
    ZDomainSourceParameters params;
    if (const auto fs_it = args.Options.find("FS"); fs_it != args.Options.end()) {
        std::string err;
        params.SampleRateHz = EvaluateCoeffNumber(fs_it->second, lookup, err);
        if (!err.empty()) {
            return std::unexpected(std::format("invalid ZDOMAIN FS: {}", err));
        }
    }
    const auto num = ParseCoefficientList(args.Options.at("NUM"), lookup);
    if (!num) {
        return std::unexpected(std::format("invalid ZDOMAIN NUM: {}", num.error()));
    }
    const auto den = ParseCoefficientList(args.Options.at("DEN"), lookup);
    if (!den) {
        return std::unexpected(std::format("invalid ZDOMAIN DEN: {}", den.error()));
    }
    params.Numerator = *num;
    params.Denominator = *den;
    return params;
}

} // namespace Nodalys
