/**
 * @file    bbd_device.cpp
 * @brief   Dual-output bucket-brigade delay line (BBD) device with internal VCO and external clock modes.
 */

#include "devices/bbd/bbd_device.h"

#include "devices/stamp_helpers.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace Nodalys {

namespace {

/// Turn-on knee voltage for the quiescent supply current characteristic, keeping `I_dd = 0` at `Vdd = 0`.
constexpr double VDD_KNEE_VOLTS = 0.5;

struct SoftClipPoint {
    double Voltage = 0.0;
    double InputDerivative = 0.0;
    double SupplyDerivative = 0.0;
};

struct SupplyCurrentPoint {
    double Current = 0.0;
    double Conductance = 0.0;
};

SoftClipPoint EvaluateSoftClip(const double input_volts, const double v_dd, const BbdParameters &params) {
    if (v_dd <= 0.0 || !std::isfinite(v_dd)) {
        return {};
    }
    const double v_bias = params.BiasRatio * v_dd;
    const double v_hr = params.HeadroomRatio * v_dd;
    const double t = std::tanh(params.DcGain * (input_volts - v_bias) / v_hr);
    const double sech2 = std::max(0.0, 1.0 - t * t);
    const double d_supply_tail = (sech2 > 0.0) ? (sech2 * params.DcGain * (input_volts / v_dd)) : 0.0;
    return {
        .Voltage = v_bias + v_hr * t,
        .InputDerivative = params.DcGain * sech2,
        .SupplyDerivative = params.BiasRatio + params.HeadroomRatio * t - d_supply_tail,
    };
}

SupplyCurrentPoint EvaluateSupplyCurrent(const double v_dd, const double supply_current) {
    if (v_dd <= 0.0 || supply_current <= 0.0) {
        return {};
    }
    const double t = std::tanh(v_dd / VDD_KNEE_VOLTS);
    return {
        .Current = supply_current * t,
        .Conductance = supply_current * (1.0 - t * t) / VDD_KNEE_VOLTS,
    };
}

} // namespace

/**
 * @brief   Constructs a dual-output bucket-brigade delay line device.
 * @param[in] in_node    Analog input MNA unknown (`-1` for ground).
 * @param[in] ctrl_node  VCO control voltage or external clock MNA unknown (`-1` for ground).
 * @param[in] vdd_node   Positive supply rail MNA unknown (`-1` for ground).
 * @param[in] gnd_node   Reference ground rail MNA unknown (`-1` for ground).
 * @param[in] out1_node  First output tap MNA unknown (`-1` for ground).
 * @param[in] out2_node  Second output tap MNA unknown (`-1` for ground).
 * @param[in] params     Validated BBD compact-model parameters.
 */
BbdDevice::BbdDevice(const int in_node,
                     const int ctrl_node,
                     const int vdd_node,
                     const int gnd_node,
                     const int out1_node,
                     const int out2_node,
                     const BbdParameters &params)
    : m_InNode(in_node), m_CtrlNode(ctrl_node), m_VddNode(vdd_node), m_GndNode(gnd_node), m_Out1Node(out1_node),
      m_Out2Node(out2_node), m_Params(params), m_InputConductance(1.0 / params.InputResistance),
      m_OutputConductance(1.0 / params.OutputResistance), m_DelayLine(params) {
    m_DcClockHz = (params.ClockMode == BbdClockMode::INTERNAL_VCO) ? params.MinClockHz
                                                                   : 0.5 * (params.MinClockHz + params.MaxClockHz);
}

void BbdDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) {
    if (time.IsTransientStart && !time.IsTransient) {
        ResetTransientState();
    }
    m_LastWasTransient = time.IsTransient;
    m_LastStartedFromUic = time.IsTransientStart && time.UseInitialConditions;
    m_LastStepTime = time.Time;

    const double v_in = BranchVoltage(x, m_InNode, m_GndNode);
    const double v_ctrl = BranchVoltage(x, m_CtrlNode, m_GndNode);
    const double v_dd = BranchVoltage(x, m_VddNode, m_GndNode);

    StampConductance(sys, m_InNode, m_GndNode, m_InputConductance);
    const SupplyCurrentPoint supply = EvaluateSupplyCurrent(v_dd, m_Params.SupplyCurrent);
    if (supply.Conductance > 0.0 || supply.Current > 0.0) {
        StampConductance(sys, m_VddNode, m_GndNode, supply.Conductance);
        StampCurrentSource(sys, m_VddNode, m_GndNode, supply.Current - supply.Conductance * v_dd);
    }

    if (!time.IsTransient) {
        StampDc(sys, v_in, v_ctrl, v_dd);
        return;
    }
    StampTransient(sys, v_in, v_ctrl, v_dd, time);
}

double BbdDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    const double v_in = BranchVoltage(x, m_InNode, m_GndNode);
    const double v_dd = BranchVoltage(x, m_VddNode, m_GndNode);
    const double i_in = m_InputConductance * v_in;
    const double i_vdd = EvaluateSupplyCurrent(v_dd, m_Params.SupplyCurrent).Current;
    const auto [target1, target2] = ResolveOutputTargets(v_in, v_dd);
    const double i_out1 = m_OutputConductance * (BranchVoltage(x, m_Out1Node, m_GndNode) - target1);
    const double i_out2 = m_OutputConductance * (BranchVoltage(x, m_Out2Node, m_GndNode) - target2);

    switch (terminal) {
    case 0:
        return i_in;
    case 1:
        return 0.0;
    case 2:
        return i_vdd;
    case 3:
        return -(i_in + i_vdd + i_out1 + i_out2);
    case 4:
        return i_out1;
    case 5:
        return i_out2;
    default:
        return 0.0;
    }
}

std::complex<double> BbdDevice::AcTerminalCurrent(const int terminal,
                                                  const std::vector<double> &x_dc,
                                                  const std::vector<std::complex<double>> &x_ac,
                                                  const double omega) const {
    const double g_dd =
        EvaluateSupplyCurrent(BranchVoltage(x_dc, m_VddNode, m_GndNode), m_Params.SupplyCurrent).Conductance;
    const std::complex<double> v_in = AcBranchVoltage(x_ac, m_InNode, m_GndNode);
    const std::complex<double> v_dd = AcBranchVoltage(x_ac, m_VddNode, m_GndNode);
    const std::complex<double> v_out1 = AcBranchVoltage(x_ac, m_Out1Node, m_GndNode);
    const std::complex<double> v_out2 = AcBranchVoltage(x_ac, m_Out2Node, m_GndNode);
    const auto [h1, h2] = m_DelayLine.EvaluateAcTransfers(omega, m_DcClockHz);

    const std::complex<double> i_in = m_InputConductance * v_in;
    const std::complex<double> i_vdd = g_dd * v_dd;
    const std::complex<double> i_out1 =
        m_OutputConductance * (v_out1 - m_DcInputGain * h1 * v_in - m_DcSupplyGain * v_dd);
    const std::complex<double> i_out2 =
        m_OutputConductance * (v_out2 - m_DcInputGain * h2 * v_in - m_DcSupplyGain * v_dd);

    switch (terminal) {
    case 0:
        return i_in;
    case 1:
        return {0.0, 0.0};
    case 2:
        return i_vdd;
    case 3:
        return -(i_in + i_vdd + i_out1 + i_out2);
    case 4:
        return i_out1;
    case 5:
        return i_out2;
    default:
        return {0.0, 0.0};
    }
}

double BbdDevice::OutputNoiseVariance(const std::vector<double> & /*x_dc*/,
                                      const std::vector<std::complex<double>> &adjoint,
                                      const double /*frequency_hz*/) const {
    if (m_Params.NoiseDensityVPerSqrtHz <= 0.0) {
        return 0.0;
    }
    const double i_n = m_Params.NoiseDensityVPerSqrtHz * m_OutputConductance;
    const std::complex<double> transfer1 = AcBranchVoltage(adjoint, m_Out1Node, m_GndNode);
    const std::complex<double> transfer2 = AcBranchVoltage(adjoint, m_Out2Node, m_GndNode);
    return (i_n * i_n) * (std::norm(transfer1) + std::norm(transfer2));
}

void BbdDevice::StampFrequencyDelta(const ComplexStamper &stamper, const double omega) const {
    const auto [h1, h2] = m_DelayLine.EvaluateAcTransfers(omega, m_DcClockHz);
    const std::complex<double> d1 = m_OutputConductance * m_DcInputGain * (1.0 - h1);
    const std::complex<double> d2 = m_OutputConductance * m_DcInputGain * (1.0 - h2);

    stamper.Add(m_Out1Node, m_InNode, d1);
    stamper.Add(m_Out1Node, m_GndNode, -d1);
    stamper.Add(m_GndNode, m_InNode, -d1);
    stamper.Add(m_GndNode, m_GndNode, d1);

    stamper.Add(m_Out2Node, m_InNode, d2);
    stamper.Add(m_Out2Node, m_GndNode, -d2);
    stamper.Add(m_GndNode, m_InNode, -d2);
    stamper.Add(m_GndNode, m_GndNode, d2);
}

