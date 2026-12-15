/**
 * @file    laplace_device.cpp
 * @brief   Continuous-time rational transfer-function controlled source \f$H(s)\f$ in controllable canonical MNA form.
 */

#include "devices/sources/laplace_device.h"

#include "devices/stamp_helpers.h"
#include <algorithm>
#include <cstddef>
#include <utility>

namespace Nodalys {

/**
 * @brief   Constructs a continuous-time rational Laplace transfer-function controlled source.
 * @param[in] out_pos         Output positive MNA node unknown (`-1` for ground).
 * @param[in] out_neg         Output negative MNA node unknown (`-1` for ground).
 * @param[in] ctrl_pos        Controlling positive MNA node unknown (`-1` for ground).
 * @param[in] ctrl_neg        Controlling negative MNA node unknown (`-1` for ground).
 * @param[in] output_branch   Allocated output branch unknown when `is_voltage` is true, or `-1`.
 * @param[in] state_unknowns  Allocated MNA state unknowns \f$x_0, \dots, x_{n-1}\f$, one per pole order.
 * @param[in] is_voltage      True for a VCVS (`E`) realization, false for a VCCS (`G`) realization.
 * @param[in] params          Normalized or trimmed numerator and denominator coefficients in ascending powers of
 * \f$s\f$.
 */
LaplaceSourceDevice::LaplaceSourceDevice(const int out_pos,
                                         const int out_neg,
                                         const int ctrl_pos,
                                         const int ctrl_neg,
                                         const int output_branch,
                                         std::vector<int> state_unknowns,
                                         const bool is_voltage,
                                         const LaplaceSourceParameters &params)
    : m_OutPos(out_pos), m_OutNeg(out_neg), m_CtrlPos(ctrl_pos), m_CtrlNeg(ctrl_neg), m_OutputBranch(output_branch),
      m_StateUnknowns(std::move(state_unknowns)), m_IsVoltage(is_voltage) {
    const std::size_t order = m_StateUnknowns.size();
    const double lead = params.Denominator[order];
    const double b_lead = order < params.Numerator.size() ? params.Numerator[order] : 0.0;
    m_DirectFeedthrough = b_lead / lead;

    m_NormalizedDen.resize(order);
    m_OutputCoeffs.resize(order);
    for (std::size_t k = 0; k < order; ++k) {
        const double a_tilde = params.Denominator[k] / lead;
        const double b_tilde = (k < params.Numerator.size() ? params.Numerator[k] : 0.0) / lead;
        m_NormalizedDen[k] = a_tilde;
        m_OutputCoeffs[k] = b_tilde - m_DirectFeedthrough * a_tilde;
    }

    m_History.resize(order);
    m_SavedHistory.resize(order);
    m_Companions.resize(order);
}

void LaplaceSourceDevice::Stamp(MnaSystem &sys, const std::vector<double> & /*x*/, const TimeContext &time) {
    StampOutput(sys);
    StampStates(sys, time);
}

void LaplaceSourceDevice::StampAc(MnaSystem &reactive, const std::vector<double> & /*x_dc*/) const {
    for (const int state_unknown : m_StateUnknowns) {
        reactive.AddA(state_unknown, state_unknown, 1.0);
    }
}

double LaplaceSourceDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    double current = 0.0;
    if (m_IsVoltage) {
        current = x[static_cast<std::size_t>(m_OutputBranch)];
    } else {
        current = m_DirectFeedthrough * BranchVoltage(x, m_CtrlPos, m_CtrlNeg);
        for (std::size_t k = 0; k < m_StateUnknowns.size(); ++k) {
            current += m_OutputCoeffs[k] * x[static_cast<std::size_t>(m_StateUnknowns[k])];
        }
    }
    if (terminal == 0) {
        return current;
    }
    return terminal == 1 ? -current : 0.0;
}

std::complex<double> LaplaceSourceDevice::AcTerminalCurrent(const int terminal,
                                                            const std::vector<double> & /*x_dc*/,
                                                            const std::vector<std::complex<double>> &x_ac,
                                                            const double /*omega*/) const {
    std::complex<double> current{0.0, 0.0};
    if (m_IsVoltage) {
        current = x_ac[static_cast<std::size_t>(m_OutputBranch)];
    } else {
        current = m_DirectFeedthrough * AcBranchVoltage(x_ac, m_CtrlPos, m_CtrlNeg);
        for (std::size_t k = 0; k < m_StateUnknowns.size(); ++k) {
            current += m_OutputCoeffs[k] * x_ac[static_cast<std::size_t>(m_StateUnknowns[k])];
        }
    }
    if (terminal == 0) {
        return current;
    }
    return terminal == 1 ? -current : std::complex<double>{0.0, 0.0};
}

