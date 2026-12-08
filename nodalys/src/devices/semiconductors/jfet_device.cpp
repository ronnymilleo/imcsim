/**
 * @file    jfet_device.cpp
 * @brief   SPICE Shichman-Hodges JFET compact model (NJF/PJF).
 */

#include "devices/semiconductors/jfet_device.h"

#include <cmath>

namespace Nodalys {

/**
 * @brief   Constructs an N-channel or P-channel Shichman-Hodges JFET (`J` element).
 * @param[in] drain            External drain MNA unknown index.
 * @param[in] gate             External gate MNA unknown index.
 * @param[in] source           External source MNA unknown index.
 * @param[in] internal_drain   Internal drain unknown index (negative if \f$R_D = 0\f$).
 * @param[in] internal_source  Internal source unknown index (negative if \f$R_S = 0\f$).
 * @param[in] parameters       Nominal JFET model parameters.
 * @param[in] pjf              True for P-channel PJF, false for N-channel NJF.
 */
JfetDevice::JfetDevice(const int drain,
                       const int gate,
                       const int source,
                       const int internal_drain,
                       const int internal_source,
                       const JfetParameters parameters,
                       const bool pjf)
    : m_Drain(drain), m_Gate(gate), m_Source(source), m_D(internal_drain >= 0 ? internal_drain : drain),
      m_S(internal_source >= 0 ? internal_source : source), m_Given(parameters), m_Parameters(parameters), m_Pjf(pjf) {
    ApplyTemperature(m_Thermal);
}

void JfetDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) {
    StampSeriesResistor(sys, m_Drain, m_D, m_Parameters.DrainResistance);
    StampSeriesResistor(sys, m_Source, m_S, m_Parameters.SourceResistance);

    const FetChannelFrame frame =
        EvaluateSymmetricFetChannel(m_Gate, m_D, m_S, m_Pjf, x, [this](const double vgs, const double vds) {
            return EvaluateChannel(vgs, vds);
        });
    StampFetChannel(sys, m_Gate, frame, x);

    const double vgs = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_S);
    const double vgd = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_D);
    const FetGateDiode d_gs = EvaluateFetGateDiode(vgs, frame.Polarity, m_Parameters.GateSaturationCurrent, m_Vt);
    const FetGateDiode d_gd = EvaluateFetGateDiode(vgd, frame.Polarity, m_Parameters.GateSaturationCurrent, m_Vt);
    StampNortonBranch(sys, m_Gate, m_S, d_gs.Conductance, d_gs.Current, vgs);
    StampNortonBranch(sys, m_Gate, m_D, d_gd.Conductance, d_gd.Current, vgd);
    StampDepletionCaps(sys, vgs, vgd, time);
}

void JfetDevice::StampAc(MnaSystem &reactive, const std::vector<double> &x_dc) const {
    const double vgs = NodeVoltage(x_dc, m_Gate) - NodeVoltage(x_dc, m_S);
    const double vgd = NodeVoltage(x_dc, m_Gate) - NodeVoltage(x_dc, m_D);
    if (m_Parameters.GateSourceCapacitance > 0.0) {
        StampConductance(reactive,
                         m_Gate,
                         m_S,
                         EvaluateGateDepletion(vgs, m_Parameters.GateSourceCapacitance).Capacitance);
    }
    if (m_Parameters.GateDrainCapacitance > 0.0) {
        StampConductance(reactive,
                         m_Gate,
                         m_D,
                         EvaluateGateDepletion(vgd, m_Parameters.GateDrainCapacitance).Capacitance);
    }
}

void JfetDevice::StampCharge(MnaSystem &sys, const std::vector<double> &x) const {
    const double pol = m_Pjf ? -1.0 : 1.0;
    const double vgs = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_S);
    const double vgd = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_D);
    if (m_Parameters.GateSourceCapacitance > 0.0) {
        const DepletionCharge q = EvaluateGateDepletion(vgs, m_Parameters.GateSourceCapacitance);
        StampNortonBranch(sys, m_Gate, m_S, q.Capacitance, pol * q.Charge, vgs);
    }
    if (m_Parameters.GateDrainCapacitance > 0.0) {
        const DepletionCharge q = EvaluateGateDepletion(vgd, m_Parameters.GateDrainCapacitance);
        StampNortonBranch(sys, m_Gate, m_D, q.Capacitance, pol * q.Charge, vgd);
    }
}

bool JfetDevice::Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const {
    const bool lim_gs = LimitFetGateJunction(x_new, x_old, m_Gate, m_S, m_Pjf, m_Critical, m_Vt);
    const bool lim_gd = LimitFetGateJunction(x_new, x_old, m_Gate, m_D, m_Pjf, m_Critical, m_Vt);
    return lim_gs || lim_gd;
}

double JfetDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    const FetChannelFrame frame =
        EvaluateSymmetricFetChannel(m_Gate, m_D, m_S, m_Pjf, x, [this](const double vgs, const double vds) {
            return EvaluateChannel(vgs, vds);
        });
    const double ch_signed = frame.Polarity * frame.Conduction.Current;
    const double ch_into_drain = frame.IsReversed ? -ch_signed : ch_signed;
    const double vgs = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_S);
    const double vgd = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_D);
    const double igs = EvaluateFetGateDiode(vgs, frame.Polarity, m_Parameters.GateSaturationCurrent, m_Vt).Current
                     + m_Gcgs * vgs + m_Ieqgs;
    const double igd = EvaluateFetGateDiode(vgd, frame.Polarity, m_Parameters.GateSaturationCurrent, m_Vt).Current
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

double JfetDevice::TerminalCharge(const int terminal, const std::vector<double> &x) const {
    const double pol = m_Pjf ? -1.0 : 1.0;
    const double q_gs =
        pol
        * EvaluateGateDepletion(NodeVoltage(x, m_Gate) - NodeVoltage(x, m_S), m_Parameters.GateSourceCapacitance)
              .Charge;
    const double q_gd =
        pol
        * EvaluateGateDepletion(NodeVoltage(x, m_Gate) - NodeVoltage(x, m_D), m_Parameters.GateDrainCapacitance).Charge;
    switch (terminal) {
    case 0:
        return -q_gd;
    case 1:
        return q_gs + q_gd;
    default:
        return -q_gs;
    }
}

std::complex<double> JfetDevice::AcTerminalCurrent(const int terminal,
                                                   const std::vector<double> &x_dc,
                                                   const std::vector<std::complex<double>> &x_ac,
                                                   const double omega) const {
    const FetChannelFrame frame =
        EvaluateSymmetricFetChannel(m_Gate, m_D, m_S, m_Pjf, x_dc, [this](const double vgs, const double vds) {
            return EvaluateChannel(vgs, vds);
        });
    const double vgs = NodeVoltage(x_dc, m_Gate) - NodeVoltage(x_dc, m_S);
    const double vgd = NodeVoltage(x_dc, m_Gate) - NodeVoltage(x_dc, m_D);
    const double g_gs = EvaluateFetGateDiode(vgs, frame.Polarity, m_Parameters.GateSaturationCurrent, m_Vt).Conductance;
    const double g_gd = EvaluateFetGateDiode(vgd, frame.Polarity, m_Parameters.GateSaturationCurrent, m_Vt).Conductance;
    const double c_gs = EvaluateGateDepletion(vgs, m_Parameters.GateSourceCapacitance).Capacitance;
    const double c_gd = EvaluateGateDepletion(vgd, m_Parameters.GateDrainCapacitance).Capacitance;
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

double JfetDevice::OutputNoiseVariance(const std::vector<double> &x_dc,
                                       const std::vector<std::complex<double>> &adjoint,
                                       const double frequency_hz) const {
    const FetChannelFrame frame =
        EvaluateSymmetricFetChannel(m_Gate, m_D, m_S, m_Pjf, x_dc, [this](const double vgs, const double vds) {
            return EvaluateChannel(vgs, vds);
        });
    const double igs = std::fabs(EvaluateFetGateDiode(NodeVoltage(x_dc, m_Gate) - NodeVoltage(x_dc, m_S),
                                                      frame.Polarity,
                                                      m_Parameters.GateSaturationCurrent,
                                                      m_Vt)
                                     .Current);
    const double igd = std::fabs(EvaluateFetGateDiode(NodeVoltage(x_dc, m_Gate) - NodeVoltage(x_dc, m_D),
                                                      frame.Polarity,
                                                      m_Parameters.GateSaturationCurrent,
                                                      m_Vt)
                                     .Current);
    return ComputeFetOutputNoise(m_Thermal,
                                 adjoint,
                                 {.ExtDrain = m_Drain,
                                  .IntDrain = m_D,
                                  .ExtSource = m_Source,
                                  .IntSource = m_S,
                                  .Gate = m_Gate,
                                  .DrainResistance = m_Parameters.DrainResistance,
                                  .SourceResistance = m_Parameters.SourceResistance,
                                  .FlickerCoeff = m_Parameters.FlickerNoiseCoeff,
                                  .FlickerExponent = m_Parameters.FlickerNoiseExponent,
                                  .GateShotCurrentSum = igs + igd,
                                  .Channel = frame.Conduction},
                                 frequency_hz);
}

void JfetDevice::AcceptStep(const std::vector<double> &x) {
    if (!HasCapacitance()) {
        return;
    }
    const double pol = m_Pjf ? -1.0 : 1.0;
    const double vgs = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_S);
    const double vgd = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_D);
    m_HistoryGs = AdvanceHistory(m_HistoryGs,
                                 pol * EvaluateGateDepletion(vgs, m_Parameters.GateSourceCapacitance).Charge,
                                 m_Gcgs * vgs + m_Ieqgs);
    m_HistoryGd = AdvanceHistory(m_HistoryGd,
                                 pol * EvaluateGateDepletion(vgd, m_Parameters.GateDrainCapacitance).Charge,
                                 m_Gcgd * vgd + m_Ieqgd);
    m_SavedHistoryGs = m_HistoryGs;
    m_SavedHistoryGd = m_HistoryGd;
}

