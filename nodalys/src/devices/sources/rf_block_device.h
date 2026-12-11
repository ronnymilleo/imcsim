/**
 * @file    rf_block_device.h
 * @brief   Behavioral unilateral two-port RF IC block with matched port impedances, noise figure, and smooth P1dB/IIP3
 *          compression.
 */

#ifndef NODALYS_RF_BLOCK_DEVICE_H
#define NODALYS_RF_BLOCK_DEVICE_H

#include "devices/device.h"
#include "nodalys/types.h"
#include <complex>
#include <memory>
#include <vector>

namespace Nodalys {

/**
 * @class   RfBlockDevice
 * @brief   Three-terminal (`in`, `out`, `ref`) behavioral RF block for AC, S-parameter, noise, transient, and Harmonic
 *          Balance simulations.
 * @details Stamps noiseless matched conductances \f$G_{\text{in}} = 1/Z_{\text{in}}\f$ and
 *          \f$G_{\text{out}} = 1/Z_{\text{out}}\f$ together with a smooth odd-symmetric voltage-controlled output
 *          current source \f$i_{\text{out}}(v_{\text{in}} - v_{\text{ref}})\f$ delivering non-inverting power gain
 *          \f$10^{G_{\text{dB}}/10}\f$ when terminated in \f$Z_{\text{in}}\f$ and \f$Z_{\text{out}}\f$.
 */
class RfBlockDevice : public Device, public NonlinearDevice {
public:
    RfBlockDevice(int in_node, int out_node, int ref_node, const RfBlockParameters &params);

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;
    double OutputNoiseVariance(const std::vector<double> &x_dc,
                               const std::vector<std::complex<double>> &adjoint,
                               double frequency_hz) const override;

    [[nodiscard]] DeviceRoles GetRoles() override { return {.Nonlinear = this}; }

    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

    bool SupportsHarmonicBalance() const override;

private:
    /**
     * @enum    CompressionMode
     * @brief   Shape of the smooth odd-symmetric transconductance compression curve.
     */
    enum class CompressionMode {
        LINEAR,     ///< Purely linear transconductance when neither P1dB nor IIP3 is specified.
        TANH_CUBIC, ///< \f$\tanh(x + \beta x^3)\f$ with \f$\beta \in [0, 1/3)\f$ for canonical or larger IP3-P1dB gaps.
        TWO_TANH_BLEND, ///< Convex blend of two \f$\tanh\f$ terms for IP3-P1dB gaps narrower than pure \f$\tanh\f$.
    };

    /**
     * @struct  TransconductancePoint
     * @brief   Evaluated output current and analytic derivative at one input voltage.
     */
    struct TransconductancePoint {
        double Current = 0.0;
        double Derivative = 0.0;
    };

    int m_InNode;
    int m_OutNode;
    int m_RefNode;
    RfBlockParameters m_Params;
    double m_InputConductance = 0.0;
    double m_OutputConductance = 0.0;
    double m_SmallSignalGm = 0.0;
    double m_OutputNoisePsd = 0.0;
    CompressionMode m_Mode = CompressionMode::LINEAR;
    double m_ScaleVolts = 1.0;
    double m_CurveShape = 0.0;

    void CalibrateCompression(const RfBlockParameters &params);
    TransconductancePoint EvaluateTransconductance(double v_in) const;
};

} // namespace Nodalys

#endif // NODALYS_RF_BLOCK_DEVICE_H
