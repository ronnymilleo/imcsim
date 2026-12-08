/**
 * @file    laplace_expression.cpp
 * @brief   Parses continuous-time rational Laplace \f$H(s)\f$ expressions into ascending polynomial coefficients.
 */

#include "parser/syntax/laplace_expression.h"

#include "parser/syntax/spice_text.h"
#include "text/spice_number.h"
#include "text/text_case.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <format>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Nodalys {

namespace {

constexpr int MAX_POLYNOMIAL_POWER = 64;

struct PolyRational {
    std::vector<double> Num;
    std::vector<double> Den;
};

class RationalParser {
public:
    RationalParser(std::string_view text, const ParameterLookup &lookup);

    std::expected<PolyRational, std::string> Parse();

private:
    std::string_view m_Text;
    const ParameterLookup &m_Lookup;
    std::size_t m_Pos = 0;

    bool AtEnd() const;
    void SkipSpaces();
    std::expected<PolyRational, std::string> ParseAdditive();
    std::expected<PolyRational, std::string> ParseMultiplicative();
    std::expected<PolyRational, std::string> ParseUnary();
    std::expected<PolyRational, std::string> ParsePower();
    std::expected<PolyRational, std::string> ParsePrimary();
    std::expected<PolyRational, std::string> ParseNumber();
    std::expected<PolyRational, std::string> ParseIdentifier();
};

void TrimPoly(std::vector<double> &poly) {
    while (poly.size() > 1 && poly.back() == 0.0) {
        poly.pop_back();
    }
    if (poly.empty()) {
        poly.push_back(0.0);
    }
}

bool IsZeroPoly(const std::vector<double> &poly) {
    return std::ranges::all_of(poly, [](const double coeff) { return coeff == 0.0; });
}

bool IsConstantRational(const PolyRational &value) {
    return value.Num.size() == 1 && value.Den.size() == 1;
}

PolyRational MakeConstant(const double value) {
    return {.Num = {value}, .Den = {1.0}};
}

std::vector<double> AddPolys(const std::vector<double> &a, const std::vector<double> &b, const double sign) {
    std::vector<double> result(std::max(a.size(), b.size()), 0.0);
    for (std::size_t i = 0; i < a.size(); ++i) {
        result[i] += a[i];
    }
    for (std::size_t i = 0; i < b.size(); ++i) {
        result[i] += sign * b[i];
    }
    TrimPoly(result);
    return result;
}

std::vector<double> MultiplyPolys(const std::vector<double> &a, const std::vector<double> &b) {
    if (IsZeroPoly(a) || IsZeroPoly(b)) {
        return {0.0};
    }
    std::vector<double> result(a.size() + b.size() - 1, 0.0);
    for (std::size_t i = 0; i < a.size(); ++i) {
        for (std::size_t j = 0; j < b.size(); ++j) {
            result[i + j] += a[i] * b[j];
        }
    }
    TrimPoly(result);
    return result;
}

PolyRational AddRationals(const PolyRational &a, const PolyRational &b, const double sign) {
    if (a.Den == b.Den) {
        return {.Num = AddPolys(a.Num, b.Num, sign), .Den = a.Den};
    }
    return {.Num = AddPolys(MultiplyPolys(a.Num, b.Den), MultiplyPolys(b.Num, a.Den), sign),
            .Den = MultiplyPolys(a.Den, b.Den)};
}

PolyRational NegateRational(PolyRational a) {
    for (double &coeff : a.Num) {
        coeff = -coeff;
    }
    return a;
}

PolyRational MultiplyRationals(const PolyRational &a, const PolyRational &b) {
    return {.Num = MultiplyPolys(a.Num, b.Num), .Den = MultiplyPolys(a.Den, b.Den)};
}

std::expected<PolyRational, std::string> DivideRationals(const PolyRational &a, const PolyRational &b) {
    if (IsZeroPoly(b.Num)) {
        return std::unexpected("division by zero in Laplace transfer function");
    }
    if (b.Den.size() == 1 && b.Num.size() == 1) {
        const double factor = b.Den[0] / b.Num[0];
        PolyRational scaled = a;
        for (double &coeff : scaled.Num) {
            coeff *= factor;
        }
        TrimPoly(scaled.Num);
        return scaled;
    }
    return PolyRational{.Num = MultiplyPolys(a.Num, b.Den), .Den = MultiplyPolys(a.Den, b.Num)};
}

PolyRational IntegerPower(PolyRational factor, int power) {
    PolyRational result = MakeConstant(1.0);
    while (power > 0) {
        if ((power & 1) != 0) {
            result = MultiplyRationals(result, factor);
        }
        power >>= 1;
        if (power > 0) {
            factor = MultiplyRationals(factor, factor);
        }
    }
    return result;
}

std::expected<PolyRational, std::string> PowerRational(const PolyRational &base, const PolyRational &exponent) {
    if (!IsConstantRational(exponent)) {
        return std::unexpected("Laplace transfer function exponent cannot depend on 's'");
    }
    const double exp_value = exponent.Num[0] / exponent.Den[0];
    if (!std::isfinite(exp_value)) {
        return std::unexpected("non-finite exponent in Laplace transfer function");
    }
    if (IsConstantRational(base)) {
        const double powered = std::pow(base.Num[0] / base.Den[0], exp_value);
        if (!std::isfinite(powered)) {
            return std::unexpected("non-finite power evaluation in Laplace transfer function");
        }
        return MakeConstant(powered);
    }
    const double rounded = std::round(exp_value);
    if (std::fabs(exp_value - rounded) > 1e-12 || std::fabs(rounded) > MAX_POLYNOMIAL_POWER) {
        return std::unexpected("polynomial powers of 's' must be integers within [-64, 64]");
    }
    int power = static_cast<int>(rounded);
    PolyRational factor = base;
    if (power < 0) {
        if (IsZeroPoly(base.Num)) {
            return std::unexpected("negative power of zero in Laplace transfer function");
        }
        factor = {.Num = base.Den, .Den = base.Num};
        power = -power;
    }
    return IntegerPower(std::move(factor), power);
}

bool IsDigitChar(const char character) {
    return std::isdigit(static_cast<unsigned char>(character)) != 0;
}

bool IsWordStartChar(const char character) {
    return std::isalpha(static_cast<unsigned char>(character)) != 0 || character == '_';
}

bool IsWordChar(const char character) {
    return std::isalnum(static_cast<unsigned char>(character)) != 0 || character == '_';
}

RationalParser::RationalParser(const std::string_view text, const ParameterLookup &lookup)
    : m_Text(text), m_Lookup(lookup) {
}

std::expected<PolyRational, std::string> RationalParser::Parse() {
    SkipSpaces();
    if (AtEnd()) {
        return std::unexpected("Laplace transfer function expression is empty");
    }
    auto value = ParseAdditive();
    if (!value) {
        return value;
    }
    SkipSpaces();
    if (!AtEnd()) {
        return std::unexpected(std::format("unexpected '{}' in Laplace transfer function", m_Text.substr(m_Pos)));
    }
    return value;
}

bool RationalParser::AtEnd() const {
    return m_Pos >= m_Text.size();
}

void RationalParser::SkipSpaces() {
    while (!AtEnd() && std::isspace(static_cast<unsigned char>(m_Text[m_Pos])) != 0) {
        ++m_Pos;
    }
}

std::expected<PolyRational, std::string> RationalParser::ParseAdditive() {
    auto lhs = ParseMultiplicative();
    if (!lhs) {
        return lhs;
    }
    while (true) {
        SkipSpaces();
        if (AtEnd() || (m_Text[m_Pos] != '+' && m_Text[m_Pos] != '-')) {
            return lhs;
        }
        const double sign = m_Text[m_Pos++] == '+' ? 1.0 : -1.0;
        auto rhs = ParseMultiplicative();
        if (!rhs) {
            return rhs;
        }
        *lhs = AddRationals(*lhs, *rhs, sign);
    }
}

std::expected<PolyRational, std::string> RationalParser::ParseMultiplicative() {
    auto lhs = ParseUnary();
    if (!lhs) {
        return lhs;
    }
    while (true) {
        SkipSpaces();
        if (AtEnd() || (m_Text[m_Pos] != '*' && m_Text[m_Pos] != '/')) {
            return lhs;
        }
        if (m_Text[m_Pos] == '*' && m_Pos + 1 < m_Text.size() && m_Text[m_Pos + 1] == '*') {
            return lhs;
        }
        const char op = m_Text[m_Pos++];
        auto rhs = ParseUnary();
        if (!rhs) {
            return rhs;
        }
        if (op == '*') {
            *lhs = MultiplyRationals(*lhs, *rhs);
        } else {
            auto divided = DivideRationals(*lhs, *rhs);
            if (!divided) {
                return divided;
            }
            *lhs = std::move(*divided);
        }
    }
}

std::expected<PolyRational, std::string> RationalParser::ParseUnary() {
    SkipSpaces();
    if (!AtEnd() && (m_Text[m_Pos] == '+' || m_Text[m_Pos] == '-')) {
        const bool negate = m_Text[m_Pos++] == '-';
        auto inner = ParseUnary();
        if (!inner) {
            return inner;
        }
        return negate ? NegateRational(std::move(*inner)) : inner;
    }
    return ParsePower();
}

std::expected<PolyRational, std::string> RationalParser::ParsePower() {
    auto base = ParsePrimary();
    if (!base) {
        return base;
    }
    SkipSpaces();
    if (!AtEnd() && m_Text[m_Pos] == '^') {
        ++m_Pos;
        auto exponent = ParseUnary();
        if (!exponent) {
            return exponent;
        }
        return PowerRational(*base, *exponent);
    }
    if (m_Pos + 1 < m_Text.size() && m_Text[m_Pos] == '*' && m_Text[m_Pos + 1] == '*') {
        m_Pos += 2;
        auto exponent = ParseUnary();
        if (!exponent) {
            return exponent;
        }
        return PowerRational(*base, *exponent);
    }
    return base;
}

std::expected<PolyRational, std::string> RationalParser::ParsePrimary() {
    SkipSpaces();
    if (AtEnd()) {
        return std::unexpected("unexpected end of Laplace transfer function");
    }
    if (m_Text[m_Pos] == '(' || m_Text[m_Pos] == '{') {
        const char close = m_Text[m_Pos] == '(' ? ')' : '}';
        ++m_Pos;
        auto inner = ParseAdditive();
        if (!inner) {
            return inner;
        }
        SkipSpaces();
        if (AtEnd() || m_Text[m_Pos] != close) {
            return std::unexpected(std::format("missing '{}' in Laplace transfer function", close));
        }
        ++m_Pos;
        return inner;
    }
    if (IsDigitChar(m_Text[m_Pos])
        || (m_Text[m_Pos] == '.' && m_Pos + 1 < m_Text.size() && IsDigitChar(m_Text[m_Pos + 1]))) {
        return ParseNumber();
    }
    if (IsWordStartChar(m_Text[m_Pos])) {
        return ParseIdentifier();
    }
    return std::unexpected(std::format("unexpected character '{}' in Laplace transfer function", m_Text[m_Pos]));
}

std::expected<PolyRational, std::string> RationalParser::ParseNumber() {
    const std::size_t start = m_Pos;
    while (!AtEnd()) {
        const char ch = m_Text[m_Pos];
        const bool is_exp_sign = (ch == '+' || ch == '-') && m_Pos > start
                              && (m_Text[m_Pos - 1] == 'e' || m_Text[m_Pos - 1] == 'E') && m_Pos + 1 < m_Text.size()
                              && IsDigitChar(m_Text[m_Pos + 1]);
        if (!IsWordChar(ch) && ch != '.' && !is_exp_sign) {
            break;
        }
        ++m_Pos;
    }
    const std::string_view token = m_Text.substr(start, m_Pos - start);
    const std::optional<double> value = ParseSpiceNumber(token);
    if (!value) {
        return std::unexpected(std::format("invalid number '{}' in Laplace transfer function", token));
    }
    return MakeConstant(*value);
}

std::expected<PolyRational, std::string> RationalParser::ParseIdentifier() {
    const std::size_t start = m_Pos;
    while (!AtEnd() && IsWordChar(m_Text[m_Pos])) {
        ++m_Pos;
    }
    const std::string_view word = m_Text.substr(start, m_Pos - start);
    const std::string upper = ToUpper(word);
    if (upper == "S") {
        return PolyRational{.Num = {0.0, 1.0}, .Den = {1.0}};
    }
    if (m_Lookup) {
        if (const std::optional<double> param = m_Lookup(upper)) {
            return MakeConstant(*param);
        }
    }
    if (upper == "PI") {
        return MakeConstant(std::numbers::pi);
    }
    return std::unexpected(std::format("unknown symbol '{}' in Laplace transfer function", word));
}

} // namespace

/**
 * @brief   Parses a continuous-time rational Laplace expression in \f$s\f$ into ascending polynomial coefficients.
 * @param[in] text    Rational expression such as `1 / (1 + s/1k)` or `(s + 100) / (s^2 + 2*s + 100)`.
 * @param[in] lookup  Optional parameter resolver for subcircuit `.param` symbols.
 * @return  `LaplaceSourceParameters` on success, or a diagnostic parse error.
 */
std::expected<LaplaceSourceParameters, std::string> ParseLaplaceExpression(const std::string_view text,
                                                                           const ParameterLookup &lookup) {
    const std::string_view unwrapped = StripValueBrackets(TrimSpaces(text));
    RationalParser parser(unwrapped, lookup);
    const std::expected<PolyRational, std::string> parsed = parser.Parse();
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    if (IsZeroPoly(parsed->Den)) {
        return std::unexpected("Laplace transfer function denominator cannot be zero");
    }
    return LaplaceSourceParameters{.Numerator = parsed->Num, .Denominator = parsed->Den};
}

} // namespace Nodalys
