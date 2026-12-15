/**
 * @file    vdmos_device.cpp
 * @brief   Power VDMOS transistor compact model with internal gate resistance, nonlinear Miller capacitance, and body
 *          diode.
 */

#include "devices/semiconductors/vdmos_device.h"

#include "devices/semiconductors/mosfet_device.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace Nodalys {

namespace {

constexpr int DIODE_ANODE = 0;
constexpr int DIODE_CATHODE = 1;

DiodeDevice MakeVdmosBodyDiode(const int intrinsic_drain,
                               const int source,
                               const int internal_body,
                               const DiodeParameters &parameters,
                               const bool p_channel) {
    const MosfetDevice::BodyDiodeNodes nodes = MosfetDevice::FindBodyDiodeNodes(intrinsic_drain, source, p_channel);
    return {nodes.Anode, nodes.Cathode, internal_body, parameters};
}

} // namespace

/**
 * @brief   Constructs an N-channel or P-channel power VDMOS transistor (`VDMOS` `.model`).
 * @param[in] drain            External drain MNA unknown index.
 * @param[in] gate             External gate MNA unknown index.
 * @param[in] source           External source MNA unknown index.
 * @param[in] internal_drain   Internal drain unknown index (negative if \f$R_D = 0\f$).
 * @param[in] internal_gate    Internal gate unknown index (negative if \f$R_G = 0\f$).
 * @param[in] internal_source  Internal source unknown index (negative if \f$R_S = 0\f$).
 * @param[in] internal_body    Internal body-diode node index (negative if diode \f$R_B = 0\f$).
 * @param[in] parameters       Nominal VDMOS parameters.
 * @param[in] p_channel        True for P-channel VDMOS, false for N-channel.
 */
VdmosDevice::VdmosDevice(const int drain,
                         const int gate,
                         const int source,
                         const int internal_drain,
                         const int internal_gate,
                         const int internal_source,
                         const int internal_body,
                         const VdmosParameters parameters,
                         const bool p_channel)
    : m_Drain(drain), m_Gate(gate), m_Source(source), m_D(internal_drain >= 0 ? internal_drain : drain),
      m_G(internal_gate >= 0 ? internal_gate : gate), m_S(internal_source >= 0 ? internal_source : source),
      m_BodyDiode(MakeVdmosBodyDiode(m_D, source, internal_body, parameters.BodyDiode, p_channel)), m_Given(parameters),
      m_Parameters(parameters), m_PChannel(p_channel) {
    ApplyTemperature(m_Thermal);
}

void VdmosDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) {
    StampSeriesResistor(sys, m_Drain, m_D, m_Parameters.DrainResistance);
    StampSeriesResistor(sys, m_Gate, m_G, m_Parameters.GateResistance);
    StampSeriesResistor(sys, m_Source, m_S, m_Parameters.SourceResistance);

    const FetChannelFrame frame =
        EvaluateSymmetricFetChannel(m_G, m_D, m_S, m_PChannel, x, [this](const double vgs, const double vds) {
            return EvaluateChannel(vgs, vds);
        });
    StampFetChannel(sys, m_G, frame, x);
    m_BodyDiode.Stamp(sys, x, time);
    StampGateCapacitances(sys,
                          NodeVoltage(x, m_G) - NodeVoltage(x, m_S),
                          NodeVoltage(x, m_G) - NodeVoltage(x, m_D),
                          time);
}

void VdmosDevice::StampAc(MnaSystem &reactive, const std::vector<double> &x_dc) const {
    m_BodyDiode.StampAc(reactive, x_dc);
    if (m_Parameters.GateSourceCapacitance > 0.0) {
        StampConductance(reactive, m_G, m_S, m_Parameters.GateSourceCapacitance);
    }
    const double c_gd = EvaluateMillerGd(NodeVoltage(x_dc, m_G) - NodeVoltage(x_dc, m_D)).Capacitance;
    if (c_gd > 0.0) {
        StampConductance(reactive, m_G, m_D, c_gd);
    }
}

