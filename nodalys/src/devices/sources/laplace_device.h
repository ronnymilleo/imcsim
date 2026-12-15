/**
 * @file    laplace_device.h
 * @brief   Continuous-time rational transfer-function controlled source \f$H(s)\f$ in controllable canonical MNA form.
 */

#ifndef NODALYS_LAPLACE_DEVICE_H
#define NODALYS_LAPLACE_DEVICE_H

#include "devices/device.h"
#include "devices/integration.h"
#include <complex>
#include <memory>
#include <vector>

namespace Nodalys {

/**
 * @class   LaplaceSourceDevice
 * @brief   Linear voltage-controlled voltage or current source realizing a proper rational transfer function
 *          \f$H(s) = \frac{\sum_{k=0}^{m} b_k s^k}{\sum_{k=0}^{n} a_k s^k}\f$ (\f$m \le n\f$).
 * @details Realizes \f$H(s) = d + \frac{\sum_{k=0}^{n-1} c_k s^k}{s^n + \sum_{k=0}^{n-1} \tilde{a}_k s^k}\f$ using
 *          \f$n\f$ internal MNA state unknowns \f$x_0, \dots, x_{n-1}\f$ with exact \f$\dot{x}_k\f$ reactive stamps
 *          across DC, AC, S-parameter, noise, pole-zero, harmonic balance, and adaptive transient analyses.
 */
class LaplaceSourceDevice : public Device, public TransientDevice {
public:
    LaplaceSourceDevice(int out_pos,
                        int out_neg,
                        int ctrl_pos,
                        int ctrl_neg,
                        int output_branch,
                        std::vector<int> state_unknowns,
                        bool is_voltage,
                        const LaplaceSourceParameters &params);

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    void StampAc(MnaSystem &reactive, const std::vector<double> &x_dc) const override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;

    // TransientDevice role
    void ResetTransientState() override;
    void AcceptStep(const std::vector<double> &x) override;
    void RejectStep() override;

    [[nodiscard]] DeviceRoles GetRoles() override { return {.Transient = m_StateUnknowns.empty() ? nullptr : this}; }

    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    int m_OutPos;
    int m_OutNeg;
    int m_CtrlPos;
    int m_CtrlNeg;
    int m_OutputBranch;
    std::vector<int> m_StateUnknowns;
    bool m_IsVoltage;
    double m_DirectFeedthrough = 0.0;
    /// Normalized denominator coefficients \f$\tilde{a}_0, \dots, \tilde{a}_{n-1}\f$.
    std::vector<double> m_NormalizedDen;
    std::vector<double> m_OutputCoeffs; ///< Canonical output coefficients \f$c_0, \dots, c_{n-1}\f$.
    std::vector<ChargeHistory> m_History;
    std::vector<ChargeHistory> m_SavedHistory;
    std::vector<Companion> m_Companions;
    bool m_HasCompanionStep = false;

    void StampOutput(MnaSystem &sys) const;
    void StampStates(MnaSystem &sys, const TimeContext &time);
};

} // namespace Nodalys

#endif // NODALYS_LAPLACE_DEVICE_H
