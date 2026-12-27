/**
 * @file    junction_fet_device.cpp
 * @brief   Shared junction- and Schottky-gate FET device base (series resistances, gate diodes, depletion
 *          capacitances, and noise).
 */

#include "devices/semiconductors/junction_fet_device.h"

#include <algorithm>
#include <cmath>

namespace Nodalys {

namespace {

constexpr double GATE_DEPL_GRADING = 0.5;
constexpr double SILICON_BANDGAP_EV = 1.11;
constexpr double SATURATION_TEMP_EXPONENT = 3.0;
constexpr double MIN_CRITICAL_IS_AMPS = 1e-30;

} // namespace

void JunctionFetDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) {
    StampSeriesResistor(sys, m_Drain, m_D, m_GateParameters.DrainResistance);
    StampSeriesResistor(sys, m_Source, m_S, m_GateParameters.SourceResistance);

    const FetChannelFrame frame =
        EvaluateSymmetricFetChannel(m_Gate, m_D, m_S, m_IsPChannel, x, [this](const double vgs, const double vds) {
            return EvaluateChannel(vgs, vds);
        });
    StampFetChannel(sys, m_Gate, frame, x);

    const double vgs = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_S);
    const double vgd = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_D);
    const FetGateDiode d_gs = EvaluateFetGateDiode(vgs, frame.Polarity, m_GateParameters.GateSaturationCurrent, m_Vt);
    const FetGateDiode d_gd = EvaluateFetGateDiode(vgd, frame.Polarity, m_GateParameters.GateSaturationCurrent, m_Vt);
    StampNortonBranch(sys, m_Gate, m_S, d_gs.Conductance, d_gs.Current, vgs);
    StampNortonBranch(sys, m_Gate, m_D, d_gd.Conductance, d_gd.Current, vgd);
    StampDepletionCaps(sys, vgs, vgd, time);
}

void JunctionFetDevice::StampAc(MnaSystem &reactive, const std::vector<double> &x_dc) const {
    const double vgs = NodeVoltage(x_dc, m_Gate) - NodeVoltage(x_dc, m_S);
    const double vgd = NodeVoltage(x_dc, m_Gate) - NodeVoltage(x_dc, m_D);
    if (m_GateParameters.GateSourceCapacitance > 0.0) {
        StampConductance(reactive,
                         m_Gate,
                         m_S,
                         EvaluateGateDepletion(vgs, m_GateParameters.GateSourceCapacitance).Capacitance);
    }
    if (m_GateParameters.GateDrainCapacitance > 0.0) {
        StampConductance(reactive,
                         m_Gate,
                         m_D,
                         EvaluateGateDepletion(vgd, m_GateParameters.GateDrainCapacitance).Capacitance);
    }
}

void JunctionFetDevice::StampCharge(MnaSystem &sys, const std::vector<double> &x) const {
    const double pol = m_IsPChannel ? -1.0 : 1.0;
    const double vgs = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_S);
    const double vgd = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_D);
    if (m_GateParameters.GateSourceCapacitance > 0.0) {
        const DepletionCharge q = EvaluateGateDepletion(vgs, m_GateParameters.GateSourceCapacitance);
        StampNortonBranch(sys, m_Gate, m_S, q.Capacitance, pol * q.Charge, vgs);
    }
    if (m_GateParameters.GateDrainCapacitance > 0.0) {
        const DepletionCharge q = EvaluateGateDepletion(vgd, m_GateParameters.GateDrainCapacitance);
        StampNortonBranch(sys, m_Gate, m_D, q.Capacitance, pol * q.Charge, vgd);
    }
}

bool JunctionFetDevice::Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const {
    const bool is_gs_limited = LimitFetGateJunction(x_new, x_old, m_Gate, m_S, m_IsPChannel, m_Critical, m_Vt);
    const bool is_gd_limited = LimitFetGateJunction(x_new, x_old, m_Gate, m_D, m_IsPChannel, m_Critical, m_Vt);
    return is_gs_limited || is_gd_limited;
}

double JunctionFetDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    const FetChannelFrame frame =
        EvaluateSymmetricFetChannel(m_Gate, m_D, m_S, m_IsPChannel, x, [this](const double vgs, const double vds) {
            return EvaluateChannel(vgs, vds);
        });
    const double ch_signed = frame.Polarity * frame.Conduction.Current;
    const double ch_into_drain = frame.IsReversed ? -ch_signed : ch_signed;
    const double vgs = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_S);
    const double vgd = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_D);
    const double igs = EvaluateFetGateDiode(vgs, frame.Polarity, m_GateParameters.GateSaturationCurrent, m_Vt).Current
                     + m_Gcgs * vgs + m_Ieqgs;
    const double igd = EvaluateFetGateDiode(vgd, frame.Polarity, m_GateParameters.GateSaturationCurrent, m_Vt).Current
                     + m_Gcgd * vgd + m_Ieqgd;
    switch (terminal) {
    case 0:
        return ch_into_drain - igd;
    case 1:
        return igs + igd;
    default:
        return -ch_into_drain - igs;
    }
}

double JunctionFetDevice::TerminalCharge(const int terminal, const std::vector<double> &x) const {
    const double pol = m_IsPChannel ? -1.0 : 1.0;
    const double q_gs =
        pol
        * EvaluateGateDepletion(NodeVoltage(x, m_Gate) - NodeVoltage(x, m_S), m_GateParameters.GateSourceCapacitance)
              .Charge;
    const double q_gd =
        pol
        * EvaluateGateDepletion(NodeVoltage(x, m_Gate) - NodeVoltage(x, m_D), m_GateParameters.GateDrainCapacitance)
              .Charge;
    switch (terminal) {
    case 0:
        return -q_gd;
    case 1:
        return q_gs + q_gd;
    default:
        return -q_gs;
    }
}

std::complex<double> JunctionFetDevice::AcTerminalCurrent(const int terminal,
                                                          const std::vector<double> &x_dc,
                                                          const std::vector<std::complex<double>> &x_ac,
                                                          const double omega) const {
    const FetChannelFrame frame =
        EvaluateSymmetricFetChannel(m_Gate, m_D, m_S, m_IsPChannel, x_dc, [this](const double vgs, const double vds) {
            return EvaluateChannel(vgs, vds);
        });
    const double vgs = NodeVoltage(x_dc, m_Gate) - NodeVoltage(x_dc, m_S);
    const double vgd = NodeVoltage(x_dc, m_Gate) - NodeVoltage(x_dc, m_D);
    const double g_gs =
        EvaluateFetGateDiode(vgs, frame.Polarity, m_GateParameters.GateSaturationCurrent, m_Vt).Conductance;
    const double g_gd =
        EvaluateFetGateDiode(vgd, frame.Polarity, m_GateParameters.GateSaturationCurrent, m_Vt).Conductance;
    const double c_gs = EvaluateGateDepletion(vgs, m_GateParameters.GateSourceCapacitance).Capacitance;
    const double c_gd = EvaluateGateDepletion(vgd, m_GateParameters.GateDrainCapacitance).Capacitance;
    const std::complex<double> i_ch = ComputeAcFetChannelIntoDrain(frame, m_Gate, x_ac);
    const std::complex<double> igs_ac =
        std::complex<double>(g_gs, omega * c_gs) * (AcNodeVoltage(x_ac, m_Gate) - AcNodeVoltage(x_ac, m_S));
    const std::complex<double> igd_ac =
        std::complex<double>(g_gd, omega * c_gd) * (AcNodeVoltage(x_ac, m_Gate) - AcNodeVoltage(x_ac, m_D));
    switch (terminal) {
    case 0:
        return i_ch - igd_ac;
    case 1:
        return igs_ac + igd_ac;
    default:
        return -i_ch - igs_ac;
    }
}