void BbdDevice::ResetTransientState() {
    m_DelayLine.Reset();
    m_HasAcceptedStart = false;
    m_LastStartedFromUic = false;
    m_LastWasTransient = false;
    m_LastStepTime = 0.0;
    m_PendingClockHigh = false;
}

void BbdDevice::AcceptStep(const std::vector<double> &x) {
    const double v_in = BranchVoltage(x, m_InNode, m_GndNode);
    const double v_ctrl = BranchVoltage(x, m_CtrlNode, m_GndNode);

    if (!m_HasAcceptedStart) {
        m_DelayLine.Initialize(v_in, v_ctrl, m_LastStartedFromUic);
        m_PendingClockHigh = m_DelayLine.IsClockHigh();
        m_HasAcceptedStart = true;
        return;
    }
    if (m_Params.ClockMode == BbdClockMode::INTERNAL_VCO) {
        const BbdTransferPlan plan = m_DelayLine.BuildTransferPlan(v_in, v_ctrl, m_LastStepTime);
        m_DelayLine.AdvanceInternalVco(plan, v_in, v_ctrl, m_LastStepTime);
        return;
    }
    m_DelayLine.AdvanceExternalEdge(v_in, v_ctrl, m_LastStepTime, m_PendingClockHigh);
}

void BbdDevice::RejectStep() {
    m_LastStepTime = m_DelayLine.GetTime();
    m_PendingClockHigh = m_DelayLine.IsClockHigh();
}

bool BbdDevice::HasSwitched() const {
    if (m_Params.ClockMode != BbdClockMode::EXTERNAL_CLOCK || !m_HasAcceptedStart) {
        return false;
    }
    return m_PendingClockHigh != m_DelayLine.IsClockHigh();
}

std::size_t BbdDevice::EventCount() const {
    return (m_Params.ClockMode == BbdClockMode::EXTERNAL_CLOCK) ? 1 : 0;
}

double BbdDevice::EvaluateEvent(const std::size_t index, const std::vector<double> &x) const {
    if (index != 0 || m_Params.ClockMode != BbdClockMode::EXTERNAL_CLOCK) {
        return -1.0;
    }
    const double v_ctrl = BranchVoltage(x, m_CtrlNode, m_GndNode);
    const double half_hyst = 0.5 * m_Params.ClockHysteresisVoltage;
    if (!m_DelayLine.IsClockHigh()) {
        return v_ctrl - (m_Params.ClockThresholdVoltage + half_hyst);
    }
    return (m_Params.ClockThresholdVoltage - half_hyst) - v_ctrl;
}

DeviceRoles BbdDevice::GetRoles() {
    return {
        .Frequency = this,
        .Nonlinear = this,
        .Transient = this,
        .Event = (m_Params.ClockMode == BbdClockMode::EXTERNAL_CLOCK) ? this : nullptr,
    };
}

std::unique_ptr<Device> BbdDevice::Clone() const {
    return std::make_unique<BbdDevice>(*this);
}

bool BbdDevice::EvaluateNextClockPolarity(const double v_ctrl, const bool hold_discrete_state) const {
    if (hold_discrete_state) {
        return m_DelayLine.IsClockHigh();
    }
    const double half_hyst = 0.5 * m_Params.ClockHysteresisVoltage;
    if (!m_DelayLine.IsClockHigh() && v_ctrl >= m_Params.ClockThresholdVoltage + half_hyst) {
        return true;
    }
    if (m_DelayLine.IsClockHigh() && v_ctrl <= m_Params.ClockThresholdVoltage - half_hyst) {
        return false;
    }
    return m_DelayLine.IsClockHigh();
}

std::pair<double, double> BbdDevice::ResolveOutputTargets(const double v_in, const double v_dd) const {
    if (!m_LastWasTransient || !m_HasAcceptedStart) {
        const double v_bias_out = EvaluateSoftClip(v_in, v_dd, m_Params).Voltage;
        return {v_bias_out, v_bias_out};
    }
    const bool is_clock_high = (m_Params.ClockMode == BbdClockMode::INTERNAL_VCO)
                                 ? ((m_DelayLine.GetTransferCount() & 1ULL) == 1ULL)
                                 : m_DelayLine.IsClockHigh();
    const double bleed = is_clock_high ? m_Params.ClockFeedthroughVolts : -m_Params.ClockFeedthroughVolts;
    return {
        EvaluateSoftClip(m_DelayLine.GetOut1Held(), v_dd, m_Params).Voltage + bleed,
        EvaluateSoftClip(m_DelayLine.GetOut2Held(), v_dd, m_Params).Voltage - bleed,
    };
}