void JfetDevice::RejectStep() {
    m_HistoryGs = m_SavedHistoryGs;
    m_HistoryGd = m_SavedHistoryGd;
}

void JfetDevice::SetTemperature(const ThermalConditions &thermal) {
    ApplyTemperature(thermal);
}

std::unique_ptr<Device> JfetDevice::Clone() const {
    return std::make_unique<JfetDevice>(*this);
}

bool JfetDevice::HasCapacitance() const {
    return m_Parameters.GateSourceCapacitance > 0.0 || m_Parameters.GateDrainCapacitance > 0.0;
}

void JfetDevice::ApplyTemperature(const ThermalConditions &thermal) {
    constexpr double PERCENT_TO_UNIT = 0.01;
    constexpr double JFET_DEPL_M = 0.5;
    m_Thermal = thermal;
    m_Parameters = m_Given;
    const double dt = thermal.TemperatureKelvin - thermal.NominalKelvin;
    m_Parameters.ThresholdVoltage = m_Given.ThresholdVoltage + m_Given.VtoTempCoeff * dt;
    m_Parameters.Beta = m_Given.Beta * std::exp(m_Given.BetaTempCoeff * PERCENT_TO_UNIT * dt);
    const double log_is = GetSaturationCurrentLogRatio(thermal, 1.11, 3.0);
    m_Parameters.GateSaturationCurrent = m_Given.GateSaturationCurrent * std::exp(log_is);
    m_Parameters.GateJunctionPotential = GetJunctionPotential(thermal, m_Given.GateJunctionPotential);
    m_Parameters.GateSourceCapacitance =
        GetJunctionCapacitance(thermal, m_Given.GateSourceCapacitance, m_Given.GateJunctionPotential, JFET_DEPL_M);
    m_Parameters.GateDrainCapacitance =
        GetJunctionCapacitance(thermal, m_Given.GateDrainCapacitance, m_Given.GateJunctionPotential, JFET_DEPL_M);
    m_Vt = GetThermalVoltage(thermal);
    m_Critical = PnCriticalVoltage(std::max(m_Parameters.GateSaturationCurrent, 1e-30), m_Vt);
}

FetChannel JfetDevice::EvaluateChannel(const double vgs_eff, const double vds_eff) const {
    const double vov = vgs_eff - m_Parameters.ThresholdVoltage;
    if (vov <= 0.0 || vds_eff <= 0.0) {
        return {};
    }
    const double beta = m_Parameters.Beta;
    const double lambda = m_Parameters.ChannelModulation;
    const double mod = 1.0 + lambda * vds_eff;
    if (vds_eff < vov) {
        const double core = vds_eff * (2.0 * vov - vds_eff);
        return {.Current = beta * core * mod,
                .Gm = 2.0 * beta * vds_eff * mod,
                .Gds = 2.0 * beta * (vov - vds_eff) * mod + beta * core * lambda};
    }
    return {.Current = beta * vov * vov * mod, .Gm = 2.0 * beta * vov * mod, .Gds = beta * vov * vov * lambda};
}

DepletionCharge JfetDevice::EvaluateGateDepletion(const double v_gate_other, const double cj0) const {
    constexpr double JFET_DEPL_M = 0.5;
    const double pol = m_Pjf ? -1.0 : 1.0;
    return EvaluateDepletion(pol * v_gate_other,
                             cj0,
                             m_Parameters.GateJunctionPotential,
                             JFET_DEPL_M,
                             m_Parameters.DepletionCapCoeff);
}

void JfetDevice::StampDepletionCaps(MnaSystem &sys, const double vgs, const double vgd, const TimeContext &time) {
    m_Gcgs = m_Ieqgs = m_Gcgd = m_Ieqgd = 0.0;
    if (!time.IsTransient || !HasCapacitance()) {
        return;
    }
    const double pol = m_Pjf ? -1.0 : 1.0;
    if (m_Parameters.GateSourceCapacitance > 0.0) {
        const DepletionCharge q = EvaluateGateDepletion(vgs, m_Parameters.GateSourceCapacitance);
        const ChargeCompanion c = ChargeModel(q.Capacitance, pol * q.Charge, vgs, m_HistoryGs, time);
        m_Gcgs = c.Conductance;
        m_Ieqgs = c.EquivalentCurrent;
        StampConductance(sys, m_Gate, m_S, m_Gcgs);
        StampCurrentSource(sys, m_Gate, m_S, m_Ieqgs);
    }
    if (m_Parameters.GateDrainCapacitance > 0.0) {
        const DepletionCharge q = EvaluateGateDepletion(vgd, m_Parameters.GateDrainCapacitance);
        const ChargeCompanion c = ChargeModel(q.Capacitance, pol * q.Charge, vgd, m_HistoryGd, time);
        m_Gcgd = c.Conductance;
        m_Ieqgd = c.EquivalentCurrent;
        StampConductance(sys, m_Gate, m_D, m_Gcgd);
        StampCurrentSource(sys, m_Gate, m_D, m_Ieqgd);
    }
}

} // namespace Nodalys
