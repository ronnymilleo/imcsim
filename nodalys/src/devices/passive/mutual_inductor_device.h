/**
 * @file    mutual_inductor_device.h
 * @brief   Generalized N-winding magnetically coupled inductor device supporting arbitrary symmetric inductance
 * matrices.
 */

#ifndef NODALYS_DEVICES_PASSIVE_MUTUAL_INDUCTOR_DEVICE_H
#define NODALYS_DEVICES_PASSIVE_MUTUAL_INDUCTOR_DEVICE_H

#include "devices/device.h"
#include <complex>
#include <memory>
#include <vector>

namespace Nodalys {

/**
 * @struct  MutualWinding
 * @brief   One winding of a magnetically coupled inductor group, with its terminals, branch unknown, and initial
 * current.
 */
struct MutualWinding {
    int NodeA = -1;
    int NodeB = -1;
    int Branch = -1;
    double InitialCurrent = 0.0;
    bool HasInitial = false;
};

/**
 * @class   MutualInductorDevice
 * @brief   N magnetically coupled inductors sharing a symmetric inductance matrix \f$\mathbf{L}\f$.
 * @details For \f$N \ge 2\f$ windings, the constitutive law is \f$\mathbf{v} = \frac{d\boldsymbol{\phi}}{dt}\f$ with
 *          flux vector \f$\phi_r = \sum_{c=0}^{N-1} L_{r,c} i_c\f$ where \f$L_{r,r} = L_r\f$ and
 *          \f$L_{r,c} = k_{r,c}\sqrt{L_r L_c}\f$. At DC operating point each winding stamps an exact short; in
 * transient each winding uses a flux-history companion model; and in AC each winding stamps \f$-L_{r,c}\f$ into the
 *          reactive matrix.
 */
class MutualInductorDevice : public Device, public TransientDevice {
public:
    MutualInductorDevice(std::vector<MutualWinding> windings, std::vector<double> inductance_matrix);

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    void StampAc(MnaSystem &reactive, const std::vector<double> &x_dc) const override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;
    void ResetTransientState() override;
    void AcceptStep(const std::vector<double> &x) override;
    void RejectStep() override;

    [[nodiscard]] DeviceRoles GetRoles() override { return {.Transient = this}; }

    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    std::vector<MutualWinding> m_Windings;
    std::vector<double> m_InductanceMatrix; ///< Row-major symmetric \f$N \times N\f$ matrix \f$\mathbf{L}\f$.
    std::vector<ChargeHistory> m_Histories;
    std::vector<ChargeHistory> m_SavedHistories;

    void InitHistories();
};

} // namespace Nodalys

#endif // NODALYS_DEVICES_PASSIVE_MUTUAL_INDUCTOR_DEVICE_H
