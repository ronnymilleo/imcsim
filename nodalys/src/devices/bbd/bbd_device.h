/**
 * @file    bbd_device.h
 * @brief   Dual-output bucket-brigade delay line (BBD) device with internal VCO and external clock modes.
 */

#ifndef NODALYS_BBD_DEVICE_H
#define NODALYS_BBD_DEVICE_H

#include "devices/device.h"
#include <complex>
#include <cstddef>
#include <cstdint>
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
    /// Committed discrete and continuous BBD state restored automatically on any rejected step.
    struct BbdState {
        double Time = 0.0;
        double InputVoltage = 0.0;
        double ControlVoltage = 0.0;
        double ClockHz = 0.0;
        /// Fractional half-clock transfer phase in `[0, 1)`; every integer crossing triggers one bucket transfer.
        double HalfClockPhase = 0.0;
        double CteState = 0.0;
        std::size_t WriteIndex = 0;
        std::uint64_t TransferCount = 0;
        double Out1Held = 0.0;
        double Out2Held = 0.0;
        bool IsClockHigh = false;
        std::vector<double> Ring;
    };

    /// Computed transfer step count and linear input ramp parameters across `[t_prev, t_now]`.
    struct TransferPlan {
        std::uint64_t TransferCount = 0;
        double NewPhase = 0.0;
        double DeltaHalfCycles = 0.0;
        double FirstInput = 0.0;
        double InputSlope = 0.0;
    };

    int m_InNode;
    int m_CtrlNode;
    int m_VddNode;
    int m_GndNode;
    int m_Out1Node;
    int m_Out2Node;
    BbdParameters m_Params;
    std::size_t m_StageCount = 1;
    double m_InputConductance = 0.0;
    double m_OutputConductance = 0.0;
    double m_CteAlpha = 0.0;
    double m_CteOneMinusAlpha = 1.0;

    // Cached DC operating-point values for AC delta stamping and readouts
    double m_DcClockHz = 0.0;
    double m_DcInputGain = 0.0;
    double m_DcSupplyGain = 0.0;

    // Transient committed state and tentative step tracking
    BbdState m_Accepted;
    bool m_HasAcceptedStart = false;
    bool m_LastStartedFromUic = false;
    bool m_LastWasTransient = false;
    double m_LastStepTime = 0.0;
    bool m_PendingClockHigh = false;

    [[nodiscard]] double ComputeClockFrequency(double v_ctrl) const;
    [[nodiscard]] TransferPlan BuildTransferPlan(double v_in_now, double v_ctrl_now, double t_now) const;
    [[nodiscard]] double EvaluateSampleAtOffset(const TransferPlan &plan, std::uint64_t transfer_index) const;
    [[nodiscard]] std::pair<double, double> PreviewInternalVcoOutputs(const TransferPlan &plan) const;
    [[nodiscard]] std::pair<double, double> PreviewExternalOutputs(double v_in_now) const;
    [[nodiscard]] std::pair<std::complex<double>, std::complex<double>> EvaluateAcTransfers(double omega) const;
    void AdvanceInternalVcoState(const TransferPlan &plan, double v_in_now, double v_ctrl_now, double t_now);
    void StampOutputTap(MnaSystem &sys,
                        int out_node,
                        double delayed_input,
                        double v_dd,
                        double feedthrough,
                        bool couple_input) const;
};

} // namespace Nodalys

#endif // NODALYS_BBD_DEVICE_H