void VdmosDevice::StampCharge(MnaSystem &sys, const std::vector<double> &x) const {
    m_BodyDiode.StampCharge(sys, x);
    const double vgs = NodeVoltage(x, m_G) - NodeVoltage(x, m_S);
    const double vgd = NodeVoltage(x, m_G) - NodeVoltage(x, m_D);
    if (m_Parameters.GateSourceCapacitance > 0.0) {
        StampConductance(sys, m_G, m_S, m_Parameters.GateSourceCapacitance);
    }
    const DepletionCharge gd = EvaluateMillerGd(vgd);
    if (gd.Capacitance > 0.0 || gd.Charge != 0.0) {
        StampNortonBranch(sys, m_G, m_D, gd.Capacitance, gd.Charge, vgd);
    }
}

bool VdmosDevice::Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const {
    return m_BodyDiode.Limit(x_new, x_old);
}

double VdmosDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    const FetChannelFrame frame =
        EvaluateSymmetricFetChannel(m_G, m_D, m_S, m_PChannel, x, [this](const double vgs, const double vds) {
            return EvaluateChannel(vgs, vds);
        });
    const double ch_signed = frame.Polarity * frame.Conduction.Current;
    const double ch_into_drain = frame.IsReversed ? -ch_signed : ch_signed;
    const double diode_into_drain = m_BodyDiode.TerminalCurrent(GetBodyDiodeDrainTerminal(), x);
    const double igs = m_Gcgs * (NodeVoltage(x, m_G) - NodeVoltage(x, m_S)) + m_Ieqgs;
    const double igd = m_Gcgd * (NodeVoltage(x, m_G) - NodeVoltage(x, m_D)) + m_Ieqgd;
    switch (terminal) {
    case 0:
        return ch_into_drain + diode_into_drain - igd;
    case 1:
        return igs + igd;
    default:
        return -(ch_into_drain + diode_into_drain) - igs;
    }
}

double VdmosDevice::TerminalCharge(const int terminal, const std::vector<double> &x) const {
    const double q_gs = m_Parameters.GateSourceCapacitance * (NodeVoltage(x, m_G) - NodeVoltage(x, m_S));
    const double q_gd = EvaluateMillerGd(NodeVoltage(x, m_G) - NodeVoltage(x, m_D)).Charge;
    const double q_diode = m_BodyDiode.TerminalCharge(GetBodyDiodeDrainTerminal(), x);
    switch (terminal) {
    case 0:
        return -q_gd + q_diode;
    case 1:
        return q_gs + q_gd;
    default:
        return -q_gs - q_diode;
    }
}

std::complex<double> VdmosDevice::AcTerminalCurrent(const int terminal,
                                                    const std::vector<double> &x_dc,
                                                    const std::vector<std::complex<double>> &x_ac,
                                                    const double omega) const {
    const FetChannelFrame frame =
        EvaluateSymmetricFetChannel(m_G, m_D, m_S, m_PChannel, x_dc, [this](const double vgs, const double vds) {
            return EvaluateChannel(vgs, vds);
        });
    const std::complex<double> ch_into_drain = ComputeAcFetChannelIntoDrain(frame, m_G, x_ac);
    const std::complex<double> diode_into_drain =
        m_BodyDiode.AcTerminalCurrent(GetBodyDiodeDrainTerminal(), x_dc, x_ac, omega);
    const std::complex<double> vg_ac = AcNodeVoltage(x_ac, m_G);
    const double c_gd = EvaluateMillerGd(NodeVoltage(x_dc, m_G) - NodeVoltage(x_dc, m_D)).Capacitance;
    const std::complex<double> igs_ac =
        std::complex<double>(0.0, omega * m_Parameters.GateSourceCapacitance) * (vg_ac - AcNodeVoltage(x_ac, m_S));
    const std::complex<double> igd_ac = std::complex<double>(0.0, omega * c_gd) * (vg_ac - AcNodeVoltage(x_ac, m_D));
    switch (terminal) {
    case 0:
        return ch_into_drain + diode_into_drain - igd_ac;
    case 1:
        return igs_ac + igd_ac;
    default:
        return -(ch_into_drain + diode_into_drain) - igs_ac;
    }
}

