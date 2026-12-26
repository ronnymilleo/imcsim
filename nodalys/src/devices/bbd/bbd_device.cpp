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
/// Threshold below which `sin(x) / x` uses its Taylor expansion to avoid 0/0 cancellation.
constexpr double SINC_TAYLOR_THRESHOLD = 1e-8;
/// Cap on `StageCount * ChargeTransferLoss` exponential argument so `1 - alpha` stays strictly positive.
constexpr double CTE_LARGE_LOSS_THRESHOLD = 18.0;
/// Number of direct CTE filter iterations below which a loop avoids any closed-form cancellation near `alpha -> 1`.
constexpr std::uint64_t CTE_DIRECT_ITERATIONS = 64;
/// Upper safety cap on floating-point-to-integer transfer count conversion for extreme time steps.
constexpr double MAX_TRANSFERS_PER_STEP = 1e15;

struct SoftClipPoint {
    double Voltage = 0.0;
    double InputDerivative = 0.0;
    double SupplyDerivative = 0.0;
};

struct SupplyCurrentPoint {
    double Current = 0.0;
    double Conductance = 0.0;
};

double Sinc(const double x) {
    if (std::fabs(x) < SINC_TAYLOR_THRESHOLD) {
        const double x2 = x * x;
        return 1.0 - x2 / 6.0 + (x2 * x2) / 120.0;
    }
    return std::sin(x) / x;
}

