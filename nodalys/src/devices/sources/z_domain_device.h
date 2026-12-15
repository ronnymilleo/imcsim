/**
 * @file    z_domain_device.h
 * @brief   Discrete-time rational transfer-function controlled source \f$H(z)\f$ with zero-order hold.
 */

#ifndef NODALYS_Z_DOMAIN_DEVICE_H
#define NODALYS_Z_DOMAIN_DEVICE_H

#include "devices/device.h"
#include <complex>
#include <cstddef>
#include <memory>
#include <vector>

namespace Nodalys {

/**
 * @class   ZDomainSourceDevice
 * @brief   Linear voltage-controlled voltage or current source realizing a discrete-time rational transfer function
 *          \f$H(z) = \frac{\sum_{k=0}^{m} b_k z^{-k}}{\sum_{k=0}^{n} a_k z^{-k}}\f$ (\f$a_0 \ne 0\f$) sampled at
 *          uniform frequency \f$f_s\f$ with zero-order hold between samples.
 * @details Evaluates \f$H(1)\f$ at DC (or the un-divided polynomial form when \f$\sum a_k = 0\f$), stamps exact
 *          complex frequency deltas \f$H(e^{j\omega T_s}) - H(1)\f$ in AC, S-parameter, noise, and harmonic balance,
 *          and steps a Direct Form II Transposed difference equation at sample instants \f$t_k = k T_s\f$ with step
 *          commit/rollback in transient runs.
 */
class ZDomainSourceDevice : public Device, public FrequencyDevice, public TransientDevice {
public:
    ZDomainSourceDevice(int out_pos,
                        int out_neg,
                        int ctrl_pos,
                        int ctrl_neg,
                        int output_branch,
                        bool is_voltage,
                        const ZDomainSourceParameters &params);

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;

    // FrequencyDevice role
    [[nodiscard]] bool SupportsPoleZero() const override { return false; }

    void StampFrequencyDelta(const ComplexStamper &stamper, double omega) const override;

    // TransientDevice role
    void ResetTransientState() override;
    void AcceptStep(const std::vector<double> &x) override;
    void RejectStep() override;
    bool HasSwitched() const override;
    double NextBreakpoint(double time) const override;
    [[nodiscard]] double MaxTimeStep(double stop_time) const override;

    [[nodiscard]] DeviceRoles GetRoles() override { return {.Frequency = this, .Transient = this}; }

    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    int m_OutPos;
    int m_OutNeg;
    int m_CtrlPos;
    int m_CtrlNeg;
    int m_OutputBranch;
    bool m_IsVoltage;
    double m_SamplePeriod;
    std::size_t m_Order = 0;
    std::vector<double> m_NormalizedNum; ///< Normalized \f$\tilde{b}_k = b_k / a_0\f$.
    std::vector<double> m_NormalizedDen; ///< Normalized \f$\tilde{a}_k = a_k / a_0\f$ (\f$\tilde{a}_0 = 1\f$).
    double m_DcNumSum = 0.0;
    double m_DcDenSum = 0.0;
    bool m_HasDcPole = false;
    double m_DcGain = 0.0;

    std::vector<double> m_AcceptedState; ///< Direct Form II Transposed registers \f$w_0, \dots, w_{N-1}\f$.
    std::size_t m_AcceptedSampleIndex = 0;
    double m_AcceptedHeldOutput = 0.0;
    double m_PendingOutput = 0.0;
    bool m_HasAcceptedStart = false;
    bool m_LastStartedFromUic = false;
    bool m_LastWasTransient = false;
    bool m_LastStepSampled = false;

    [[nodiscard]] bool HasReachedNextSample(double time) const;
    [[nodiscard]] std::pair<std::complex<double>, std::complex<double>> EvaluateFrequencyTerms(double omega) const;
    void StampControlledCurrent(MnaSystem &sys, double gain) const;
    void AdvanceFilterState(double input, double output);
    void StampDc(MnaSystem &sys) const;
    void StampOutputBranchBase(MnaSystem &sys, bool is_transient) const;
    void StampTransient(MnaSystem &sys, bool sample_now, double w0) const;
};

} // namespace Nodalys

#endif // NODALYS_Z_DOMAIN_DEVICE_H
