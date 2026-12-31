/**
 * @file    transfer_function_block.cpp
 * @brief   Four-terminal continuous-time Laplace \f$H(s)\f$ and discrete-time Z-domain \f$H(z)\f$ blocks.
 */

#include "circuit/components/transfer_function_block.h"

#include "spice/spice_value.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <format>
#include <optional>
#include <utility>

namespace Core {

namespace {

bool AreFiniteCoefficients(const std::vector<double> &values) {
    return std::ranges::all_of(values, [](const double value) { return std::isfinite(value); });
}

std::size_t EffectiveDegreePlusOne(const std::vector<double> &values) {
    std::size_t size = values.size();
    while (size > 0 && values[size - 1] == 0.0) {
        --size;
    }
    return size;
}

std::string FormatDisplayPolynomialCoefficient(const double value) {
    std::string text = FormatValue(value);
    if (text.ends_with('M')) {
        text += "eg";
    }
    return text;
}

std::string FormatPolynomial(const std::vector<double> &coefficients, const CoefficientFormat format) {
    const auto format_coefficient =
        format == CoefficientFormat::SPICE ? FormatSpiceValue : FormatDisplayPolynomialCoefficient;
    std::string result;
    for (std::size_t power = 0; power < coefficients.size(); ++power) {
        const double coeff = coefficients[power];
        if (coeff == 0.0) {
            continue;
        }
        const bool is_negative = coeff < 0.0;
        const double magnitude = std::fabs(coeff);
        if (!result.empty()) {
            result += is_negative ? " - " : " + ";
        } else if (is_negative) {
            result += "-";
        }
        if (power == 0) {
            result += format_coefficient(magnitude);
        } else {
            if (magnitude != 1.0) {
                result += format_coefficient(magnitude) + "*";
            }
            result += power == 1 ? "s" : std::format("s^{}", power);
        }
    }
    return result.empty() ? "0" : result;
}

} // namespace

/**
 * @brief   Constructs a default 1st-order low-pass Laplace transfer-function block \f$H(s) = \frac{1}{1 + 10^{-3}s}\f$.
 */
LaplaceBlock::LaplaceBlock() : Component(ComponentType::LAPLACE_BLOCK, 0.0) {
}

std::unique_ptr<Component> LaplaceBlock::Clone() const {
    return std::make_unique<LaplaceBlock>(*this);
}

/**
 * @brief   Returns the numerator polynomial coefficients in ascending powers of \f$s\f$.
 * @return  Numerator coefficient vector \f$(b_0, b_1, \dots, b_m)\f$.
 */
const std::vector<double> &LaplaceBlock::GetNumerator() const {
    return m_Numerator;
}

/**
 * @brief   Returns the denominator polynomial coefficients in ascending powers of \f$s\f$.
 * @return  Denominator coefficient vector \f$(a_0, a_1, \dots, a_n)\f$.
 */
const std::vector<double> &LaplaceBlock::GetDenominator() const {
    return m_Denominator;
}

/**
 * @brief   Replaces the numerator polynomial coefficients.
 * @param[in] numerator  Ascending coefficients \f$(b_0, b_1, \dots, b_m)\f$.
 */
void LaplaceBlock::SetNumerator(std::vector<double> numerator) {
    m_Numerator = std::move(numerator);
}

/**
 * @brief   Replaces the denominator polynomial coefficients.
 * @param[in] denominator  Ascending coefficients \f$(a_0, a_1, \dots, a_n)\f$.
 */
void LaplaceBlock::SetDenominator(std::vector<double> denominator) {
    m_Denominator = std::move(denominator);
}

/**
 * @brief   Formats the transfer function as a SPICE-compatible rational expression in \f$s\f$.
 * @param[in] format  Compact display or lossless SPICE coefficients.
 * @return  Expression such as `(1) / (1 + 1m*s)`.
 */
std::string LaplaceBlock::FormatLaplaceExpression(const CoefficientFormat format) const {
    return std::format("({}) / ({})", FormatPolynomial(m_Numerator, format), FormatPolynomial(m_Denominator, format));
}

/**
 * @brief   Checks whether the numerator and denominator form a finite, proper Laplace transfer function.
 * @param[in] numerator    Numerator coefficients in ascending powers of \f$s\f$.
 * @param[in] denominator  Denominator coefficients in ascending powers of \f$s\f$.
 * @return  True when all coefficients are finite, the denominator has a non-zero leading term, and
 *          \f$\deg(\text{numerator}) \le \deg(\text{denominator})\f$.
 */
bool LaplaceBlock::IsValidTransferFunction(const std::vector<double> &numerator,
                                           const std::vector<double> &denominator) {
    if (numerator.empty() || denominator.empty() || !AreFiniteCoefficients(numerator)
        || !AreFiniteCoefficients(denominator)) {
        return false;
    }
    const std::size_t den_size = EffectiveDegreePlusOne(denominator);
    if (den_size == 0) {
        return false;
    }
    const std::size_t num_size = EffectiveDegreePlusOne(numerator);
    return num_size <= den_size;
}

/**
 * @brief   Constructs a default 1st-order low-pass Z-domain block \f$H(z) = \frac{0.2}{1 - 0.8 z^{-1}}\f$ at 1 kHz.
 */
ZDomainBlock::ZDomainBlock() : Component(ComponentType::Z_DOMAIN_BLOCK, 0.0) {
}

std::unique_ptr<Component> ZDomainBlock::Clone() const {
    return std::make_unique<ZDomainBlock>(*this);
}

/**
 * @brief   Returns the numerator polynomial coefficients in ascending powers of \f$z^{-1}\f$.
 * @return  Numerator coefficient vector \f$(b_0, b_1, \dots, b_m)\f$.
 */
const std::vector<double> &ZDomainBlock::GetNumerator() const {
    return m_Numerator;
}

/**
 * @brief   Returns the denominator polynomial coefficients in ascending powers of \f$z^{-1}\f$.
 * @return  Denominator coefficient vector \f$(a_0, a_1, \dots, a_n)\f$.
 */
const std::vector<double> &ZDomainBlock::GetDenominator() const {
    return m_Denominator;
}

/**
 * @brief   Returns the uniform sampling frequency in Hertz.
 * @return  Sampling rate \f$f_s\f$ in Hertz.
 */
double ZDomainBlock::GetSampleRateHz() const {
    return m_SampleRateHz;
}

/**
 * @brief   Replaces the numerator polynomial coefficients.
 * @param[in] numerator  Ascending \f$z^{-1}\f$ coefficients \f$(b_0, b_1, \dots, b_m)\f$.
 */
void ZDomainBlock::SetNumerator(std::vector<double> numerator) {
    m_Numerator = std::move(numerator);
}

/**
 * @brief   Replaces the denominator polynomial coefficients.
 * @param[in] denominator  Ascending \f$z^{-1}\f$ coefficients \f$(a_0, a_1, \dots, a_n)\f$.
 */
void ZDomainBlock::SetDenominator(std::vector<double> denominator) {
    m_Denominator = std::move(denominator);
}

/**
 * @brief   Updates the uniform sampling frequency in Hertz.
 * @param[in] sample_rate_hz  Positive finite sampling frequency in Hertz.
 */
void ZDomainBlock::SetSampleRateHz(const double sample_rate_hz) {
    m_SampleRateHz = sample_rate_hz;
}

/**
 * @brief   Checks whether the Z-domain coefficients and sample rate are valid for simulation.
 * @param[in] numerator       Ascending \f$z^{-1}\f$ numerator coefficients.
 * @param[in] denominator     Ascending \f$z^{-1}\f$ denominator coefficients.
 * @param[in] sample_rate_hz  Uniform sampling frequency in Hertz.
 * @return  True when all values are finite, `sample_rate_hz > 0`, `numerator` is non-empty, and `denominator[0] != 0`.
 */
bool ZDomainBlock::IsValidTransferFunction(const std::vector<double> &numerator,
                                           const std::vector<double> &denominator,
                                           const double sample_rate_hz) {
    return std::isfinite(sample_rate_hz) && sample_rate_hz > 0.0 && !numerator.empty() && !denominator.empty()
        && AreFiniteCoefficients(numerator) && AreFiniteCoefficients(denominator) && denominator.front() != 0.0;
}

/**
 * @brief   Tells whether a component type is a Laplace or Z-domain transfer-function block.
 * @param[in] type  Component type to inspect.
 * @return  True for `LAPLACE_BLOCK` and `Z_DOMAIN_BLOCK`.
 */
bool IsTransferFunctionBlock(const ComponentType type) {
    return GetFamily(type) == ComponentFamily::TRANSFER_FUNCTION;
}

/**
 * @brief   Formats a polynomial coefficient vector as a comma-separated list using SPICE scale suffixes.
 * @param[in] coefficients  Polynomial coefficients to format.
 * @param[in] format  Compact display or lossless SPICE coefficients.
 * @return  Comma-separated string such as `1, 1m`.
 */
std::string FormatCoefficientList(const std::vector<double> &coefficients, const CoefficientFormat format) {
    std::string out;
    for (std::size_t i = 0; i < coefficients.size(); ++i) {
        if (i > 0) {
            out += ", ";
        }
        out += format == CoefficientFormat::SPICE ? FormatSpiceValue(coefficients[i]) : FormatValue(coefficients[i]);
    }
    return out;
}

/**
 * @brief   Parses a comma- or space-separated list of SPICE numbers into a coefficient vector.
 * @param[in] text  Input string such as `1, -0.8` or `1 1m`.
 * @return  Parsed coefficient vector, or a diagnostic error message.
 */
std::expected<std::vector<double>, std::string> ParseCoefficientListText(const std::string_view text) {
    std::vector<double> values;
    std::size_t pos = 0;
    while (pos < text.size()) {
        while (pos < text.size() && (std::isspace(static_cast<unsigned char>(text[pos])) != 0 || text[pos] == ',')) {
            ++pos;
        }
        if (pos >= text.size()) {
            break;
        }
        const std::size_t start = pos;
        while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos])) == 0 && text[pos] != ',') {
            ++pos;
        }
        const std::string_view token = text.substr(start, pos - start);
        const std::optional<double> parsed = ParseValue(token, "");
        if (!parsed || !std::isfinite(*parsed)) {
            return std::unexpected(std::format("'{}' is not a valid coefficient", token));
        }
        values.push_back(*parsed);
    }
    if (values.empty()) {
        return std::unexpected("Enter at least one coefficient");
    }
    return values;
}

} // namespace Core
