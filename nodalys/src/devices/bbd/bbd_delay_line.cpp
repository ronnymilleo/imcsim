/**
 * @file    bbd_delay_line.cpp
 * @brief   Pure state and math for a bucket-brigade delay line: ring buffer, VCO phase integration, and CTE filter.
 */

#include "devices/bbd/bbd_delay_line.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace Nodalys {

namespace {

/// Threshold below which `sin(x) / x` uses its Taylor expansion to avoid 0/0 cancellation.
constexpr double SINC_TAYLOR_THRESHOLD = 1e-8;
/// Cap on `StageCount * ChargeTransferLoss` exponential argument so `1 - alpha` stays strictly positive.
constexpr double CTE_LARGE_LOSS_THRESHOLD = 18.0;
/// Number of direct CTE filter iterations below which a loop avoids any closed-form cancellation near `alpha -> 1`.
constexpr std::uint64_t CTE_DIRECT_ITERATIONS = 64;
/// Upper safety cap on floating-point-to-integer transfer count conversion for extreme time steps.
constexpr double MAX_TRANSFERS_PER_STEP = 1e15;

double Sinc(const double x) {
    if (std::fabs(x) < SINC_TAYLOR_THRESHOLD) {
        const double x2 = x * x;
        return 1.0 - x2 / 6.0 + (x2 * x2) / 120.0;
    }
    return std::sin(x) / x;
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
            state = one_minus_alpha * (first_input + slope * static_cast<double>(j)) + alpha * state;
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

} // namespace

/**
 * @brief   Constructs a bucket-brigade delay line state and calibrates its aggregate single-pole CTE filter.
 * @param[in] params  Validated BBD compact-model parameters.
 */
BbdDelayLine::BbdDelayLine(const BbdParameters &params)
    : m_StageCount(static_cast<std::size_t>(params.StageCount)), m_MinClockHz(params.MinClockHz),
      m_MaxClockHz(params.MaxClockHz), m_ControlMinVoltage(params.ControlMinVoltage),
      m_ControlMaxVoltage(params.ControlMaxVoltage), m_ClockThresholdVoltage(params.ClockThresholdVoltage) {
    // Match the N-stage Nyquist attenuation exp(-2 * N * epsilon) with a single BIBO-stable pole
    const double total_loss = static_cast<double>(m_StageCount) * params.ChargeTransferLoss;
    if (total_loss > 0.0) {
        m_CteAlpha = std::tanh(total_loss);
        m_CteOneMinusAlpha =
            (total_loss > CTE_LARGE_LOSS_THRESHOLD) ? (2.0 * std::exp(-2.0 * total_loss)) : (1.0 - m_CteAlpha);
    }
    m_Ring.assign(m_StageCount, 0.0);
}

/**
 * @brief   Clears ring buffer, CTE filter, and clock phase state back to pre-run defaults.
 */
void BbdDelayLine::Reset() {
    m_Time = 0.0;
    m_InputVoltage = 0.0;
    m_ControlVoltage = 0.0;
    m_ClockHz = 0.0;
    m_HalfClockPhase = 0.0;
    m_CteState = 0.0;
    m_WriteIndex = 0;
    m_TransferCount = 0;
    m_Out1Held = 0.0;
    m_Out2Held = 0.0;
    m_IsClockHigh = false;
    std::ranges::fill(m_Ring, 0.0);
}

/**
 * @brief   Seeds the delay line at `t = 0` from the DC operating point (or zeros under UIC).
 * @param[in] v_in      Input voltage at `t = 0`, in Volts.
 * @param[in] v_ctrl    Control or clock voltage at `t = 0`, in Volts.
 * @param[in] from_uic  True when starting from explicit initial conditions instead of a DC operating point.
 */
void BbdDelayLine::Initialize(const double v_in, const double v_ctrl, const bool from_uic) {
    const double fill_value = from_uic ? 0.0 : v_in;
    m_Time = 0.0;
    m_InputVoltage = v_in;
    m_ControlVoltage = v_ctrl;
    m_ClockHz = ComputeClockFrequency(v_ctrl);
    m_HalfClockPhase = 0.0;
    m_CteState = fill_value;
    m_WriteIndex = 0;
    m_TransferCount = 0;
    m_Out1Held = fill_value;
    m_Out2Held = fill_value;
    m_IsClockHigh = (v_ctrl >= m_ClockThresholdVoltage);
    std::ranges::fill(m_Ring, fill_value);
}

/**
 * @brief   Advances the committed ring buffer, CTE filter, and clock phase across an accepted internal-VCO step.
 * @param[in] plan        Precomputed transfer count and input ramp parameters for the step.
 * @param[in] v_in_now    Accepted input voltage at `t_now`, in Volts.
 * @param[in] v_ctrl_now  Accepted control voltage at `t_now`, in Volts.
 * @param[in] t_now       Accepted simulation time, in seconds.
 */
void BbdDelayLine::AdvanceInternalVco(const BbdTransferPlan &plan,
                                      const double v_in_now,
                                      const double v_ctrl_now,
                                      const double t_now) {
    const auto stage_u64 = static_cast<std::uint64_t>(m_StageCount);
    if (plan.TransferCount > 0 && plan.TransferCount <= stage_u64) {
        for (std::uint64_t j = 0; j < plan.TransferCount; ++j) {
            PushSingleBucket(plan.FirstInput + plan.InputSlope * static_cast<double>(j));
        }
    } else if (plan.TransferCount > stage_u64) {
        AdvanceFullWrap(plan);
    }
    m_Time = t_now;
    m_InputVoltage = v_in_now;
    m_ControlVoltage = v_ctrl_now;
    m_ClockHz = ComputeClockFrequency(v_ctrl_now);
    m_HalfClockPhase = plan.NewPhase;
}

/**
 * @brief   Commits an accepted external-clock step, shifting one bucket when the clock polarity toggled.
 * @param[in] v_in_now         Accepted input voltage, in Volts.
 * @param[in] v_ctrl_now       Accepted clock voltage, in Volts.
 * @param[in] t_now            Accepted simulation time, in seconds.
 * @param[in] next_clock_high  Clock logic polarity at the end of the accepted step.
 */
void BbdDelayLine::AdvanceExternalEdge(const double v_in_now,
                                       const double v_ctrl_now,
                                       const double t_now,
                                       const bool next_clock_high) {
    if (next_clock_high != m_IsClockHigh) {
        PushSingleBucket(v_in_now);
        m_IsClockHigh = next_clock_high;
    }
    m_Time = t_now;
    m_InputVoltage = v_in_now;
    m_ControlVoltage = v_ctrl_now;
}

/**
 * @brief   Maps a control voltage to the clamped internal VCO clock frequency.
 * @param[in] v_ctrl  Control voltage `V(ctrl) - V(gnd)`, in Volts.
 * @return  Clock frequency clamped to `[MinClockHz, MaxClockHz]`, in Hertz.
 */
double BbdDelayLine::ComputeClockFrequency(const double v_ctrl) const {
    const double span = m_ControlMaxVoltage - m_ControlMinVoltage;
    const double frac = std::clamp((v_ctrl - m_ControlMinVoltage) / span, 0.0, 1.0);
    return m_MinClockHz + frac * (m_MaxClockHz - m_MinClockHz);
}

/**
 * @brief   Computes the number of half-clock transfers and linear input ramp across `[m_Time, t_now]`.
 * @param[in] v_in_now    Candidate input voltage at `t_now`, in Volts.
 * @param[in] v_ctrl_now  Candidate control voltage at `t_now`, in Volts.
 * @param[in] t_now       Candidate step end time, in seconds.
 * @return  Transfer plan without mutating committed state.
 */
BbdTransferPlan
BbdDelayLine::BuildTransferPlan(const double v_in_now, const double v_ctrl_now, const double t_now) const {
    const double dt = t_now - m_Time;
    if (dt <= 0.0 || !std::isfinite(dt)) {
        return {.NewPhase = m_HalfClockPhase};
    }
    const double f_avg = 0.5 * (m_ClockHz + ComputeClockFrequency(v_ctrl_now));
    const double delta_half_cycles = 2.0 * f_avg * dt;
    if (!std::isfinite(delta_half_cycles) || delta_half_cycles <= 0.0) {
        return {.NewPhase = m_HalfClockPhase};
    }
    const double total_phase = m_HalfClockPhase + delta_half_cycles;
    const double whole_d = std::floor(total_phase);
    if (!std::isfinite(whole_d) || whole_d < 0.0) {
        return {.NewPhase = m_HalfClockPhase};
    }
    const double input_delta = v_in_now - m_InputVoltage;
    const double alpha_first = std::clamp((1.0 - m_HalfClockPhase) / delta_half_cycles, 0.0, 1.0);
    return {
        .TransferCount = static_cast<std::uint64_t>(std::min(whole_d, MAX_TRANSFERS_PER_STEP)),
        .NewPhase = std::clamp(total_phase - whole_d, 0.0, 1.0),
        .DeltaHalfCycles = delta_half_cycles,
        .FirstInput = m_InputVoltage + alpha_first * input_delta,
        .InputSlope = input_delta / delta_half_cycles,
    };
}

/**
 * @brief   Previews the delayed `OUT1` and `OUT2` sample values at the end of `plan` in O(1) without mutating state.
 * @param[in] plan  Transfer plan for the current trial step.
 * @return  Pair `{out1_sample, out2_sample}` before soft-clipping and clock feedthrough.
 */
std::pair<double, double> BbdDelayLine::PreviewInternalVcoOutputs(const BbdTransferPlan &plan) const {
    double out1 = m_Out1Held;
    double out2 = m_Out2Held;
    if (plan.TransferCount == 0) {
        return {out1, out2};
    }
    const std::uint64_t last_transfer = m_TransferCount + plan.TransferCount - 1;
    const std::uint64_t last_even = ((last_transfer & 1ULL) == 0ULL) ? last_transfer : (last_transfer - 1);
    const std::uint64_t last_odd = ((last_transfer & 1ULL) == 1ULL) ? last_transfer : (last_transfer - 1);
    if (last_even >= m_TransferCount) {
        out1 = EvaluateSampleAtOffset(plan, last_even);
    }
    if (last_transfer >= 1 && last_odd >= m_TransferCount) {
        out2 = EvaluateSampleAtOffset(plan, last_odd);
    }
    return {out1, out2};
}

/**
 * @brief   Previews the delayed `OUT1` and `OUT2` sample values for a candidate external-clock polarity.
 * @param[in] v_in_now            Candidate input voltage, in Volts.
 * @param[in] pending_clock_high  Candidate clock polarity for the current trial step.
 * @return  Pair `{out1_sample, out2_sample}` before soft-clipping and clock feedthrough.
 */
std::pair<double, double> BbdDelayLine::PreviewExternalOutputs(const double v_in_now,
                                                               const bool pending_clock_high) const {
    double out1 = m_Out1Held;
    double out2 = m_Out2Held;
    if (pending_clock_high == m_IsClockHigh) {
        return {out1, out2};
    }
    const double cte_next = m_CteOneMinusAlpha * v_in_now + m_CteAlpha * m_CteState;
    const double delayed = (m_StageCount == 1) ? cte_next : m_Ring[m_WriteIndex];
    if ((m_TransferCount & 1ULL) == 0ULL) {
        out1 = delayed;
    } else {
        out2 = delayed;
    }
    return {out1, out2};
}

/**
 * @brief   Evaluates the small-signal frequency response `sinc * H_cte * delay` for both output taps.
 * @param[in] omega     Angular frequency in rad/s.
 * @param[in] clock_hz  DC linearization clock frequency in Hertz.
 * @return  Pair `{H_out1(j*omega), H_out2(j*omega)}` normalized to unit DC gain.
 */
std::pair<std::complex<double>, std::complex<double>> BbdDelayLine::EvaluateAcTransfers(const double omega,
                                                                                        const double clock_hz) const {
    if (clock_hz <= 0.0) {
        return {{1.0, 0.0}, {1.0, 0.0}};
    }
    const double ts = 0.5 / clock_hz;
    const double sinc_val = Sinc(omega * ts);
    const std::complex<double> z_inv = std::polar(1.0, -omega * ts);
    const std::complex<double> h_cte =
        (m_CteAlpha > 0.0) ? (m_CteOneMinusAlpha / (1.0 - m_CteAlpha * z_inv)) : std::complex<double>{1.0, 0.0};
    const double td0 = static_cast<double>(m_StageCount) * ts;
    return {sinc_val * h_cte * std::polar(1.0, -omega * td0), sinc_val * h_cte * std::polar(1.0, -omega * (td0 + ts))};
}

/**
 * @brief   Returns the timestamp of the last committed transient step.
 * @return  Committed simulation time in seconds.
 */
double BbdDelayLine::GetTime() const {
    return m_Time;
}

/**
 * @brief   Returns the total number of committed half-clock bucket transfers.
 * @return  Cumulative transfer count.
 */
std::uint64_t BbdDelayLine::GetTransferCount() const {
    return m_TransferCount;
}

/**
 * @brief   Returns the committed held input sample driving `OUT1`.
 * @return  Held sample voltage prior to soft-clipping and clock bleed.
 */
double BbdDelayLine::GetOut1Held() const {
    return m_Out1Held;
}

/**
 * @brief   Returns the committed held input sample driving `OUT2`.
 * @return  Held sample voltage prior to soft-clipping and clock bleed.
 */
double BbdDelayLine::GetOut2Held() const {
    return m_Out2Held;
}

/**
 * @brief   Reports the committed external-clock logic polarity.
 * @return  True when the clock state is high.
 */
bool BbdDelayLine::IsClockHigh() const {
    return m_IsClockHigh;
}

double BbdDelayLine::EvaluateSampleAtOffset(const BbdTransferPlan &plan, const std::uint64_t transfer_index) const {
    const std::uint64_t step_offset = transfer_index - m_TransferCount;
    const auto stage_u64 = static_cast<std::uint64_t>(m_StageCount);
    if (m_StageCount > 1 && step_offset + 1 <= stage_u64) {
        return m_Ring[(m_WriteIndex + step_offset) % m_StageCount];
    }
    const std::uint64_t cte_steps = (m_StageCount == 1) ? (step_offset + 1) : ((step_offset + 1) - stage_u64);
    return AdvanceCteRamp(m_CteState, plan.FirstInput, plan.InputSlope, cte_steps, m_CteAlpha, m_CteOneMinusAlpha);
}

void BbdDelayLine::AdvanceFullWrap(const BbdTransferPlan &plan) {
    const auto stage_u64 = static_cast<std::uint64_t>(m_StageCount);
    const auto [out1, out2] = PreviewInternalVcoOutputs(plan);
    const std::uint64_t skip_count = plan.TransferCount - stage_u64;
    double cte_state =
        AdvanceCteRamp(m_CteState, plan.FirstInput, plan.InputSlope, skip_count, m_CteAlpha, m_CteOneMinusAlpha);
    auto write_index = static_cast<std::size_t>((m_WriteIndex + skip_count) % m_StageCount);
    for (std::uint64_t j = skip_count; j < plan.TransferCount; ++j) {
        const double sample = plan.FirstInput + plan.InputSlope * static_cast<double>(j);
        cte_state = m_CteOneMinusAlpha * sample + m_CteAlpha * cte_state;
        m_Ring[write_index] = cte_state;
        write_index = (write_index + 1) % m_StageCount;
    }
    m_CteState = cte_state;
    m_WriteIndex = write_index;
    m_TransferCount += plan.TransferCount;
    m_Out1Held = out1;
    m_Out2Held = out2;
}

void BbdDelayLine::PushSingleBucket(const double sample) {
    m_CteState = m_CteOneMinusAlpha * sample + m_CteAlpha * m_CteState;
    const double delayed = (m_StageCount == 1) ? m_CteState : m_Ring[m_WriteIndex];
    m_Ring[m_WriteIndex] = m_CteState;
    m_WriteIndex = (m_WriteIndex + 1) % m_StageCount;
    if ((m_TransferCount & 1ULL) == 0ULL) {
        m_Out1Held = delayed;
    } else {
        m_Out2Held = delayed;
    }
    ++m_TransferCount;
}

} // namespace Nodalys