void BbdDevice::StampDc(MnaSystem &sys, const double v_in, const double v_ctrl, const double v_dd) {
    const SoftClipPoint clip = EvaluateSoftClip(v_in, v_dd, m_Params);
    m_DcClockHz = (m_Params.ClockMode == BbdClockMode::INTERNAL_VCO)
                    ? m_DelayLine.ComputeClockFrequency(v_ctrl)
                    : 0.5 * (m_Params.MinClockHz + m_Params.MaxClockHz);
    m_DcInputGain = clip.InputDerivative;
    m_DcSupplyGain = clip.SupplyDerivative;
    StampOutputTap(sys, m_Out1Node, v_in, v_dd, 0.0, true);
    StampOutputTap(sys, m_Out2Node, v_in, v_dd, 0.0, true);
}

void BbdDevice::StampTransient(MnaSystem &sys,
                               const double v_in,
                               const double v_ctrl,
                               const double v_dd,
                               const TimeContext &time) {
    if (!m_HasAcceptedStart) {
        const double initial_sample = m_LastStartedFromUic ? 0.0 : v_in;
        m_PendingClockHigh = (v_ctrl >= m_Params.ClockThresholdVoltage);
        StampOutputTap(sys, m_Out1Node, initial_sample, v_dd, 0.0, false);
        StampOutputTap(sys, m_Out2Node, initial_sample, v_dd, 0.0, false);
        return;
    }
    if (m_Params.ClockMode == BbdClockMode::INTERNAL_VCO) {
        const BbdTransferPlan plan = m_DelayLine.BuildTransferPlan(v_in, v_ctrl, time.Time);
        const auto [out1_raw, out2_raw] = m_DelayLine.PreviewInternalVcoOutputs(plan);
        const bool is_clock_high = (((m_DelayLine.GetTransferCount() + plan.TransferCount) & 1ULL) == 1ULL);
        const double bleed = is_clock_high ? m_Params.ClockFeedthroughVolts : -m_Params.ClockFeedthroughVolts;
        StampOutputTap(sys, m_Out1Node, out1_raw, v_dd, bleed, false);
        StampOutputTap(sys, m_Out2Node, out2_raw, v_dd, -bleed, false);
        return;
    }
    m_PendingClockHigh = EvaluateNextClockPolarity(v_ctrl, time.HoldDiscreteState);
    const auto [out1_raw, out2_raw] = m_DelayLine.PreviewExternalOutputs(v_in, m_PendingClockHigh);
    const double bleed = m_PendingClockHigh ? m_Params.ClockFeedthroughVolts : -m_Params.ClockFeedthroughVolts;
    StampOutputTap(sys, m_Out1Node, out1_raw, v_dd, bleed, false);
    StampOutputTap(sys, m_Out2Node, out2_raw, v_dd, -bleed, false);
}

void BbdDevice::StampOutputTap(MnaSystem &sys,
                               const int out_node,
                               const double delayed_input,
                               const double v_dd,
                               const double feedthrough,
                               const bool couple_input) const {
    StampConductance(sys, out_node, m_GndNode, m_OutputConductance);
    const SoftClipPoint clip = EvaluateSoftClip(delayed_input, v_dd, m_Params);
    const double d_in = couple_input ? clip.InputDerivative : 0.0;
    const double d_dd = clip.SupplyDerivative;
    const double v_eq = (clip.Voltage + feedthrough) - d_in * delayed_input - d_dd * v_dd;

    if (couple_input && d_in != 0.0) {
        const double gm = m_OutputConductance * d_in;
        sys.AddA(out_node, m_InNode, -gm);
        sys.AddA(out_node, m_GndNode, gm);
        sys.AddA(m_GndNode, m_InNode, gm);
        sys.AddA(m_GndNode, m_GndNode, -gm);
    }
    if (d_dd != 0.0) {
        const double gs = m_OutputConductance * d_dd;
        sys.AddA(out_node, m_VddNode, -gs);
        sys.AddA(out_node, m_GndNode, gs);
        sys.AddA(m_GndNode, m_VddNode, gs);
        sys.AddA(m_GndNode, m_GndNode, -gs);
    }
    const double i_eq = m_OutputConductance * v_eq;
    sys.AddRhs(out_node, i_eq);
    sys.AddRhs(m_GndNode, -i_eq);
}

} // namespace Nodalys
