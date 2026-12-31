/**
 * @file    transfer_function_block.h
 * @brief   Four-terminal continuous-time Laplace \f$H(s)\f$ and discrete-time Z-domain \f$H(z)\f$ blocks.
 */

#ifndef IMCSIM_TRANSFER_FUNCTION_BLOCK_H
#define IMCSIM_TRANSFER_FUNCTION_BLOCK_H

#include "circuit/components/component.h"
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Core {

/// Default uniform sampling frequency in Hertz for newly placed Z-domain blocks.
constexpr double DEFAULT_Z_DOMAIN_SAMPLE_RATE_HZ = 1e3;

/**
 * @enum    CoefficientFormat
 * @brief   Selects compact display or full-precision SPICE output for coefficients.
 */
enum class CoefficientFormat {
    DISPLAY,
    SPICE
};

/**
 * @class   LaplaceBlock
 * @brief   Four-terminal block realizing a proper rational transfer function
 *          \f$H(s) = \frac{\sum_{k=0}^{m} b_k s^k}{\sum_{k=0}^{n} a_k s^k}\f$ (\f$m \le n\f$) across `IN+`, `IN-`,
 *          `OUT+`, `OUT-`.
 */
class LaplaceBlock : public Component {
public:
    LaplaceBlock();
    ~LaplaceBlock() override = default;

    std::unique_ptr<Component> Clone() const override;

    // Coefficients
    const std::vector<double> &GetNumerator() const;
    const std::vector<double> &GetDenominator() const;
    void SetNumerator(std::vector<double> numerator);
    void SetDenominator(std::vector<double> denominator);
    std::string FormatLaplaceExpression(CoefficientFormat format = CoefficientFormat::DISPLAY) const;
    static bool IsValidTransferFunction(const std::vector<double> &numerator, const std::vector<double> &denominator);

private:
    std::vector<double> m_Numerator{1.0};
    std::vector<double> m_Denominator{1.0, 1e-3};
};

/**
 * @class   ZDomainBlock
 * @brief   Four-terminal block realizing a discrete-time rational transfer function
 *          \f$H(z) = \frac{\sum_{k=0}^{m} b_k z^{-k}}{\sum_{k=0}^{n} a_k z^{-k}}\f$ (\f$a_0 \ne 0\f$) sampled at
 *          `SampleRateHz` with zero-order hold across `IN+`, `IN-`, `OUT+`, `OUT-`.
 */
class ZDomainBlock : public Component {
public:
    ZDomainBlock();
    ~ZDomainBlock() override = default;

    std::unique_ptr<Component> Clone() const override;

    // Coefficients and sample rate
    const std::vector<double> &GetNumerator() const;
    const std::vector<double> &GetDenominator() const;
    double GetSampleRateHz() const;
    void SetNumerator(std::vector<double> numerator);
    void SetDenominator(std::vector<double> denominator);
    void SetSampleRateHz(double sample_rate_hz);
    static bool IsValidTransferFunction(const std::vector<double> &numerator,
                                        const std::vector<double> &denominator,
                                        double sample_rate_hz);

private:
    std::vector<double> m_Numerator{0.2};
    std::vector<double> m_Denominator{1.0, -0.8};
    double m_SampleRateHz = DEFAULT_Z_DOMAIN_SAMPLE_RATE_HZ;
};

// Helpers
bool IsTransferFunctionBlock(ComponentType type);
std::string FormatCoefficientList(const std::vector<double> &coefficients,
                                  CoefficientFormat format = CoefficientFormat::DISPLAY);
std::expected<std::vector<double>, std::string> ParseCoefficientListText(std::string_view text);

} // namespace Core

#endif // IMCSIM_TRANSFER_FUNCTION_BLOCK_H
