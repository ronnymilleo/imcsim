/**
 * @file    z_domain_device.cpp
 * @brief   Discrete-time rational transfer-function controlled source \f$H(z)\f$ with zero-order hold.
 */

#include "devices/sources/z_domain_device.h"

#include "devices/stamp_helpers.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <numeric>
#include <utility>

namespace Nodalys {

namespace {

constexpr double SAMPLE_MATCH_RELTOL = 1e-13;
constexpr double SAMPLE_MATCH_ABSTOL = 1e-21;
constexpr double SWITCH_CHANGE_RELTOL = 1e-12;

bool IsStrictlyAfter(const double candidate, const double reference) {
    return candidate
         > reference + SAMPLE_MATCH_RELTOL * std::max(std::fabs(candidate), std::fabs(reference)) + SAMPLE_MATCH_ABSTOL;
}

} // namespace

/**
 * @brief   Constructs a discrete-time Z-domain rational transfer-function controlled source.
 * @param[in] out_pos        Output positive MNA node unknown (`-1` for ground).
 * @param[in] out_neg        Output negative MNA node unknown (`-1` for ground).
 * @param[in] ctrl_pos       Controlling positive MNA node unknown (`-1` for ground).
 * @param[in] ctrl_neg       Controlling negative MNA node unknown (`-1` for ground).
 * @param[in] output_branch  Allocated output branch unknown (always for voltage sources, and for current sources
 *                           when \f$\sum a_k = 0\f$), or `-1`.
 * @param[in] is_voltage     True for a VCVS (`E`) realization, false for a VCCS (`G`) realization.
 * @param[in] params         Numerator/denominator coefficients in \f$z^{-1}\f$ and sampling frequency in Hertz.
 */
ZDomainSourceDevice::ZDomainSourceDevice(const int out_pos,
                                         const int out_neg,
                                         const int ctrl_pos,
                                         const int ctrl_neg,
                                         const int output_branch,
                                         const bool is_voltage,
                                         const ZDomainSourceParameters &params)
    : m_OutPos(out_pos), m_OutNeg(out_neg), m_CtrlPos(ctrl_pos), m_CtrlNeg(ctrl_neg), m_OutputBranch(output_branch),
      m_IsVoltage(is_voltage), m_SamplePeriod(1.0 / params.SampleRateHz) {
    const std::size_t max_len =
        std::max<std::size_t>({std::size_t{1}, params.Numerator.size(), params.Denominator.size()});
    m_Order = max_len - 1;
    const double a0 = params.Denominator.front();
    m_NormalizedNum.assign(max_len, 0.0);
    m_NormalizedDen.assign(max_len, 0.0);
    for (std::size_t k = 0; k < params.Numerator.size(); ++k) {
        m_NormalizedNum[k] = params.Numerator[k] / a0;
    }
    for (std::size_t k = 0; k < params.Denominator.size(); ++k) {
        m_NormalizedDen[k] = params.Denominator[k] / a0;
    }
    m_DcNumSum = std::accumulate(m_NormalizedNum.begin(), m_NormalizedNum.end(), 0.0);
    m_DcDenSum = std::accumulate(m_NormalizedDen.begin(), m_NormalizedDen.end(), 0.0);
    m_HasDcPole = std::fabs(m_DcDenSum) == 0.0;
    m_DcGain = m_HasDcPole ? 0.0 : (m_DcNumSum / m_DcDenSum);
    m_AcceptedState.assign(m_Order, 0.0);
}

void ZDomainSourceDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) {
    if (time.IsTransientStart && !time.IsTransient) {
        m_HasAcceptedStart = false;
        m_AcceptedSampleIndex = 0;
        std::ranges::fill(m_AcceptedState, 0.0);
        m_AcceptedHeldOutput = 0.0;
    }
    m_LastWasTransient = time.IsTransient;
    m_LastStartedFromUic = time.IsTransientStart && time.UseInitialConditions;

    const bool sample_now =
        time.IsTransient && ((time.IsTransientStart && time.UseInitialConditions) || HasReachedNextSample(time.Time));
    const double w0 = m_AcceptedState.empty() ? 0.0 : m_AcceptedState[0];
    if (time.IsTransient) {
        m_LastStepSampled = sample_now;
        m_PendingOutput =
            sample_now ? (m_NormalizedNum[0] * BranchVoltage(x, m_CtrlPos, m_CtrlNeg) + w0) : m_AcceptedHeldOutput;
    } else {
        m_LastStepSampled = false;
    }

    if (m_OutputBranch >= 0) {
        StampOutputBranchBase(sys, time.IsTransient);
        if (!time.IsTransient && m_HasDcPole) {
            return;
        }
    }
    if (!time.IsTransient) {
        StampDc(sys);
    } else {
        StampTransient(sys, sample_now, w0);
    }
}

double ZDomainSourceDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    double current = 0.0;
    if (m_OutputBranch >= 0) {
        current = x[static_cast<std::size_t>(m_OutputBranch)];
    } else if (m_LastWasTransient) {
        current = m_AcceptedHeldOutput;
    } else {
        current = m_DcGain * BranchVoltage(x, m_CtrlPos, m_CtrlNeg);
    }
    if (terminal == 0) {
        return current;
    }
    return terminal == 1 ? -current : 0.0;
}

std::complex<double> ZDomainSourceDevice::AcTerminalCurrent(const int terminal,
                                                            const std::vector<double> & /*x_dc*/,
                                                            const std::vector<std::complex<double>> &x_ac,
                                                            const double omega) const {
    std::complex<double> current{0.0, 0.0};
    if (m_OutputBranch >= 0) {
        current = x_ac[static_cast<std::size_t>(m_OutputBranch)];
    } else {
        const auto [num_w, den_w] = EvaluateFrequencyTerms(omega);
        const std::complex<double> transfer = num_w / den_w;
        current = transfer * AcBranchVoltage(x_ac, m_CtrlPos, m_CtrlNeg);
    }
    if (terminal == 0) {
        return current;
    }
    return terminal == 1 ? -current : std::complex<double>{0.0, 0.0};
}

void ZDomainSourceDevice::StampFrequencyDelta(const ComplexStamper &stamper, const double omega) const {
    const auto [num_w, den_w] = EvaluateFrequencyTerms(omega);
    if (m_HasDcPole) {
        if (m_IsVoltage) {
            stamper.Add(m_OutputBranch, m_OutPos, den_w);
            stamper.Add(m_OutputBranch, m_OutNeg, -den_w);
        } else {
            stamper.Add(m_OutputBranch, m_OutputBranch, den_w);
        }
        const std::complex<double> d_num = num_w - m_DcNumSum;
        stamper.Add(m_OutputBranch, m_CtrlPos, -d_num);
        stamper.Add(m_OutputBranch, m_CtrlNeg, d_num);
        return;
    }
    const std::complex<double> delta = (num_w / den_w) - m_DcGain;
    if (m_IsVoltage) {
        stamper.Add(m_OutputBranch, m_CtrlPos, -delta);
        stamper.Add(m_OutputBranch, m_CtrlNeg, delta);
        return;
    }
    stamper.Add(m_OutPos, m_CtrlPos, delta);
    stamper.Add(m_OutPos, m_CtrlNeg, -delta);
    stamper.Add(m_OutNeg, m_CtrlPos, -delta);
    stamper.Add(m_OutNeg, m_CtrlNeg, delta);
}

void ZDomainSourceDevice::ResetTransientState() {
    std::ranges::fill(m_AcceptedState, 0.0);
    m_AcceptedSampleIndex = 0;
    m_AcceptedHeldOutput = 0.0;
    m_PendingOutput = 0.0;
    m_HasAcceptedStart = false;
    m_LastStartedFromUic = false;
    m_LastWasTransient = false;
    m_LastStepSampled = false;
}

void ZDomainSourceDevice::AcceptStep(const std::vector<double> &x) {
    const double u = BranchVoltage(x, m_CtrlPos, m_CtrlNeg);
    if (!m_HasAcceptedStart) {
        m_HasAcceptedStart = true;
        m_AcceptedSampleIndex = 0;
        std::ranges::fill(m_AcceptedState, 0.0);
        if (m_LastStartedFromUic) {
            const double y0 = m_NormalizedNum[0] * u;
            m_AcceptedHeldOutput = y0;
            m_PendingOutput = y0;
            m_LastStepSampled = false;
            AdvanceFilterState(u, y0);
            return;
        }
        double y0 = m_DcGain * u;
        if (m_HasDcPole) {
            y0 = m_IsVoltage ? BranchVoltage(x, m_OutPos, m_OutNeg) : x[static_cast<std::size_t>(m_OutputBranch)];
        }
        for (std::size_t i = m_Order; i > 0; --i) {
            const std::size_t idx = i - 1;
            const double next_state = (idx + 1 < m_Order) ? m_AcceptedState[idx + 1] : 0.0;
            m_AcceptedState[idx] = m_NormalizedNum[idx + 1] * u - m_NormalizedDen[idx + 1] * y0 + next_state;
        }
        m_AcceptedHeldOutput = y0;
        m_PendingOutput = y0;
        m_LastStepSampled = false;
        return;
    }
    if (!m_LastStepSampled) {
        return;
    }
    const double w0 = m_AcceptedState.empty() ? 0.0 : m_AcceptedState[0];
    const double y = m_NormalizedNum[0] * u + w0;
    AdvanceFilterState(u, y);
    m_AcceptedHeldOutput = y;
    m_PendingOutput = y;
    m_LastStepSampled = false;
    ++m_AcceptedSampleIndex;
}

void ZDomainSourceDevice::RejectStep() {
    m_LastStepSampled = false;
    m_PendingOutput = m_AcceptedHeldOutput;
}

