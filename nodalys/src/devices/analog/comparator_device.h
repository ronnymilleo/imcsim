/**
 * @file    comparator_device.h
 * @brief   Smooth differentiable analog voltage comparator (LM311 / LM393 / TLV3501) device for Nodalys.
 */

#ifndef NODALYS_COMPARATOR_DEVICE_H
#define NODALYS_COMPARATOR_DEVICE_H

#include "devices/device.h"
#include "nodalys/comparator_types.h"
#include <complex>
#include <memory>
#include <vector>

namespace Nodalys {

/**
 * @class   ComparatorDevice
 * @brief   Five-terminal analog voltage comparator (`IN+`, `IN-`, `VDD`, `VEE`, `OUT`).
 * @details Uses a smooth \f$C^\infty\f$ \f$\tanh\f$ decision threshold with an optional internal state node carrying
 *          first-order RC propagation delay and regenerative hysteresis. Supports OP, DC, AC, transient, and Harmonic
 *          Balance (refused when hysteresis is enabled). External terminal currents sum identically to zero across all
 *          five pins.
 */
class ComparatorDevice : public Device, public NonlinearDevice, public TransientDevice {
public:
    ComparatorDevice(int in_pos_node,
                     int in_neg_node,
                     int vdd_node,
                     int vee_node,
                     int out_node,
                     int state_node,
                     const ComparatorParameters &params);

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    void StampAc(MnaSystem &reactive, const std::vector<double> &x_dc) const override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;

    // NonlinearDevice role
    bool SupportsHarmonicBalance() const override;
    bool Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const override;
    void StampCharge(MnaSystem &sys, const std::vector<double> &x) const override;

    // TransientDevice role
    void ResetTransientState() override;
    void AcceptStep(const std::vector<double> &x) override;
    void RejectStep() override;

    [[nodiscard]] DeviceRoles GetRoles() override;
    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    /// Evaluated branch currents, internal state equation terms, and exact partial derivatives at one iterate.
    struct BranchResult {
        double Current = 0.0;
        double GOut = 0.0;
        double GSup = 0.0;
        double GState = 0.0;
        double GIn = 0.0;
    };

    struct Evaluation {
        double SupplyCurrent = 0.0;
        double SupplyConductance = 0.0;
        double InputCurrent = 0.0;
        double LeakageCurrent = 0.0;
        double TargetState = 0.0;
        double TargetDerivIn = 0.0;
        double TargetDerivState = 0.0;
        BranchResult Snk;
        BranchResult Src;
    };

    int m_InPosNode;
    int m_InNegNode;
    int m_VddNode;
    int m_VeeNode;
    int m_OutNode;
    int m_StateNode;
    ComparatorParameters m_Params;

    double m_InputConductance = 0.0;
    double m_SinkConductance = 0.0;
    double m_LeakageConductance = 0.0;
    double m_ThresholdWidth = 0.0;
    double m_FilterCapacitance = 0.0;

    double m_CapConductance = 0.0;
    double m_CapEquivalent = 0.0;
    ChargeHistory m_History;
    ChargeHistory m_SavedHistory;

    [[nodiscard]] bool HasDelayState() const;
    [[nodiscard]] BranchResult EvaluateBranch(double dv,
                                              double logic_weight,
                                              double dlogic_dstate,
                                              double supply_gate,
                                              double dsupply_gate,
                                              double dtarget_din) const;
    [[nodiscard]] Evaluation Evaluate(const std::vector<double> &x) const;
    void
    StampStateEquation(MnaSystem &sys, const Evaluation &eval, double v_d, double v_state, const TimeContext &time);
    void StampOutputBranches(MnaSystem &sys,
                             const Evaluation &eval,
                             double v_d,
                             double v_sup,
                             double v_state,
                             double v_out_vee,
                             double v_vdd_out) const;
};

} // namespace Nodalys

#endif // NODALYS_COMPARATOR_DEVICE_H
