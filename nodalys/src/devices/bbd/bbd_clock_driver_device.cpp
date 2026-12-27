/**
 * @file    bbd_clock_driver_device.cpp
 * @brief   Two-phase BBD clock driver (MN3101 / MN3102) device with `FAST_CV` and `TWO_PHASE_CLOCK` modes.
 */

#include "devices/bbd/bbd_clock_driver_device.h"

#include "devices/stamp_helpers.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <utility>

namespace Nodalys {

namespace {

/// Turn-on knee voltage for the quiescent supply current characteristic, keeping `I_dd = 0` at `Vdd = 0`.
constexpr double VDD_KNEE_VOLTS = 0.5;
/// Fraction by which full `MOD` shrinks the oscillator hysteresis half-spread (roughly doubles frequency).
constexpr double MAX_SPREAD_REDUCTION = 0.5;

struct SupplyCurrentPoint {
    double Current = 0.0;
    double Conductance = 0.0;
};

struct OscThresholds {
    double Low = 0.0;
    double High = 0.0;
};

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

double ComputeNormalizedMod(const double v_mod, const BbdClockDriverParameters &params) {
    const double span = params.ModMaxVoltage - params.ModMinVoltage;
    if (span <= 0.0) {
        return 0.0;
    }
    return std::clamp((v_mod - params.ModMinVoltage) / span, 0.0, 1.0);
}

OscThresholds ComputeOscThresholds(const double v_mod, const double v_dd, const BbdClockDriverParameters &params) {
    const double u = ComputeNormalizedMod(v_mod, params);
    const double center = 0.5 * (params.OscLowThresholdRatio + params.OscHighThresholdRatio);
    const double base_half = 0.5 * (params.OscHighThresholdRatio - params.OscLowThresholdRatio);
    const double half = base_half * (1.0 - MAX_SPREAD_REDUCTION * u);
    return {
        .Low = (center - half) * v_dd,
        .High = (center + half) * v_dd,
    };
}

std::pair<double, double> EvaluateCvMapping(const double v_mod, const double v_dd, const BbdClockDriverParameters &p) {
    if (v_dd <= 0.0) {
        return {0.0, 0.0};
    }
    const double span_mod = p.ModMaxVoltage - p.ModMinVoltage;
    const double span_cv = p.CvOutMaxVoltage - p.CvOutMinVoltage;
    const double u = ComputeNormalizedMod(v_mod, p);
    const bool in_linear_range = (v_mod > p.ModMinVoltage) && (v_mod < p.ModMaxVoltage);
    const double d_cp1_d_mod = (in_linear_range && span_mod > 0.0) ? (span_cv / span_mod) : 0.0;
    return {p.CvOutMinVoltage + u * span_cv, d_cp1_d_mod};
}

void StampCoupledConductance(MnaSystem &sys,
                             const int out_node,
                             const int gnd_node,
                             const int ctrl_node,
                             const double gm) {
    if (gm == 0.0) {
        return;
    }
    sys.AddA(out_node, ctrl_node, -gm);
    sys.AddA(out_node, gnd_node, gm);
    sys.AddA(gnd_node, ctrl_node, gm);
    sys.AddA(gnd_node, gnd_node, -gm);
}

template <typename T>
T SelectDriverTerminalCurrent(const int terminal,
                              const T i_osc,
                              const T i_vdd,
                              const T i_cp1,
                              const T i_cp2,
                              const T i_vgg) {
    switch (terminal) {
    case 0:
        return i_osc;
    case 1:
        return T{0};
    case 2:
        return i_vdd;
    case 3:
        return -(i_osc + i_vdd + i_cp1 + i_cp2 + i_vgg);
    case 4:
        return i_cp1;
    case 5:
        return i_cp2;
    case 6:
        return i_vgg;
    default:
        return T{0};
    }
}

} // namespace

/**
 * @brief   Constructs a seven-terminal two-phase BBD clock driver device.
 * @param[in] osc_node  Oscillator RC timing MNA unknown (`-1` for ground).
 * @param[in] mod_node  Modulation CV input MNA unknown (`-1` for ground).
 * @param[in] vdd_node  Positive supply rail MNA unknown (`-1` for ground).
 * @param[in] gnd_node  Reference ground rail MNA unknown (`-1` for ground).
 * @param[in] cp1_node  First clock or CV output MNA unknown (`-1` for ground).
 * @param[in] cp2_node  Complementary clock or CV output MNA unknown (`-1` for ground).
 * @param[in] vgg_node  Gate bias output MNA unknown (`-1` for ground).
 * @param[in] params    Validated clock driver compact-model parameters.
 */
BbdClockDriverDevice::BbdClockDriverDevice(const int osc_node,
                                           const int mod_node,
                                           const int vdd_node,
                                           const int gnd_node,
                                           const int cp1_node,
                                           const int cp2_node,
                                           const int vgg_node,
                                           const BbdClockDriverParameters &params)
    : m_OscNode(osc_node), m_ModNode(mod_node), m_VddNode(vdd_node), m_GndNode(gnd_node), m_Cp1Node(cp1_node),
      m_Cp2Node(cp2_node), m_VggNode(vgg_node), m_Params(params),
      m_OscDriveConductance(1.0 / params.OscDriveResistance), m_OutputConductance(1.0 / params.OutputResistance) {
}

void BbdClockDriverDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) {
    if (time.IsTransientStart && !time.IsTransient) {
        ResetTransientState();
    }
    m_LastWasTransient = time.IsTransient;
    m_LastStartedFromUic = time.IsTransientStart && time.UseInitialConditions;

    const double v_osc = BranchVoltage(x, m_OscNode, m_GndNode);
    const double v_mod = BranchVoltage(x, m_ModNode, m_GndNode);
    const double v_dd = BranchVoltage(x, m_VddNode, m_GndNode);

    const SupplyCurrentPoint supply = EvaluateSupplyCurrent(v_dd, m_Params.SupplyCurrent);
    if (supply.Conductance > 0.0 || supply.Current > 0.0) {
        StampConductance(sys, m_VddNode, m_GndNode, supply.Conductance);
        StampCurrentSource(sys, m_VddNode, m_GndNode, supply.Current - supply.Conductance * v_dd);
    }

    if (!time.IsTransient) {
        m_PendingOscHigh = m_SavedIsOscHigh;
    } else if (m_Params.OutputMode == BbdClockOutputMode::TWO_PHASE_CLOCK && m_HasAcceptedStart) {
        m_PendingOscHigh = EvaluateNextOscState(v_osc, v_mod, v_dd, time.HoldDiscreteState);
    }

    const DriverTargets targets = ComputeTargets(v_mod, v_dd, time.IsTransient);
    if (!time.IsTransient) {
        m_DcCp1ModGain = targets.Cp1.ModDerivative;
        m_DcCp2ModGain = targets.Cp2.ModDerivative;
        m_DcCp1SupplyGain = targets.Cp1.SupplyDerivative;
        m_DcCp2SupplyGain = targets.Cp2.SupplyDerivative;
        m_DcVggSupplyGain = targets.Vgg.SupplyDerivative;
    }

    if (m_Params.OutputMode == BbdClockOutputMode::TWO_PHASE_CLOCK) {
        StampOutput(sys, m_OscNode, m_OscDriveConductance, targets.Osc, v_mod, v_dd);
    }
    StampOutput(sys, m_Cp1Node, m_OutputConductance, targets.Cp1, v_mod, v_dd);
    StampOutput(sys, m_Cp2Node, m_OutputConductance, targets.Cp2, v_mod, v_dd);
    StampOutput(sys, m_VggNode, m_OutputConductance, targets.Vgg, v_mod, v_dd);
}

double BbdClockDriverDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    const double v_osc = BranchVoltage(x, m_OscNode, m_GndNode);
    const double v_mod = BranchVoltage(x, m_ModNode, m_GndNode);
    const double v_dd = BranchVoltage(x, m_VddNode, m_GndNode);
    const DriverTargets targets = ComputeTargets(v_mod, v_dd, m_LastWasTransient);

    const double i_osc = (m_Params.OutputMode == BbdClockOutputMode::TWO_PHASE_CLOCK)
                           ? (m_OscDriveConductance * (v_osc - targets.Osc.Voltage))
                           : 0.0;
    const double i_vdd = EvaluateSupplyCurrent(v_dd, m_Params.SupplyCurrent).Current;
    const double i_cp1 = m_OutputConductance * (BranchVoltage(x, m_Cp1Node, m_GndNode) - targets.Cp1.Voltage);
    const double i_cp2 = m_OutputConductance * (BranchVoltage(x, m_Cp2Node, m_GndNode) - targets.Cp2.Voltage);
    const double i_vgg = m_OutputConductance * (BranchVoltage(x, m_VggNode, m_GndNode) - targets.Vgg.Voltage);
    return SelectDriverTerminalCurrent(terminal, i_osc, i_vdd, i_cp1, i_cp2, i_vgg);
}