void LaplaceSourceDevice::ResetTransientState() {
    std::ranges::fill(m_History, ChargeHistory{});
    std::ranges::fill(m_SavedHistory, ChargeHistory{});
    std::ranges::fill(m_Companions, Companion{});
    m_HasCompanionStep = false;
}

void LaplaceSourceDevice::AcceptStep(const std::vector<double> &x) {
    for (std::size_t k = 0; k < m_StateUnknowns.size(); ++k) {
        const double state_val = x[static_cast<std::size_t>(m_StateUnknowns[k])];
        const double deriv =
            m_HasCompanionStep ? (m_Companions[k].Coefficient * state_val + m_Companions[k].Offset) : 0.0;
        m_History[k] = AdvanceHistory(m_History[k], state_val, deriv);
    }
    m_SavedHistory = m_History;
}

void LaplaceSourceDevice::RejectStep() {
    m_History = m_SavedHistory;
}

std::unique_ptr<Device> LaplaceSourceDevice::Clone() const {
    return std::make_unique<LaplaceSourceDevice>(*this);
}

void LaplaceSourceDevice::StampOutput(MnaSystem &sys) const {
    if (m_IsVoltage) {
        sys.AddA(m_OutPos, m_OutputBranch, 1.0);
        sys.AddA(m_OutNeg, m_OutputBranch, -1.0);
        sys.AddA(m_OutputBranch, m_OutPos, 1.0);
        sys.AddA(m_OutputBranch, m_OutNeg, -1.0);
        sys.AddA(m_OutputBranch, m_CtrlPos, -m_DirectFeedthrough);
        sys.AddA(m_OutputBranch, m_CtrlNeg, m_DirectFeedthrough);
        for (std::size_t k = 0; k < m_StateUnknowns.size(); ++k) {
            sys.AddA(m_OutputBranch, m_StateUnknowns[k], -m_OutputCoeffs[k]);
        }
        return;
    }
    sys.AddA(m_OutPos, m_CtrlPos, m_DirectFeedthrough);
    sys.AddA(m_OutPos, m_CtrlNeg, -m_DirectFeedthrough);
    sys.AddA(m_OutNeg, m_CtrlPos, -m_DirectFeedthrough);
    sys.AddA(m_OutNeg, m_CtrlNeg, m_DirectFeedthrough);
    for (std::size_t k = 0; k < m_StateUnknowns.size(); ++k) {
        sys.AddA(m_OutPos, m_StateUnknowns[k], m_OutputCoeffs[k]);
        sys.AddA(m_OutNeg, m_StateUnknowns[k], -m_OutputCoeffs[k]);
    }
}

void LaplaceSourceDevice::StampStates(MnaSystem &sys, const TimeContext &time) {
    const std::size_t order = m_StateUnknowns.size();
    if (order == 0) {
        m_HasCompanionStep = false;
        return;
    }
    if (time.IsTransient && time.UseInitialConditions && time.Time == 0.0) {
        m_HasCompanionStep = false;
        for (const int state_unknown : m_StateUnknowns) {
            sys.AddA(state_unknown, state_unknown, 1.0);
        }
        return;
    }
    m_HasCompanionStep = time.IsTransient;
    if (time.IsTransient) {
        for (std::size_t k = 0; k < order; ++k) {
            m_Companions[k] = MakeCompanion(m_History[k], time);
            sys.AddA(m_StateUnknowns[k], m_StateUnknowns[k], m_Companions[k].Coefficient);
            sys.AddRhs(m_StateUnknowns[k], -m_Companions[k].Offset);
        }
    }
    for (std::size_t k = 0; k + 1 < order; ++k) {
        sys.AddA(m_StateUnknowns[k], m_StateUnknowns[k + 1], -1.0);
    }
    const int last_row = m_StateUnknowns[order - 1];
    for (std::size_t j = 0; j < order; ++j) {
        sys.AddA(last_row, m_StateUnknowns[j], m_NormalizedDen[j]);
    }
    sys.AddA(last_row, m_CtrlPos, -1.0);
    sys.AddA(last_row, m_CtrlNeg, 1.0);
}

} // namespace Nodalys