double VdmosDevice::OutputNoiseVariance(const std::vector<double> &x_dc,
                                        const std::vector<std::complex<double>> &adjoint,
                                        const double frequency_hz) const {
    const FetChannelFrame frame =
        EvaluateSymmetricFetChannel(m_G, m_D, m_S, m_PChannel, x_dc, [this](const double vgs, const double vds) {
            return EvaluateChannel(vgs, vds);
        });
    double variance = ComputeFetOutputNoise(m_Thermal,
                                            adjoint,
                                            {.ExtDrain = m_Drain,
                                             .IntDrain = m_D,
                                             .ExtSource = m_Source,
                                             .IntSource = m_S,
                                             .Gate = m_G,
                                             .DrainResistance = m_Parameters.DrainResistance,
                                             .SourceResistance = m_Parameters.SourceResistance,
                                             .FlickerCoeff = m_Parameters.FlickerNoiseCoeff,
                                             .FlickerExponent = m_Parameters.FlickerNoiseExponent,
                                             .GateShotCurrentSum = 0.0,
                                             .Channel = frame.Conduction},
                                            frequency_hz);
    if (m_G != m_Gate && m_Parameters.GateResistance > 0.0) {
        const std::complex<double> rg_tf = AcNodeVoltage(adjoint, m_Gate) - AcNodeVoltage(adjoint, m_G);
        variance += (GetFourKt(m_Thermal) / m_Parameters.GateResistance) * std::norm(rg_tf);
    }
    return variance + m_BodyDiode.OutputNoiseVariance(x_dc, adjoint, frequency_hz);
}

void VdmosDevice::ResetTransientState() {
    m_BodyDiode.ResetTransientState();
    m_HistoryGs = {};
    m_SavedHistoryGs = {};
    m_HistoryGd = {};
    m_SavedHistoryGd = {};
    m_Gcgs = m_Ieqgs = m_Gcgd = m_Ieqgd = 0.0;
}

void VdmosDevice::AcceptStep(const std::vector<double> &x) {
    m_BodyDiode.AcceptStep(x);
    if (!HasGateCapacitances()) {
        return;
    }
    const double vgs = NodeVoltage(x, m_G) - NodeVoltage(x, m_S);
    const double vgd = NodeVoltage(x, m_G) - NodeVoltage(x, m_D);
    m_HistoryGs = AdvanceHistory(m_HistoryGs, m_Parameters.GateSourceCapacitance * vgs, m_Gcgs * vgs + m_Ieqgs);
    m_HistoryGd = AdvanceHistory(m_HistoryGd, EvaluateMillerGd(vgd).Charge, m_Gcgd * vgd + m_Ieqgd);
    m_SavedHistoryGs = m_HistoryGs;
    m_SavedHistoryGd = m_HistoryGd;
}

void VdmosDevice::RejectStep() {
    m_BodyDiode.RejectStep();
    m_HistoryGs = m_SavedHistoryGs;
    m_HistoryGd = m_SavedHistoryGd;
}

void VdmosDevice::SetTemperature(const ThermalConditions &thermal) {
    ApplyTemperature(thermal);
}

std::unique_ptr<Device> VdmosDevice::Clone() const {
    return std::make_unique<VdmosDevice>(*this);
}

bool VdmosDevice::HasGateCapacitances() const {
    return m_Parameters.GateSourceCapacitance > 0.0 || m_Parameters.GateDrainMaxCapacitance > 0.0
        || m_Parameters.GateDrainMinCapacitance > 0.0;
}

void VdmosDevice::ApplyTemperature(const ThermalConditions &thermal) {
    m_Thermal = thermal;
    m_Parameters = m_Given;
    const double ratio = thermal.TemperatureKelvin / thermal.NominalKelvin;
    m_Parameters.Transconductance = m_Given.Transconductance * std::pow(ratio, -1.5);
    const double phi_t = GetJunctionPotential(thermal, m_Given.SurfacePotential);
    const double eg_delta = GetBandGap(thermal.TemperatureKelvin) - GetBandGap(thermal.NominalKelvin);
    const double polarity = m_PChannel ? -1.0 : 1.0;
    m_Parameters.ThresholdVoltage =
        m_Given.ThresholdVoltage + 0.5 * (polarity * (phi_t - m_Given.SurfacePotential) - eg_delta);
    m_BodyDiode.SetTemperature(thermal);
}

