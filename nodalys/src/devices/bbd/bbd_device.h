/**
 * @file    bbd_device.h
 * @brief   Dual-output bucket-brigade delay line (BBD) device with internal VCO and external clock modes.
 */

#ifndef NODALYS_BBD_DEVICE_H
#define NODALYS_BBD_DEVICE_H

#include "devices/bbd/bbd_delay_line.h"
#include "devices/device.h"
#include <complex>
#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

namespace Nodalys {

/**
 * @class   BbdDevice
 * @brief   Six-terminal dual-output bucket-brigade delay line (MN3007/MN3207 style) supporting continuous internal VCO
 *          phase integration, external hysteretic clock stepping, aggregate charge-transfer-efficiency (CTE)
 *          dispersion, rail-dependent soft-clipping, opposite-phase clock feedthrough, and broadband output noise.
 */
class BbdDevice : public Device,
                  public FrequencyDevice,
                  public TransientDevice,
                  public EventDevice,
                  public NonlinearDevice {
public:
    BbdDevice(int in_node,
              int ctrl_node,
              int vdd_node,
              int gnd_node,
              int out1_node,
              int out2_node,
              const BbdParameters &params);

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;
    double OutputNoiseVariance(const std::vector<double> &x_dc,
                               const std::vector<std::complex<double>> &adjoint,
                               double frequency_hz) const override;

    // FrequencyDevice role
    [[nodiscard]] bool SupportsPoleZero() const override { return false; }

    void StampFrequencyDelta(const ComplexStamper &stamper, double omega) const override;

    // TransientDevice role
    void ResetTransientState() override;
    void AcceptStep(const std::vector<double> &x) override;
    void RejectStep() override;
    bool HasSwitched() const override;

    // EventDevice role
    [[nodiscard]] std::size_t EventCount() const override;
    [[nodiscard]] double EvaluateEvent(std::size_t index, const std::vector<double> &x) const override;

    // NonlinearDevice role
    bool SupportsHarmonicBalance() const override { return false; }

    [[nodiscard]] DeviceRoles GetRoles() override;
    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    int m_InNode;
    int m_CtrlNode;
    int m_VddNode;
    int m_GndNode;
    int m_Out1Node;
    int m_Out2Node;
    BbdParameters m_Params;
    double m_InputConductance = 0.0;
    double m_OutputConductance = 0.0;

    // Cached DC operating-point values for AC delta stamping and readouts
    double m_DcClockHz = 0.0;
    double m_DcInputGain = 0.0;
    double m_DcSupplyGain = 0.0;

    // Pure delay-line state and tentative step tracking
    BbdDelayLine m_DelayLine;
    bool m_HasAcceptedStart = false;
    bool m_LastStartedFromUic = false;
    bool m_LastWasTransient = false;
    double m_LastStepTime = 0.0;
    bool m_PendingClockHigh = false;

    [[nodiscard]] bool EvaluateNextClockPolarity(double v_ctrl, bool hold_discrete_state) const;
    [[nodiscard]] std::pair<double, double> ResolveOutputTargets(double v_in, double v_dd) const;
    void StampDc(MnaSystem &sys, double v_in, double v_ctrl, double v_dd);
    void StampTransient(MnaSystem &sys, double v_in, double v_ctrl, double v_dd, const TimeContext &time);
    void StampOutputTap(MnaSystem &sys,
                        int out_node,
                        double delayed_input,
                        double v_dd,
                        double feedthrough,
                        bool couple_input) const;
};

} // namespace Nodalys

#endif // NODALYS_BBD_DEVICE_H