bool ZDomainSourceDevice::HasSwitched() const {
    if (!m_LastStepSampled) {
        return false;
    }
    return std::fabs(m_PendingOutput - m_AcceptedHeldOutput)
         > SWITCH_CHANGE_RELTOL * std::max(1.0, std::fabs(m_AcceptedHeldOutput));
}

double ZDomainSourceDevice::NextBreakpoint(const double time) const {
    std::size_t k =
        std::max(m_AcceptedSampleIndex + 1, static_cast<std::size_t>(std::floor(time / m_SamplePeriod)) + 1);
    while (!IsStrictlyAfter(static_cast<double>(k) * m_SamplePeriod, time)) {
        ++k;
    }
    return static_cast<double>(k) * m_SamplePeriod;
}

double ZDomainSourceDevice::MaxTimeStep(const double /*stop_time*/) const {
    return m_SamplePeriod;
}

std::unique_ptr<Device> ZDomainSourceDevice::Clone() const {
    return std::make_unique<ZDomainSourceDevice>(*this);
}

bool ZDomainSourceDevice::HasReachedNextSample(const double time) const {
    const double next_time = static_cast<double>(m_AcceptedSampleIndex + 1) * m_SamplePeriod;
    return !IsStrictlyAfter(next_time, time);
}

std::pair<std::complex<double>, std::complex<double>>
ZDomainSourceDevice::EvaluateFrequencyTerms(const double omega) const {
    const std::complex<double> z_inv = std::polar(1.0, -omega * m_SamplePeriod);
    std::complex<double> num_w{0.0, 0.0};
    std::complex<double> den_w{0.0, 0.0};
    for (std::size_t k = m_Order + 1; k > 0; --k) {
        const std::size_t idx = k - 1;
        num_w = num_w * z_inv + m_NormalizedNum[idx];
        den_w = den_w * z_inv + m_NormalizedDen[idx];
    }
    return {num_w, den_w};
}

void ZDomainSourceDevice::StampControlledCurrent(MnaSystem &sys, const double gain) const {
    sys.AddA(m_OutPos, m_CtrlPos, gain);
    sys.AddA(m_OutPos, m_CtrlNeg, -gain);
    sys.AddA(m_OutNeg, m_CtrlPos, -gain);
    sys.AddA(m_OutNeg, m_CtrlNeg, gain);
}

void ZDomainSourceDevice::AdvanceFilterState(const double input, const double output) {
    for (std::size_t i = 0; i + 1 < m_Order; ++i) {
        m_AcceptedState[i] = m_NormalizedNum[i + 1] * input - m_NormalizedDen[i + 1] * output + m_AcceptedState[i + 1];
    }
    if (m_Order > 0) {
        m_AcceptedState[m_Order - 1] = m_NormalizedNum[m_Order] * input - m_NormalizedDen[m_Order] * output;
    }
}

void ZDomainSourceDevice::StampDc(MnaSystem &sys) const {
    if (m_OutputBranch < 0) {
        StampControlledCurrent(sys, m_DcGain);
        return;
    }
    const double gain = m_HasDcPole ? m_DcNumSum : m_DcGain;
    sys.AddA(m_OutputBranch, m_CtrlPos, -gain);
    sys.AddA(m_OutputBranch, m_CtrlNeg, gain);
}

void ZDomainSourceDevice::StampOutputBranchBase(MnaSystem &sys, const bool is_transient) const {
    sys.AddA(m_OutPos, m_OutputBranch, 1.0);
    sys.AddA(m_OutNeg, m_OutputBranch, -1.0);
    if (!is_transient && m_HasDcPole) {
        StampDc(sys);
        return;
    }
    if (m_IsVoltage) {
        sys.AddA(m_OutputBranch, m_OutPos, 1.0);
        sys.AddA(m_OutputBranch, m_OutNeg, -1.0);
    } else {
        sys.AddA(m_OutputBranch, m_OutputBranch, 1.0);
    }
}

void ZDomainSourceDevice::StampTransient(MnaSystem &sys, const bool sample_now, const double w0) const {
    if (m_OutputBranch >= 0) {
        if (sample_now) {
            sys.AddA(m_OutputBranch, m_CtrlPos, -m_NormalizedNum[0]);
            sys.AddA(m_OutputBranch, m_CtrlNeg, m_NormalizedNum[0]);
            sys.AddRhs(m_OutputBranch, w0);
        } else {
            sys.AddRhs(m_OutputBranch, m_AcceptedHeldOutput);
        }
        return;
    }
    if (sample_now) {
        StampControlledCurrent(sys, m_NormalizedNum[0]);
        StampCurrentSource(sys, m_OutPos, m_OutNeg, w0);
    } else {
        StampCurrentSource(sys, m_OutPos, m_OutNeg, m_AcceptedHeldOutput);
    }
}

} // namespace Nodalys