FetChannel VdmosDevice::EvaluateChannel(const double vgs_eff, const double vds_eff) const {
    const double threshold = m_PChannel ? -m_Parameters.ThresholdVoltage : m_Parameters.ThresholdVoltage;
    const double vov = vgs_eff - threshold;
    if (vov <= 0.0 || vds_eff <= 0.0) {
        return {};
    }
    const double beta = m_Parameters.Transconductance;
    const double lambda = m_Parameters.ChannelModulation;
    const double mod = 1.0 + lambda * vds_eff;
    if (vds_eff < vov) {
        const double core = vov * vds_eff - 0.5 * vds_eff * vds_eff;
        return {.Current = beta * core * mod,
                .Gm = beta * vds_eff * mod,
                .Gds = beta * (vov - vds_eff) * mod + beta * core * lambda};
    }
    return {.Current = 0.5 * beta * vov * vov * mod, .Gm = beta * vov * mod, .Gds = 0.5 * beta * vov * vov * lambda};
}

DepletionCharge VdmosDevice::EvaluateMillerGd(const double v_gate_drain) const {
    const double c_min = std::max(m_Parameters.GateDrainMinCapacitance, 0.0);
    const double c_max = std::max(m_Parameters.GateDrainMaxCapacitance, c_min);
    if (c_max <= 0.0) {
        return {.Charge = 0.0, .Capacitance = 0.0};
    }
    const double pol = m_PChannel ? -1.0 : 1.0;
    const double v = pol * v_gate_drain;
    if (v > 0.0) {
        return {.Charge = pol * c_max * v, .Capacitance = c_max};
    }
    const double a = std::max(m_Parameters.MillerShapeA, 1e-6);
    const double dc = c_max - c_min;
    const double av = a * v;
    const double atan_av = std::atan(av);
    const double cap = c_min + dc * (1.0 + (2.0 / std::numbers::pi) * atan_av);
    const double q_pn =
        c_min * v + dc * (v + (2.0 / std::numbers::pi) * (v * atan_av - (0.5 / a) * std::log1p(av * av)));
    return {.Charge = pol * q_pn, .Capacitance = cap};
}

int VdmosDevice::GetBodyDiodeDrainTerminal() const {
    return m_PChannel ? DIODE_ANODE : DIODE_CATHODE;
}

void VdmosDevice::StampGateCapacitances(MnaSystem &sys, const double vgs, const double vgd, const TimeContext &time) {
    m_Gcgs = m_Ieqgs = m_Gcgd = m_Ieqgd = 0.0;
    if (!time.IsTransient || !HasGateCapacitances()) {
        return;
    }
    if (m_Parameters.GateSourceCapacitance > 0.0) {
        const ChargeCompanion cgs = ChargeModel(m_Parameters.GateSourceCapacitance,
                                                m_Parameters.GateSourceCapacitance * vgs,
                                                vgs,
                                                m_HistoryGs,
                                                time);
        m_Gcgs = cgs.Conductance;
        m_Ieqgs = cgs.EquivalentCurrent;
        StampConductance(sys, m_G, m_S, m_Gcgs);
        StampCurrentSource(sys, m_G, m_S, m_Ieqgs);
    }
    const DepletionCharge gd = EvaluateMillerGd(vgd);
    if (gd.Capacitance > 0.0 || gd.Charge != 0.0) {
        const ChargeCompanion cgd = ChargeModel(gd.Capacitance, gd.Charge, vgd, m_HistoryGd, time);
        m_Gcgd = cgd.Conductance;
        m_Ieqgd = cgd.EquivalentCurrent;
        StampConductance(sys, m_G, m_D, m_Gcgd);
        StampCurrentSource(sys, m_G, m_D, m_Ieqgd);
    }
}

} // namespace Nodalys