double JunctionFetDevice::OutputNoiseVariance(const std::vector<double> &x_dc,
                                              const std::vector<std::complex<double>> &adjoint,
                                              const double frequency_hz) const {
    const FetChannelFrame frame =
        EvaluateSymmetricFetChannel(m_Gate, m_D, m_S, m_IsPChannel, x_dc, [this](const double vgs, const double vds) {
            return EvaluateChannel(vgs, vds);
        });
    const double igs = std::fabs(EvaluateFetGateDiode(NodeVoltage(x_dc, m_Gate) - NodeVoltage(x_dc, m_S),
                                                      frame.Polarity,
                                                      m_GateParameters.GateSaturationCurrent,
                                                      m_Vt)
                                     .Current);
    const double igd = std::fabs(EvaluateFetGateDiode(NodeVoltage(x_dc, m_Gate) - NodeVoltage(x_dc, m_D),
                                                      frame.Polarity,
                                                      m_GateParameters.GateSaturationCurrent,
                                                      m_Vt)
                                     .Current);
    return ComputeFetOutputNoise(m_Thermal,
                                 adjoint,
                                 {.ExtDrain = m_Drain,
                                  .IntDrain = m_D,
                                  .ExtSource = m_Source,
                                  .IntSource = m_S,
                                  .Gate = m_Gate,
                                  .DrainResistance = m_GateParameters.DrainResistance,
                                  .SourceResistance = m_GateParameters.SourceResistance,
                                  .FlickerCoeff = m_GateParameters.FlickerNoiseCoeff,
                                  .FlickerExponent = m_GateParameters.FlickerNoiseExponent,
                                  .GateShotCurrentSum = igs + igd,
                                  .Channel = frame.Conduction},
                                 frequency_hz);
}

void JunctionFetDevice::ResetTransientState() {
    m_HistoryGs = {};
    m_SavedHistoryGs = {};
    m_HistoryGd = {};
    m_SavedHistoryGd = {};
    m_Gcgs = m_Ieqgs = m_Gcgd = m_Ieqgd = 0.0;
}

void JunctionFetDevice::AcceptStep(const std::vector<double> &x) {
    if (!HasCapacitance()) {
        return;
    }
    const double pol = m_IsPChannel ? -1.0 : 1.0;
    const double vgs = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_S);
    const double vgd = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_D);
    m_HistoryGs = AdvanceHistory(m_HistoryGs,
                                 pol * EvaluateGateDepletion(vgs, m_GateParameters.GateSourceCapacitance).Charge,
                                 m_Gcgs * vgs + m_Ieqgs);
    m_HistoryGd = AdvanceHistory(m_HistoryGd,
                                 pol * EvaluateGateDepletion(vgd, m_GateParameters.GateDrainCapacitance).Charge,
                                 m_Gcgd * vgd + m_Ieqgd);
    m_SavedHistoryGs = m_HistoryGs;
    m_SavedHistoryGd = m_HistoryGd;
}

void JunctionFetDevice::RejectStep() {
    m_HistoryGs = m_SavedHistoryGs;
    m_HistoryGd = m_SavedHistoryGd;
}

void JunctionFetDevice::SetTemperature(const ThermalConditions &thermal) {
    ApplyGateTemperature(thermal);
}

/**
 * @brief   Initializes terminal nodes, polarity, and temperature-scaled gate-junction parameters.
 * @param[in] drain            External drain MNA unknown index.
 * @param[in] gate             External gate MNA unknown index.
 * @param[in] source           External source MNA unknown index.
 * @param[in] internal_drain   Internal drain unknown index (negative if \f$R_D = 0\f$).
 * @param[in] internal_source  Internal source unknown index (negative if \f$R_S = 0\f$).
 * @param[in] gate_parameters  Nominal gate-junction, series-resistance, and flicker-noise parameters.
 * @param[in] is_p_channel     True for P-channel polarity, false for N-channel polarity.
 */
JunctionFetDevice::JunctionFetDevice(const int drain,
                                     const int gate,
                                     const int source,
                                     const int internal_drain,
                                     const int internal_source,
                                     const JunctionFetGateParameters &gate_parameters,
                                     const bool is_p_channel)
    : m_Drain(drain), m_Gate(gate), m_Source(source), m_D(internal_drain >= 0 ? internal_drain : drain),
      m_S(internal_source >= 0 ? internal_source : source), m_GivenGate(gate_parameters),
      m_GateParameters(gate_parameters), m_IsPChannel(is_p_channel) {
    ApplyGateTemperature(m_Thermal);
}

/**
 * @brief   Seeds an uninitialized depletion-mode FET drain at the saturation pinch-off knee.
 * @details At the zero initial guess, `vds = 0` places a depletion-mode FET in the deep triode region where `Gm = 0`
 *          and `Gds` is large, so a differential pair cannot follow a common-mode jump on iteration 1 and pinches off
 *          on iteration 2. Seeding `vd` so `vds_eff = vov = -VTO` starts the device at full `Gm` with minimal `Gds`
 *          and reverse-biases the gate-drain junction (`v_gd = VTO`).
 * @param[in,out] x                  Initial guess vector updated in place when all three terminals start at zero.
 * @param[in]     threshold_voltage  Temperature-adjusted threshold voltage \f$V_{TO}\f$ in Volts.
 */