SoftClipPoint EvaluateSoftClip(const double input_volts, const double v_dd, const BbdParameters &params) {
    if (v_dd <= 0.0 || !std::isfinite(v_dd)) {
        return {};
    }
    const double v_bias = params.BiasRatio * v_dd;
    const double v_hr = params.HeadroomRatio * v_dd;
    const double arg = params.DcGain * (input_volts - v_bias) / v_hr;
    const double t = std::tanh(arg);
    const double sech2 = std::max(0.0, 1.0 - t * t);
    const double d_input = params.DcGain * sech2;
    const double d_supply_tail = (sech2 > 0.0) ? (sech2 * params.DcGain * (input_volts / v_dd)) : 0.0;
    return {
        .Voltage = v_bias + v_hr * t,
        .InputDerivative = d_input,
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

double AdvanceCteRamp(const double initial_state,
                      const double first_input,
                      const double slope,
                      const std::uint64_t count,
                      const double alpha,
                      const double one_minus_alpha) {
    if (count == 0) {
        return initial_state;
    }
    if (alpha <= 0.0) {
        return first_input + slope * static_cast<double>(count - 1);
    }
    if (count <= CTE_DIRECT_ITERATIONS) {
        double state = initial_state;
        for (std::uint64_t j = 0; j < count; ++j) {
            const double sample = first_input + slope * static_cast<double>(j);
            state = one_minus_alpha * sample + alpha * state;
        }
        return state;
    }
    const double count_d = static_cast<double>(count);
    const double decay = std::pow(alpha, count_d);
    if (std::fabs(slope) == 0.0) {
        const double one_minus_decay = -std::expm1(count_d * std::log(alpha));
        return decay * initial_state + one_minus_decay * first_input;
    }
    // Use the exact ramp steady state y_ss(j) = u_first + slope * (j - alpha / (1 - alpha))
    const double lag = alpha / one_minus_alpha;
    const double y_ss_prev = first_input + slope * (-1.0 - lag);
    const double y_ss_end = first_input + slope * ((count_d - 1.0) - lag);
    return y_ss_end + decay * (initial_state - y_ss_prev);
}

void AdvanceRingBucket(const std::size_t stage_count,
                       std::vector<double> &ring,
                       std::size_t &write_index,
                       std::uint64_t &transfer_count,
                       double &cte_state,
                       double &out1_held,
                       double &out2_held,
                       const double sample,
                       const double alpha,
                       const double one_minus_alpha) {
    cte_state = one_minus_alpha * sample + alpha * cte_state;
    const double delayed = (stage_count == 1) ? cte_state : ring[write_index];
    ring[write_index] = cte_state;
    write_index = (write_index + 1) % stage_count;
    if ((transfer_count & 1ULL) == 0ULL) {
        out1_held = delayed;
    } else {
        out2_held = delayed;
    }
    ++transfer_count;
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
      m_Out2Node(out2_node), m_Params(params), m_StageCount(static_cast<std::size_t>(params.StageCount)),
      m_InputConductance(1.0 / params.InputResistance), m_OutputConductance(1.0 / params.OutputResistance) {
    // Calibrate the single-pole aggregate CTE filter to match the N-stage Nyquist attenuation exp(-2 * N * epsilon)
    const double total_loss = static_cast<double>(m_StageCount) * params.ChargeTransferLoss;
    if (total_loss > 0.0) {
        m_CteAlpha = std::tanh(total_loss);
        m_CteOneMinusAlpha =
            (total_loss > CTE_LARGE_LOSS_THRESHOLD) ? (2.0 * std::exp(-2.0 * total_loss)) : (1.0 - m_CteAlpha);
    }
    m_DcClockHz = (params.ClockMode == BbdClockMode::INTERNAL_VCO) ? params.MinClockHz
                                                                   : 0.5 * (params.MinClockHz + params.MaxClockHz);
    m_Accepted.Ring.assign(m_StageCount, 0.0);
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
        const double i_eq = supply.Current - supply.Conductance * v_dd;
        StampCurrentSource(sys, m_VddNode, m_GndNode, i_eq);
    }

    if (!time.IsTransient) {
        const SoftClipPoint clip = EvaluateSoftClip(v_in, v_dd, m_Params);
        m_DcClockHz = (m_Params.ClockMode == BbdClockMode::INTERNAL_VCO)
                        ? ComputeClockFrequency(v_ctrl)
                        : 0.5 * (m_Params.MinClockHz + m_Params.MaxClockHz);
        m_DcInputGain = clip.InputDerivative;
        m_DcSupplyGain = clip.SupplyDerivative;
        StampOutputTap(sys, m_Out1Node, v_in, v_dd, 0.0, true);
        StampOutputTap(sys, m_Out2Node, v_in, v_dd, 0.0, true);
        return;
    }

    if (!m_HasAcceptedStart) {
        const double initial_sample = m_LastStartedFromUic ? 0.0 : v_in;
        m_PendingClockHigh = (v_ctrl >= m_Params.ClockThresholdVoltage);
        StampOutputTap(sys, m_Out1Node, initial_sample, v_dd, 0.0, false);
        StampOutputTap(sys, m_Out2Node, initial_sample, v_dd, 0.0, false);
        return;
    }

    if (m_Params.ClockMode == BbdClockMode::INTERNAL_VCO) {
        const TransferPlan plan = BuildTransferPlan(v_in, v_ctrl, time.Time);
        const auto [out1_raw, out2_raw] = PreviewInternalVcoOutputs(plan);
        const std::uint64_t total_transfers = m_Accepted.TransferCount + plan.TransferCount;
        const bool is_clock_high = ((total_transfers & 1ULL) == 1ULL);
        const double bleed = is_clock_high ? m_Params.ClockFeedthroughVolts : -m_Params.ClockFeedthroughVolts;
        StampOutputTap(sys, m_Out1Node, out1_raw, v_dd, bleed, false);
        StampOutputTap(sys, m_Out2Node, out2_raw, v_dd, -bleed, false);
        return;
    }

    if (time.HoldDiscreteState) {
        m_PendingClockHigh = m_Accepted.IsClockHigh;
    } else {
        const double half_hyst = 0.5 * m_Params.ClockHysteresisVoltage;
        if (!m_Accepted.IsClockHigh && v_ctrl >= m_Params.ClockThresholdVoltage + half_hyst) {
            m_PendingClockHigh = true;
        } else if (m_Accepted.IsClockHigh && v_ctrl <= m_Params.ClockThresholdVoltage - half_hyst) {
            m_PendingClockHigh = false;
        } else {
            m_PendingClockHigh = m_Accepted.IsClockHigh;
        }
    }
    const auto [out1_raw, out2_raw] = PreviewExternalOutputs(v_in);
    const double bleed = m_PendingClockHigh ? m_Params.ClockFeedthroughVolts : -m_Params.ClockFeedthroughVolts;
    StampOutputTap(sys, m_Out1Node, out1_raw, v_dd, bleed, false);
    StampOutputTap(sys, m_Out2Node, out2_raw, v_dd, -bleed, false);
}

double BbdDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    const double v_in = BranchVoltage(x, m_InNode, m_GndNode);
    const double v_dd = BranchVoltage(x, m_VddNode, m_GndNode);
    const double v_out1 = BranchVoltage(x, m_Out1Node, m_GndNode);
    const double v_out2 = BranchVoltage(x, m_Out2Node, m_GndNode);

    const double i_in = m_InputConductance * v_in;
    const double i_vdd = EvaluateSupplyCurrent(v_dd, m_Params.SupplyCurrent).Current;

    double target1 = 0.0;
    double target2 = 0.0;
    if (m_LastWasTransient && m_HasAcceptedStart) {
        const bool is_clock_high = (m_Params.ClockMode == BbdClockMode::INTERNAL_VCO)
                                     ? ((m_Accepted.TransferCount & 1ULL) == 1ULL)
                                     : m_Accepted.IsClockHigh;
        const double bleed = is_clock_high ? m_Params.ClockFeedthroughVolts : -m_Params.ClockFeedthroughVolts;
        target1 = EvaluateSoftClip(m_Accepted.Out1Held, v_dd, m_Params).Voltage + bleed;
        target2 = EvaluateSoftClip(m_Accepted.Out2Held, v_dd, m_Params).Voltage - bleed;
    } else {
        const double v_bias_out = EvaluateSoftClip(v_in, v_dd, m_Params).Voltage;
        target1 = v_bias_out;
        target2 = v_bias_out;
    }
    const double i_out1 = m_OutputConductance * (v_out1 - target1);
    const double i_out2 = m_OutputConductance * (v_out2 - target2);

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
    const double v_dd_dc = BranchVoltage(x_dc, m_VddNode, m_GndNode);
    const double g_dd = EvaluateSupplyCurrent(v_dd_dc, m_Params.SupplyCurrent).Conductance;
    const std::complex<double> v_in = AcBranchVoltage(x_ac, m_InNode, m_GndNode);
    const std::complex<double> v_dd = AcBranchVoltage(x_ac, m_VddNode, m_GndNode);
    const std::complex<double> v_out1 = AcBranchVoltage(x_ac, m_Out1Node, m_GndNode);
    const std::complex<double> v_out2 = AcBranchVoltage(x_ac, m_Out2Node, m_GndNode);
    const auto [h1, h2] = EvaluateAcTransfers(omega);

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
    const double i_n_sq = i_n * i_n;
    const std::complex<double> transfer1 = AcBranchVoltage(adjoint, m_Out1Node, m_GndNode);
    const std::complex<double> transfer2 = AcBranchVoltage(adjoint, m_Out2Node, m_GndNode);
    return i_n_sq * (std::norm(transfer1) + std::norm(transfer2));
}

void BbdDevice::StampFrequencyDelta(const ComplexStamper &stamper, const double omega) const {
    const auto [h1, h2] = EvaluateAcTransfers(omega);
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
    m_Accepted = {};
    m_Accepted.Ring.assign(m_StageCount, 0.0);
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
        const double fill_value = m_LastStartedFromUic ? 0.0 : v_in;
        m_Accepted.Time = 0.0;
        m_Accepted.InputVoltage = v_in;
        m_Accepted.ControlVoltage = v_ctrl;
        m_Accepted.ClockHz = ComputeClockFrequency(v_ctrl);
        m_Accepted.HalfClockPhase = 0.0;
        m_Accepted.CteState = fill_value;
        m_Accepted.WriteIndex = 0;
        m_Accepted.TransferCount = 0;
        m_Accepted.Out1Held = fill_value;
        m_Accepted.Out2Held = fill_value;
        m_Accepted.IsClockHigh = (v_ctrl >= m_Params.ClockThresholdVoltage);
        std::ranges::fill(m_Accepted.Ring, fill_value);
        m_PendingClockHigh = m_Accepted.IsClockHigh;
        m_HasAcceptedStart = true;
        return;
    }

    if (m_Params.ClockMode == BbdClockMode::INTERNAL_VCO) {
        const TransferPlan plan = BuildTransferPlan(v_in, v_ctrl, m_LastStepTime);
        AdvanceInternalVcoState(plan, v_in, v_ctrl, m_LastStepTime);
        return;
    }

    if (m_PendingClockHigh != m_Accepted.IsClockHigh) {
        AdvanceRingBucket(m_StageCount,
                          m_Accepted.Ring,
                          m_Accepted.WriteIndex,
                          m_Accepted.TransferCount,
                          m_Accepted.CteState,
                          m_Accepted.Out1Held,
                          m_Accepted.Out2Held,
                          v_in,
                          m_CteAlpha,
                          m_CteOneMinusAlpha);
        m_Accepted.IsClockHigh = m_PendingClockHigh;
    }
    m_Accepted.Time = m_LastStepTime;
    m_Accepted.InputVoltage = v_in;
    m_Accepted.ControlVoltage = v_ctrl;
}