std::complex<double> BbdClockDriverDevice::AcTerminalCurrent(const int terminal,
                                                             const std::vector<double> &x_dc,
                                                             const std::vector<std::complex<double>> &x_ac,
                                                             const double /*omega*/) const {
    const double g_dd =
        EvaluateSupplyCurrent(BranchVoltage(x_dc, m_VddNode, m_GndNode), m_Params.SupplyCurrent).Conductance;
    const std::complex<double> v_osc = AcBranchVoltage(x_ac, m_OscNode, m_GndNode);
    const std::complex<double> v_mod = AcBranchVoltage(x_ac, m_ModNode, m_GndNode);
    const std::complex<double> v_dd = AcBranchVoltage(x_ac, m_VddNode, m_GndNode);
    const std::complex<double> v_cp1 = AcBranchVoltage(x_ac, m_Cp1Node, m_GndNode);
    const std::complex<double> v_cp2 = AcBranchVoltage(x_ac, m_Cp2Node, m_GndNode);
    const std::complex<double> v_vgg = AcBranchVoltage(x_ac, m_VggNode, m_GndNode);

    const std::complex<double> i_osc =
        (m_Params.OutputMode == BbdClockOutputMode::TWO_PHASE_CLOCK) ? (m_OscDriveConductance * v_osc) : 0.0;
    const std::complex<double> i_vdd = g_dd * v_dd;
    const std::complex<double> i_cp1 =
        m_OutputConductance * (v_cp1 - m_DcCp1ModGain * v_mod - m_DcCp1SupplyGain * v_dd);
    const std::complex<double> i_cp2 =
        m_OutputConductance * (v_cp2 - m_DcCp2ModGain * v_mod - m_DcCp2SupplyGain * v_dd);
    const std::complex<double> i_vgg = m_OutputConductance * (v_vgg - m_DcVggSupplyGain * v_dd);
    return SelectDriverTerminalCurrent(terminal, i_osc, i_vdd, i_cp1, i_cp2, i_vgg);
}

void BbdClockDriverDevice::StampFrequencyDelta(const ComplexStamper & /*stamper*/, const double /*omega*/) const {
}

void BbdClockDriverDevice::ResetTransientState() {
    m_HasAcceptedStart = false;
    m_LastStartedFromUic = false;
    m_LastWasTransient = false;
    m_SavedIsOscHigh = false;
    m_PendingOscHigh = false;
}

void BbdClockDriverDevice::AcceptStep(const std::vector<double> &x) {
    if (m_Params.OutputMode != BbdClockOutputMode::TWO_PHASE_CLOCK) {
        m_HasAcceptedStart = true;
        return;
    }
    const double v_osc = BranchVoltage(x, m_OscNode, m_GndNode);
    const double v_mod = BranchVoltage(x, m_ModNode, m_GndNode);
    const double v_dd = BranchVoltage(x, m_VddNode, m_GndNode);

    if (!m_HasAcceptedStart) {
        const OscThresholds thresholds = ComputeOscThresholds(v_mod, v_dd, m_Params);
        m_SavedIsOscHigh = m_LastStartedFromUic && (v_dd > 0.0) && (v_osc >= thresholds.High);
        m_PendingOscHigh = m_SavedIsOscHigh;
        m_HasAcceptedStart = true;
        return;
    }
    m_SavedIsOscHigh = EvaluateNextOscState(v_osc, v_mod, v_dd, false);
    m_PendingOscHigh = m_SavedIsOscHigh;
}

void BbdClockDriverDevice::RejectStep() {
    m_PendingOscHigh = m_SavedIsOscHigh;
}

bool BbdClockDriverDevice::HasSwitched() const {
    if (m_Params.OutputMode != BbdClockOutputMode::TWO_PHASE_CLOCK || !m_HasAcceptedStart) {
        return false;
    }
    return m_PendingOscHigh != m_SavedIsOscHigh;
}

std::size_t BbdClockDriverDevice::EventCount() const {
    return (m_Params.OutputMode == BbdClockOutputMode::TWO_PHASE_CLOCK) ? 1 : 0;
}