void JunctionFetDevice::SeedSaturationDrain(std::vector<double> &x, const double threshold_voltage) const {
    if (threshold_voltage >= 0.0 || m_D < 0 || m_D == m_S || m_D == m_Gate) {
        return;
    }
    if (NodeVoltage(x, m_D) == 0.0 && NodeVoltage(x, m_Gate) == 0.0 && NodeVoltage(x, m_S) == 0.0) {
        x[static_cast<std::size_t>(m_D)] = m_IsPChannel ? threshold_voltage : -threshold_voltage;
    }
}

bool JunctionFetDevice::HasCapacitance() const {
    return m_GateParameters.GateSourceCapacitance > 0.0 || m_GateParameters.GateDrainCapacitance > 0.0;
}

void JunctionFetDevice::ApplyGateTemperature(const ThermalConditions &thermal) {
    m_Thermal = thermal;
    m_GateParameters = m_GivenGate;
    const double log_is = GetSaturationCurrentLogRatio(thermal, SILICON_BANDGAP_EV, SATURATION_TEMP_EXPONENT);
    m_GateParameters.GateSaturationCurrent = m_GivenGate.GateSaturationCurrent * std::exp(log_is);
    m_GateParameters.GateJunctionPotential = GetJunctionPotential(thermal, m_GivenGate.GateJunctionPotential);
    m_GateParameters.GateSourceCapacitance = GetJunctionCapacitance(thermal,
                                                                    m_GivenGate.GateSourceCapacitance,
                                                                    m_GivenGate.GateJunctionPotential,
                                                                    GATE_DEPL_GRADING);
    m_GateParameters.GateDrainCapacitance = GetJunctionCapacitance(thermal,
                                                                   m_GivenGate.GateDrainCapacitance,
                                                                   m_GivenGate.GateJunctionPotential,
                                                                   GATE_DEPL_GRADING);
    m_Vt = GetThermalVoltage(thermal);
    m_Critical = PnCriticalVoltage(std::max(m_GateParameters.GateSaturationCurrent, MIN_CRITICAL_IS_AMPS), m_Vt);
}

DepletionCharge JunctionFetDevice::EvaluateGateDepletion(const double v_gate_other, const double cj0) const {
    const double pol = m_IsPChannel ? -1.0 : 1.0;
    return EvaluateDepletion(pol * v_gate_other,
                             cj0,
                             m_GateParameters.GateJunctionPotential,
                             GATE_DEPL_GRADING,
                             m_GateParameters.DepletionCapCoeff);
}

void JunctionFetDevice::StampDepletionCaps(MnaSystem &sys,
                                           const double vgs,
                                           const double vgd,
                                           const TimeContext &time) {
    m_Gcgs = m_Ieqgs = m_Gcgd = m_Ieqgd = 0.0;
    if (!time.IsTransient || !HasCapacitance()) {
        return;
    }
    const double pol = m_IsPChannel ? -1.0 : 1.0;
    if (m_GateParameters.GateSourceCapacitance > 0.0) {
        const DepletionCharge q = EvaluateGateDepletion(vgs, m_GateParameters.GateSourceCapacitance);
        const ChargeCompanion c = ChargeModel(q.Capacitance, pol * q.Charge, vgs, m_HistoryGs, time);
        m_Gcgs = c.Conductance;
        m_Ieqgs = c.EquivalentCurrent;
        StampConductance(sys, m_Gate, m_S, m_Gcgs);
        StampCurrentSource(sys, m_Gate, m_S, m_Ieqgs);
    }
    if (m_GateParameters.GateDrainCapacitance > 0.0) {
        const DepletionCharge q = EvaluateGateDepletion(vgd, m_GateParameters.GateDrainCapacitance);
        const ChargeCompanion c = ChargeModel(q.Capacitance, pol * q.Charge, vgd, m_HistoryGd, time);
        m_Gcgd = c.Conductance;
        m_Ieqgd = c.EquivalentCurrent;
        StampConductance(sys, m_Gate, m_D, m_Gcgd);
        StampCurrentSource(sys, m_Gate, m_D, m_Ieqgd);
    }
}

} // namespace Nodalys
