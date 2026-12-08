/**
 * @file    subcircuit_table_sources.cpp
 * @brief   Piecewise-linear `TABLE` controlled-source lowering for subcircuits kept as SPICE text.
 */

#include "parser/subcircuit/subcircuit_table_sources.h"

#include "nodalys/circuit_builder.h"
#include "parser/subcircuit/subcircuit_element_sources.h"
#include "parser/subcircuit/subcircuit_scope.h"
#include "parser/syntax/spice_text.h"
#include "text/text_case.h"
#include <cctype>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Nodalys {

namespace {

struct ParsedTable {
    std::string_view ControlExpression;
    std::vector<std::pair<double, double>> Points;
};

bool IsTableDelimiter(const char character) {
    return std::isspace(static_cast<unsigned char>(character)) != 0 || character == ',';
}

/**
 * @brief   Finds the text after the `TABLE` keyword in a controlled source line (`E` or `G`), past name and two nodes.
 */
std::string_view FindAfterTable(const std::string_view line) {
    std::size_t pos = 0;
    for (int token = 0; token < 3; ++token) {
        while (pos < line.size() && IsTableDelimiter(line[pos])) {
            ++pos;
        }
        while (pos < line.size() && !IsTableDelimiter(line[pos])) {
            ++pos;
        }
    }
    while (pos < line.size() && IsTableDelimiter(line[pos])) {
        ++pos;
    }
    constexpr std::string_view KEYWORD = "TABLE";
    if (ToUpper(line.substr(pos, KEYWORD.size())) != KEYWORD) {
        return {};
    }
    return TrimSpaces(line.substr(pos + KEYWORD.size()));
}

/**
 * @brief   Finds the closing delimiter matching `open` (`{` -> `}` or `(` -> `)`), or `npos` if unbalanced.
 */
std::size_t FindMatchingClose(const std::string_view text, const char open, const char close) {
    int depth = 0;
    for (std::size_t index = 0; index < text.size(); ++index) {
        if (text[index] == open) {
            ++depth;
        } else if (text[index] == close && --depth == 0) {
            return index;
        }
    }
    return std::string_view::npos;
}

/**
 * @brief   Extracts the control expression of a TABLE clause and returns the remaining `(x, y)` pairs slice.
 */
std::expected<std::pair<std::string_view, std::string_view>, std::string>
SplitTableControl(const std::string_view after_table) {
    const std::string_view text = TrimSpaces(after_table);
    if (text.empty()) {
        return std::unexpected("a TABLE source needs an expression and at least two (x, y) pairs");
    }
    std::string_view control;
    std::string_view rest;
    if (text.front() == '{' || text.front() == '(') {
        const char close = text.front() == '{' ? '}' : ')';
        const std::size_t end = FindMatchingClose(text, text.front(), close);
        if (end == std::string_view::npos) {
            return std::unexpected("the TABLE expression has no closing delimiter");
        }
        control = TrimSpaces(text.substr(1, end - 1));
        rest = TrimSpaces(text.substr(end + 1));
    } else {
        std::size_t end = 0;
        while (end < text.size() && text[end] != '=' && text[end] != '(' && !IsTableDelimiter(text[end])) {
            ++end;
        }
        control = TrimSpaces(text.substr(0, end));
        rest = TrimSpaces(text.substr(end));
    }
    if (control.empty()) {
        return std::unexpected("a TABLE source needs a non-empty control expression");
    }
    if (rest.starts_with('=')) {
        rest = TrimSpaces(rest.substr(1));
    }
    return std::pair{control, rest};
}

bool IsTableTokenSeparator(const char character) {
    return IsTableDelimiter(character) || character == '(' || character == ')';
}

bool AdvanceTableGrouping(const char character, bool &is_quoted, int &brace_depth) {
    if (character == '\'') {
        is_quoted = !is_quoted;
        return true;
    }
    if (!is_quoted && character == '{') {
        ++brace_depth;
        return true;
    }
    if (!is_quoted && character == '}' && brace_depth > 0) {
        --brace_depth;
        return true;
    }
    return is_quoted || brace_depth > 0;
}

std::size_t FindTableTokenEnd(const std::string_view text, std::size_t index) {
    int brace_depth = 0;
    bool is_quoted = false;
    while (index < text.size()) {
        if (!AdvanceTableGrouping(text[index], is_quoted, brace_depth) && IsTableTokenSeparator(text[index])) {
            break;
        }
        ++index;
    }
    return index;
}

/**
 * @brief   Splits the `(x0, y0) (x1, y1) ...` coordinates while keeping braced or quoted `{param}` tokens intact.
 */
std::vector<std::string_view> TokenizeTableNumbers(const std::string_view text) {
    std::vector<std::string_view> tokens;
    std::size_t index = 0;
    while (index < text.size()) {
        while (index < text.size() && IsTableTokenSeparator(text[index])) {
            ++index;
        }
        const std::size_t end = FindTableTokenEnd(text, index);
        if (end > index) {
            tokens.push_back(text.substr(index, end - index));
        }
        index = end;
    }
    return tokens;
}

std::expected<ParsedTable, std::string> ParseTableSource(const ElementLine &element) {
    const auto split = SplitTableControl(FindAfterTable(element.Text));
    if (!split) {
        return std::unexpected(split.error());
    }
    const std::vector<std::string_view> tokens = TokenizeTableNumbers(split->second);
    if (tokens.size() < 4 || tokens.size() % 2 != 0) {
        return std::unexpected("a TABLE source needs pairs of (x, y) numbers, at least two points");
    }
    ParsedTable table{.ControlExpression = split->first, .Points = {}};
    table.Points.reserve(tokens.size() / 2);
    for (std::size_t index = 0; index < tokens.size(); index += 2) {
        const auto x_value = element.Scope.Evaluate(tokens[index]);
        if (!x_value) {
            return std::unexpected(x_value.error());
        }
        const auto y_value = element.Scope.Evaluate(tokens[index + 1]);
        if (!y_value) {
            return std::unexpected(y_value.error());
        }
        if (!table.Points.empty() && *x_value <= table.Points.back().first) {
            return std::unexpected("the x coordinates of a TABLE source must strictly increase");
        }
        table.Points.emplace_back(*x_value, *y_value);
    }
    return table;
}

std::string FormatExpressionNumber(const double value) {
    if (value < 0.0) {
        return std::format("({:.17g})", value);
    }
    return std::format("{:.17g}", value);
}

/**
 * @brief   Lowers a clamped piecewise-linear lookup table into a differentiable `uramp` sum for `Nodalys::Expression`.
 */
std::string BuildTableExpression(const std::string_view control, const std::vector<std::pair<double, double>> &points) {
    std::string expr = FormatExpressionNumber(points.front().second);
    double previous_slope = 0.0;
    for (std::size_t index = 0; index + 1 < points.size(); ++index) {
        const double slope =
            (points[index + 1].second - points[index].second) / (points[index + 1].first - points[index].first);
        const double delta_slope = slope - previous_slope;
        if (delta_slope != 0.0) {
            expr += std::format(" + {} * uramp(({}) - {})",
                                FormatExpressionNumber(delta_slope),
                                control,
                                FormatExpressionNumber(points[index].first));
        }
        previous_slope = slope;
    }
    if (previous_slope != 0.0) {
        expr += std::format(" - {} * uramp(({}) - {})",
                            FormatExpressionNumber(previous_slope),
                            control,
                            FormatExpressionNumber(points.back().first));
    }
    return expr;
}

} // namespace

/**
 * @brief   Lowers a `TABLE` controlled source (`E` or `G`) line inside a subcircuit expansion into behavioral `uramp`.
 * @param[in] element     Parsed element line within its subcircuit scope.
 * @param[in] is_voltage  True for VCVS (`E`), false for VCCS (`G`).
 * @return  Nothing on success, or a diagnostic error string.
 */
std::expected<void, std::string> AddTableControlledLine(const ElementLine &element, const bool is_voltage) {
    const auto table = ParseTableSource(element);
    if (!table) {
        return std::unexpected(table.error());
    }
    const auto control = ResolveSubcircuitExpression(element.Scope, table->ControlExpression);
    if (!control) {
        return std::unexpected(control.error());
    }
    const std::string expr = BuildTableExpression(*control, table->Points);
    const NodeId positive = element.ResolveNode(0);
    const NodeId negative = element.ResolveNode(1);
    if (is_voltage) {
        element.GetBuilder().AddBehavioralVoltage(element.Name, positive, negative, expr);
    } else {
        element.GetBuilder().AddBehavioralCurrent(element.Name, positive, negative, expr);
    }
    return {};
}

} // namespace Nodalys
