/**
 * @file    mutual_inductor_device.cpp
 * @brief   Generalized N-winding magnetically coupled inductor device supporting arbitrary symmetric inductance
 * matrices.
 */

#include "devices/passive/mutual_inductor_device.h"

#include "devices/stamp_helpers.h"
#include <cstddef>
#include <utility>

namespace Nodalys {

namespace {

/// Stiff series resistance used at t = 0 with `uic` to enforce a winding's initial current.
constexpr double UIC_RESISTANCE = 1e9;

double ComputeWindingFlux(const std::vector<MutualWinding> &windings,
                          const std::vector<double> &inductance_matrix,
                          const std::size_t row,
                          const std::vector<double> &x) {
    const std::size_t count = windings.size();
    double flux = 0.0;
    for (std::size_t col = 0; col < count; ++col) {
        flux += inductance_matrix[row * count + col] * x[static_cast<std::size_t>(windings[col].Branch)];
    }
    return flux;
}

} // namespace

/**
 * @brief   Constructs an N-winding magnetically coupled inductor device.
 * @param[in] windings           Ordered winding descriptors (`NodeA`, `NodeB`, `Branch`, and optional initial current).
 * @param[in] inductance_matrix  Row-major symmetric \f$N \times N\f$ inductance matrix \f$\mathbf{L}\f$ in Henries.
 */
MutualInductorDevice::MutualInductorDevice(std::vector<MutualWinding> windings, std::vector<double> inductance_matrix)
    : m_Windings(std::move(windings)), m_InductanceMatrix(std::move(inductance_matrix)), m_Histories(m_Windings.size()),
      m_SavedHistories(m_Windings.size()) {
    InitHistories();
}

void MutualInductorDevice::Stamp(MnaSystem &sys, const std::vector<double> & /*x*/, const TimeContext &time) {
    const std::size_t count = m_Windings.size();
    for (std::size_t row = 0; row < count; ++row) {
        const MutualWinding &winding = m_Windings[row];
        sys.AddA(winding.NodeA, winding.Branch, 1.0);
        sys.AddA(winding.NodeB, winding.Branch, -1.0);
        sys.AddA(winding.Branch, winding.NodeA, 1.0);
        sys.AddA(winding.Branch, winding.NodeB, -1.0);
        if (!time.IsTransient) {
            continue;
        }
        if (time.UseInitialConditions && winding.HasInitial && time.Time == 0.0) {
            sys.AddA(winding.Branch, winding.Branch, -UIC_RESISTANCE);
            sys.AddRhs(winding.Branch, -UIC_RESISTANCE * winding.InitialCurrent);
            continue;
        }
        const Companion companion = MakeCompanion(m_Histories[row], time);
        for (std::size_t col = 0; col < count; ++col) {
            sys.AddA(winding.Branch,
                     m_Windings[col].Branch,
                     -companion.Coefficient * m_InductanceMatrix[row * count + col]);
        }
        sys.AddRhs(winding.Branch, companion.Offset);
    }
}

void MutualInductorDevice::StampAc(MnaSystem &reactive, const std::vector<double> & /*x_dc*/) const {
    const std::size_t count = m_Windings.size();
    for (std::size_t row = 0; row < count; ++row) {
        for (std::size_t col = 0; col < count; ++col) {
            reactive.AddA(m_Windings[row].Branch, m_Windings[col].Branch, -m_InductanceMatrix[row * count + col]);
        }
    }
}

double MutualInductorDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    if (terminal < 0 || static_cast<std::size_t>(terminal) >= m_Windings.size()) {
        return 0.0;
    }
    const int branch = m_Windings[static_cast<std::size_t>(terminal)].Branch;
    return x[static_cast<std::size_t>(branch)];
}

std::complex<double> MutualInductorDevice::AcTerminalCurrent(const int terminal,
                                                             const std::vector<double> & /*x_dc*/,
                                                             const std::vector<std::complex<double>> &x_ac,
                                                             const double /*omega*/) const {
    if (terminal < 0 || static_cast<std::size_t>(terminal) >= m_Windings.size()) {
        return {0.0, 0.0};
    }
    const int branch = m_Windings[static_cast<std::size_t>(terminal)].Branch;
    return x_ac[static_cast<std::size_t>(branch)];
}

void MutualInductorDevice::ResetTransientState() {
    InitHistories();
}

void MutualInductorDevice::AcceptStep(const std::vector<double> &x) {
    const std::size_t count = m_Windings.size();
    for (std::size_t row = 0; row < count; ++row) {
        const MutualWinding &winding = m_Windings[row];
        const double flux = ComputeWindingFlux(m_Windings, m_InductanceMatrix, row, x);
        m_Histories[row] = AdvanceHistory(m_Histories[row], flux, BranchVoltage(x, winding.NodeA, winding.NodeB));
    }
    m_SavedHistories = m_Histories;
}

void MutualInductorDevice::RejectStep() {
    m_Histories = m_SavedHistories;
}

std::unique_ptr<Device> MutualInductorDevice::Clone() const {
    return std::make_unique<MutualInductorDevice>(*this);
}

void MutualInductorDevice::InitHistories() {
    const std::size_t count = m_Windings.size();
    m_Histories.assign(count, {});
    for (std::size_t row = 0; row < count; ++row) {
        double initial_flux = 0.0;
        for (std::size_t col = 0; col < count; ++col) {
            const double initial_current = m_Windings[col].HasInitial ? m_Windings[col].InitialCurrent : 0.0;
            initial_flux += m_InductanceMatrix[row * count + col] * initial_current;
        }
        m_Histories[row].Charge = initial_flux;
    }
    m_SavedHistories = m_Histories;
}

} // namespace Nodalys