void BbdDevice::RejectStep() {
    m_LastStepTime = m_Accepted.Time;
    m_PendingClockHigh = m_Accepted.IsClockHigh;
}

bool BbdDevice::HasSwitched() const {
    if (m_Params.ClockMode != BbdClockMode::EXTERNAL_CLOCK || !m_HasAcceptedStart) {
        return false;
    }
    return m_PendingClockHigh != m_Accepted.IsClockHigh;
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
    if (!m_Accepted.IsClockHigh) {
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

double BbdDevice::ComputeClockFrequency(const double v_ctrl) const {
    const double span = m_Params.ControlMaxVoltage - m_Params.ControlMinVoltage;
    const double frac = std::clamp((v_ctrl - m_Params.ControlMinVoltage) / span, 0.0, 1.0);
    return m_Params.MinClockHz + frac * (m_Params.MaxClockHz - m_Params.MinClockHz);
}

BbdDevice::TransferPlan
BbdDevice::BuildTransferPlan(const double v_in_now, const double v_ctrl_now, const double t_now) const {
    const double dt = t_now - m_Accepted.Time;
    if (dt <= 0.0 || !std::isfinite(dt)) {
        return {.NewPhase = m_Accepted.HalfClockPhase};
    }
    const double f_now = ComputeClockFrequency(v_ctrl_now);
    const double f_avg = 0.5 * (m_Accepted.ClockHz + f_now);
    const double delta_half_cycles = 2.0 * f_avg * dt;
    if (!std::isfinite(delta_half_cycles) || delta_half_cycles <= 0.0) {
        return {.NewPhase = m_Accepted.HalfClockPhase};
    }
    const double total_phase = m_Accepted.HalfClockPhase + delta_half_cycles;
    const double whole_d = std::floor(total_phase);
    if (!std::isfinite(whole_d) || whole_d < 0.0) {
        return {.NewPhase = m_Accepted.HalfClockPhase};
    }
    const double new_phase = std::clamp(total_phase - whole_d, 0.0, 1.0);
    const auto count = static_cast<std::uint64_t>(std::min(whole_d, MAX_TRANSFERS_PER_STEP));
    const double input_delta = v_in_now - m_Accepted.InputVoltage;
    const double alpha_first = std::clamp((1.0 - m_Accepted.HalfClockPhase) / delta_half_cycles, 0.0, 1.0);
    return {
        .TransferCount = count,
        .NewPhase = new_phase,
        .DeltaHalfCycles = delta_half_cycles,
        .FirstInput = m_Accepted.InputVoltage + alpha_first * input_delta,
        .InputSlope = input_delta / delta_half_cycles,
    };
}

double BbdDevice::EvaluateSampleAtOffset(const TransferPlan &plan, const std::uint64_t transfer_index) const {
    const std::uint64_t step_offset = transfer_index - m_Accepted.TransferCount;
    const std::uint64_t stage_u64 = static_cast<std::uint64_t>(m_StageCount);
    if (m_StageCount > 1 && step_offset + 1 <= stage_u64) {
        return m_Accepted.Ring[(m_Accepted.WriteIndex + step_offset) % m_StageCount];
    }
    const std::uint64_t cte_steps = (m_StageCount == 1) ? (step_offset + 1) : ((step_offset + 1) - stage_u64);
    return AdvanceCteRamp(m_Accepted.CteState,
                          plan.FirstInput,
                          plan.InputSlope,
                          cte_steps,
                          m_CteAlpha,
                          m_CteOneMinusAlpha);
}

std::pair<double, double> BbdDevice::PreviewInternalVcoOutputs(const TransferPlan &plan) const {
    double out1 = m_Accepted.Out1Held;
    double out2 = m_Accepted.Out2Held;
    if (plan.TransferCount == 0) {
        return {out1, out2};
    }
    const std::uint64_t last_transfer = m_Accepted.TransferCount + plan.TransferCount - 1;
    const std::uint64_t last_even = ((last_transfer & 1ULL) == 0ULL) ? last_transfer : (last_transfer - 1);
    const std::uint64_t last_odd = ((last_transfer & 1ULL) == 1ULL) ? last_transfer : (last_transfer - 1);
    if (last_even >= m_Accepted.TransferCount) {
        out1 = EvaluateSampleAtOffset(plan, last_even);
    }
    if (last_transfer >= 1 && last_odd >= m_Accepted.TransferCount) {
        out2 = EvaluateSampleAtOffset(plan, last_odd);
    }
    return {out1, out2};
}

std::pair<double, double> BbdDevice::PreviewExternalOutputs(const double v_in_now) const {
    double out1 = m_Accepted.Out1Held;
    double out2 = m_Accepted.Out2Held;
    if (m_PendingClockHigh == m_Accepted.IsClockHigh) {
        return {out1, out2};
    }
    const double cte_next = m_CteOneMinusAlpha * v_in_now + m_CteAlpha * m_Accepted.CteState;
    const double delayed = (m_StageCount == 1) ? cte_next : m_Accepted.Ring[m_Accepted.WriteIndex];
    if ((m_Accepted.TransferCount & 1ULL) == 0ULL) {
        out1 = delayed;
    } else {
        out2 = delayed;
    }
    return {out1, out2};
}

std::pair<std::complex<double>, std::complex<double>> BbdDevice::EvaluateAcTransfers(const double omega) const {
    if (m_DcClockHz <= 0.0) {
        return {{1.0, 0.0}, {1.0, 0.0}};
    }
    const double ts = 0.5 / m_DcClockHz;
    const double sinc_val = Sinc(omega * ts);
    const std::complex<double> z_inv = std::polar(1.0, -omega * ts);
    const std::complex<double> h_cte =
        (m_CteAlpha > 0.0) ? (m_CteOneMinusAlpha / (1.0 - m_CteAlpha * z_inv)) : std::complex<double>{1.0, 0.0};
    const double td0 = static_cast<double>(m_StageCount) * ts;
    const std::complex<double> h1 = sinc_val * h_cte * std::polar(1.0, -omega * td0);
    const std::complex<double> h2 = sinc_val * h_cte * std::polar(1.0, -omega * (td0 + ts));
    return {h1, h2};
}

void BbdDevice::AdvanceInternalVcoState(const TransferPlan &plan,
                                        const double v_in_now,
                                        const double v_ctrl_now,
                                        const double t_now) {
    const std::uint64_t stage_u64 = static_cast<std::uint64_t>(m_StageCount);
    if (plan.TransferCount > 0 && plan.TransferCount <= stage_u64) {
        for (std::uint64_t j = 0; j < plan.TransferCount; ++j) {
            const double sample = plan.FirstInput + plan.InputSlope * static_cast<double>(j);
            AdvanceRingBucket(m_StageCount,
                              m_Accepted.Ring,
                              m_Accepted.WriteIndex,
                              m_Accepted.TransferCount,
                              m_Accepted.CteState,
                              m_Accepted.Out1Held,
                              m_Accepted.Out2Held,
                              sample,
                              m_CteAlpha,
                              m_CteOneMinusAlpha);
        }
    } else if (plan.TransferCount > stage_u64) {
        const auto [out1, out2] = PreviewInternalVcoOutputs(plan);
        const std::uint64_t skip_count = plan.TransferCount - stage_u64;
        double cte_state = AdvanceCteRamp(m_Accepted.CteState,
                                          plan.FirstInput,
                                          plan.InputSlope,
                                          skip_count,
                                          m_CteAlpha,
                                          m_CteOneMinusAlpha);
        std::size_t write_index = static_cast<std::size_t>((m_Accepted.WriteIndex + skip_count) % m_StageCount);
        for (std::uint64_t j = skip_count; j < plan.TransferCount; ++j) {
            const double sample = plan.FirstInput + plan.InputSlope * static_cast<double>(j);
            cte_state = m_CteOneMinusAlpha * sample + m_CteAlpha * cte_state;
            m_Accepted.Ring[write_index] = cte_state;
            write_index = (write_index + 1) % m_StageCount;
        }
        m_Accepted.CteState = cte_state;
        m_Accepted.WriteIndex = write_index;
        m_Accepted.TransferCount += plan.TransferCount;
        m_Accepted.Out1Held = out1;
        m_Accepted.Out2Held = out2;
    }

    m_Accepted.Time = t_now;
    m_Accepted.InputVoltage = v_in_now;
    m_Accepted.ControlVoltage = v_ctrl_now;
    m_Accepted.ClockHz = ComputeClockFrequency(v_ctrl_now);
    m_Accepted.HalfClockPhase = plan.NewPhase;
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