double BbdClockDriverDevice::EvaluateEvent(const std::size_t index, const std::vector<double> &x) const {
    if (index != 0 || m_Params.OutputMode != BbdClockOutputMode::TWO_PHASE_CLOCK || !m_HasAcceptedStart) {
        return -1.0;
    }
    const double v_dd = BranchVoltage(x, m_VddNode, m_GndNode);
    if (v_dd <= 0.0) {
        return -1.0;
    }
    const double v_osc = BranchVoltage(x, m_OscNode, m_GndNode);
    const double v_mod = BranchVoltage(x, m_ModNode, m_GndNode);
    const OscThresholds thresholds = ComputeOscThresholds(v_mod, v_dd, m_Params);
    return m_SavedIsOscHigh ? (thresholds.Low - v_osc) : (v_osc - thresholds.High);
}

DeviceRoles BbdClockDriverDevice::GetRoles() {
    return {
        .Frequency = this,
        .Nonlinear = this,
        .Transient = this,
        .Event = (m_Params.OutputMode == BbdClockOutputMode::TWO_PHASE_CLOCK) ? this : nullptr,
    };
}

std::unique_ptr<Device> BbdClockDriverDevice::Clone() const {
    return std::make_unique<BbdClockDriverDevice>(*this);
}

bool BbdClockDriverDevice::EvaluateNextOscState(const double v_osc,
                                                const double v_mod,
                                                const double v_dd,
                                                const bool hold_discrete_state) const {
    if (hold_discrete_state || v_dd <= 0.0) {
        return m_SavedIsOscHigh;
    }
    const OscThresholds thresholds = ComputeOscThresholds(v_mod, v_dd, m_Params);
    if (!m_SavedIsOscHigh && v_osc >= thresholds.High) {
        return true;
    }
    if (m_SavedIsOscHigh && v_osc <= thresholds.Low) {
        return false;
    }
    return m_SavedIsOscHigh;
}

BbdClockDriverDevice::DriverTargets
BbdClockDriverDevice::ComputeTargets(const double v_mod, const double v_dd, const bool is_transient) const {
    const bool is_powered = v_dd > 0.0;
    const OutputDrive vgg = is_powered
                              ? OutputDrive{.Voltage = m_Params.VggRatio * v_dd, .SupplyDerivative = m_Params.VggRatio}
                              : OutputDrive{};

    if (m_Params.OutputMode == BbdClockOutputMode::FAST_CV) {
        const auto [v_cp1, d_mod] = EvaluateCvMapping(v_mod, v_dd, m_Params);
        const double v_cp2 = is_powered ? (m_Params.CvOutMinVoltage + m_Params.CvOutMaxVoltage - v_cp1) : 0.0;
        return {
            .Osc = {},
            .Cp1 = {.Voltage = v_cp1, .ModDerivative = d_mod},
            .Cp2 = {.Voltage = v_cp2, .ModDerivative = -d_mod},
            .Vgg = vgg,
        };
    }

    const bool osc_charges_high = is_powered && is_transient && m_HasAcceptedStart && !m_SavedIsOscHigh;
    // CP1/CP2 follow the tentative state so their jump lands on the same switching step where HasSwitched() resets
    // the dense-output history, while OSC stays on the committed state for chatter-free Newton convergence.
    const bool cp_high = is_transient ? m_PendingOscHigh : m_SavedIsOscHigh;
    const bool is_cp1_high = is_powered && cp_high;
    const bool is_cp2_high = is_powered && !cp_high;
    return {
        .Osc = osc_charges_high ? OutputDrive{.Voltage = v_dd, .SupplyDerivative = 1.0} : OutputDrive{},
        .Cp1 = is_cp1_high ? OutputDrive{.Voltage = v_dd, .SupplyDerivative = 1.0} : OutputDrive{},
        .Cp2 = is_cp2_high ? OutputDrive{.Voltage = v_dd, .SupplyDerivative = 1.0} : OutputDrive{},
        .Vgg = vgg,
    };
}

void BbdClockDriverDevice::StampOutput(MnaSystem &sys,
                                       const int out_node,
                                       const double conductance,
                                       const OutputDrive &drive,
                                       const double v_mod,
                                       const double v_dd) const {
    StampConductance(sys, out_node, m_GndNode, conductance);
    StampCoupledConductance(sys, out_node, m_GndNode, m_ModNode, conductance * drive.ModDerivative);
    StampCoupledConductance(sys, out_node, m_GndNode, m_VddNode, conductance * drive.SupplyDerivative);
    const double v_eq = drive.Voltage - drive.ModDerivative * v_mod - drive.SupplyDerivative * v_dd;
    StampCurrentSource(sys, m_GndNode, out_node, conductance * v_eq);
}

} // namespace Nodalys
