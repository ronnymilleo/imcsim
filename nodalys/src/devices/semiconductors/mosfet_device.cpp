/**
 * @file    mosfet_device.cpp
 * @brief   Level-1 MOSFET of Nodalys, the SPICE Shichman-Hodges model.
 * @details The helpers the nonlinear devices share are in semiconductor_math.h.
 */

#include "devices/semiconductors/mosfet_device.h"

#include "devices/semiconductor_math.h"
#include <cmath>

namespace Nodalys {

namespace {

// Terminals of the body diode, as DiodeDevice numbers them
constexpr int DIODE_ANODE = 0;
constexpr int DIODE_CATHODE = 1;

/**
 * @brief   Builds the body diode between the source and the intrinsic drain, in the direction it conducts.
 */
DiodeDevice MakeBodyDiode(const int intrinsic_drain,
                          const int source,
                          const int internal_body,
                          const DiodeParameters &parameters,
                          const bool pmos) {
    const MosfetDevice::BodyDiodeNodes nodes = MosfetDevice::FindBodyDiodeNodes(intrinsic_drain, source, pmos);
    return {nodes.Anode, nodes.Cathode, internal_body, parameters};
}

} // namespace

/**
 * @brief   Constructs an NMOS or PMOS Shichman-Hodges level-1 MOSFET (`M` element).
 * @param[in] drain            External drain MNA node index.
 * @param[in] gate             External gate MNA node index.
 * @param[in] source           External source MNA node index.
 * @param[in] internal_drain   Internal drain MNA node index (negative if \f$R_D = 0\f$).
 * @param[in] internal_source  Internal source MNA node index (negative if \f$R_S = 0\f$).
 * @param[in] internal_body    Internal node of the body diode, between its junction and its series resistance
 *                             (negative if the body diode has no series resistance).
 * @param[in] parameters       MOSFET model parameters at nominal temperature.
 * @param[in] pmos             True for PMOS polarity, false for NMOS.
 */
MosfetDevice::MosfetDevice(const int drain,
                           const int gate,
                           const int source,
                           const int internal_drain,
                           const int internal_source,
                           const int internal_body,
                           MosfetParameters parameters,
                           const bool pmos)
    : m_Drain(drain), m_Gate(gate), m_Source(source), m_D(internal_drain >= 0 ? internal_drain : drain),
      m_S(internal_source >= 0 ? internal_source : source),
      m_BodyDiode(MakeBodyDiode(m_D, source, internal_body, parameters.BodyDiode, pmos)), m_Given(parameters),
      m_Parameters(parameters), m_Pmos(pmos),
      m_Beta(parameters.Transconductance * parameters.Width / parameters.Length),
      m_Cgs(parameters.GateSourceOverlap * parameters.Width), m_Cgd(parameters.GateDrainOverlap * parameters.Width) {
    ApplyTemperature(m_Thermal);
}

/**
 * @brief   Finds the terminals of the body-drain diode.
 * @details The body is tied to the external source terminal. For NMOS the anode is the source and the cathode the
 *          drain; for PMOS the anode is the drain and the cathode the source.
 * @param[in] intrinsic_drain  Drain node behind the drain resistance.
 * @param[in] source           External source node, which the body is tied to.
 * @param[in] pmos             True for PMOS polarity, false for NMOS.
 * @return  The anode and the cathode of the diode.
 */
MosfetDevice::BodyDiodeNodes
MosfetDevice::FindBodyDiodeNodes(const int intrinsic_drain, const int source, const bool pmos) {
    return {.Anode = pmos ? intrinsic_drain : source, .Cathode = pmos ? source : intrinsic_drain};
}

/**
 * @brief   Scales the transconductance and the threshold voltage with the temperature, and moves the body diode to it.
 * @details In SPICE level 1 (`mos1temp.c`), the mobility drops as \f$(T / T_{nom})^{-3/2}\f$ and the threshold voltage
 *          follows half the shift of the surface potential \f$\phi\f$ and the silicon band gap:
 *          \f$V_{TO}(T) = V_{TO} + \frac{1}{2} (s (\phi(T) - \phi) - (E_g(T) - E_g(T_{nom})))\f$ with \f$s = +1\f$ for
 * NMOS and \f$-1\f$ for PMOS. The series resistances and overlap capacitances have no coefficient set, so they stay.
 * The body diode follows the law of a diode, whose forward drop stays within 2 mV of the level-1 junction of ngspice
 * (`mos1temp.c`) from -40 to 150 °C.
 */
void MosfetDevice::ApplyTemperature(const ThermalConditions &thermal) {
    m_Thermal = thermal;
    m_Parameters = m_Given;
    const double ratio = thermal.TemperatureKelvin / thermal.NominalKelvin;
    m_Parameters.Transconductance = m_Given.Transconductance * std::pow(ratio, -1.5);
    m_Beta = m_Parameters.Transconductance * m_Parameters.Width / m_Parameters.Length;
    const double phi_t = GetJunctionPotential(thermal, m_Given.SurfacePotential);
    const double eg_delta = GetBandGap(thermal.TemperatureKelvin) - GetBandGap(thermal.NominalKelvin);
    const double polarity = m_Pmos ? -1.0 : 1.0;
    m_Parameters.ThresholdVoltage =
        m_Given.ThresholdVoltage + 0.5 * (polarity * (phi_t - m_Given.SurfacePotential) - eg_delta);
    m_BodyDiode.SetTemperature(thermal);
}

MosfetDevice::Channel MosfetDevice::Evaluate(const double vgs_eff, const double vds_eff) const {
    const double threshold = m_Pmos ? -m_Parameters.ThresholdVoltage : m_Parameters.ThresholdVoltage;
    const double lambda = m_Parameters.ChannelModulation;
    Channel result{};
    const double vov = vgs_eff - threshold;
    if (vov <= 0.0 || vds_eff <= 0.0) {
        return result; // Cutoff region
    }
    if (vds_eff < vov) {
        // Linear (triode) region: I = Beta * (vov * vds - vds^2 / 2) * (1 + lambda * vds)
        result.Current = m_Beta * (vov * vds_eff - vds_eff * vds_eff / 2.0) * (1.0 + lambda * vds_eff);
        result.Gm = m_Beta * vds_eff * (1.0 + lambda * vds_eff);
        result.Gds = m_Beta * (vov - vds_eff) * (1.0 + lambda * vds_eff)
                   + m_Beta * (vov * vds_eff - vds_eff * vds_eff / 2.0) * lambda;
    } else {
        // Saturation region: I = (Beta / 2) * vov^2 * (1 + lambda * vds)
        result.Current = (m_Beta / 2.0) * vov * vov * (1.0 + lambda * vds_eff);
        result.Gm = m_Beta * vov * (1.0 + lambda * vds_eff);
        result.Gds = (m_Beta / 2.0) * vov * vov * lambda;
    }
    return result;
}

/**
 * @brief   Finds which terminal acts as the drain and evaluates the channel in that frame.
 * @details The level-1 equations only hold for \f$v_{ds} \ge 0\f$, so when the intrinsic drain sits on the wrong side
 * of the source (judged on the circuit voltages, with the sign of the polarity) the two swap roles.
 * @param[in] x  Solution vector.
 * @return  The effective drain and source nodes, whether they swapped, and the channel evaluated between them.
 */
MosfetDevice::ChannelState MosfetDevice::EvaluateChannel(const std::vector<double> &x) const {
    const double vg = NodeVoltage(x, m_Gate);
    const double vd = NodeVoltage(x, m_D);
    const double vs = NodeVoltage(x, m_S);

    ChannelState state{};
    state.Polarity = m_Pmos ? -1.0 : 1.0;
    state.IsReversed = (state.Polarity * (vd - vs)) < 0.0;
    state.Drain = state.IsReversed ? m_S : m_D;
    state.Source = state.IsReversed ? m_D : m_S;
    const double vgs_eff = state.Polarity * (vg - NodeVoltage(x, state.Source));
    const double vds_eff = state.Polarity * (NodeVoltage(x, state.Drain) - NodeVoltage(x, state.Source));
    state.Conduction = Evaluate(vgs_eff, vds_eff);
    return state;
}

/**
 * @brief   The terminal of the body diode on the drain side: its cathode for an NMOS, its anode for a PMOS.
 */
int MosfetDevice::GetBodyDiodeDrainTerminal() const {
    return m_Pmos ? DIODE_ANODE : DIODE_CATHODE;
}

void MosfetDevice::StampOverlapCapacitances(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) {
    m_Gcgs = m_Gcgd = m_Ieqgs = m_Ieqgd = 0.0;
    if (!time.IsTransient || !HasOverlapCapacitance()) {
        return;
    }
    const double vgs = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_Source);
    const double vgd = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_Drain);
    const ChargeCompanion cap_gs = ChargeModel(m_Cgs, m_Cgs * vgs, vgs, m_HistoryGs, time);
    const ChargeCompanion cap_gd = ChargeModel(m_Cgd, m_Cgd * vgd, vgd, m_HistoryGd, time);
    m_Gcgs = cap_gs.Conductance;
    m_Ieqgs = cap_gs.EquivalentCurrent;
    m_Gcgd = cap_gd.Conductance;
    m_Ieqgd = cap_gd.EquivalentCurrent;
    StampConductance(sys, m_Gate, m_Source, m_Gcgs);
    StampCurrentSource(sys, m_Gate, m_Source, m_Ieqgs);
    StampConductance(sys, m_Gate, m_Drain, m_Gcgd);
    StampCurrentSource(sys, m_Gate, m_Drain, m_Ieqgd);
}

void MosfetDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) {
    StampSeriesResistor(sys, m_Drain, m_D, m_Parameters.DrainResistance);
    StampSeriesResistor(sys, m_Source, m_S, m_Parameters.SourceResistance);

    const ChannelState state = EvaluateChannel(x);
    const Channel &channel = state.Conduction;
    const int d_eff = state.Drain;
    const int s_eff = state.Source;
    const double vg = NodeVoltage(x, m_Gate);
    const double vd_eff = NodeVoltage(x, d_eff);
    const double vs_eff = NodeVoltage(x, s_eff);

    const double i_channel = state.Polarity * channel.Current;
    const double ieq = i_channel - channel.Gm * (vg - vs_eff) - channel.Gds * (vd_eff - vs_eff);

    StampConductance(sys, d_eff, s_eff, channel.Gds);
    sys.AddA(d_eff, m_Gate, channel.Gm);
    sys.AddA(d_eff, s_eff, -channel.Gm);
    sys.AddA(s_eff, m_Gate, -channel.Gm);
    sys.AddA(s_eff, s_eff, channel.Gm);
    StampCurrentSource(sys, d_eff, s_eff, ieq);

    m_BodyDiode.Stamp(sys, x, time);
    StampOverlapCapacitances(sys, x, time);
}

double MosfetDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    const ChannelState state = EvaluateChannel(x);

    // Channel current entering the physical drain terminal m_D
    const double i_d_eff_to_s_eff = state.Polarity * state.Conduction.Current;
    const double channel_into_drain = state.IsReversed ? -i_d_eff_to_s_eff : i_d_eff_to_s_eff;

    // Body diode current entering the physical drain terminal m_D
    const double diode_into_drain = m_BodyDiode.TerminalCurrent(GetBodyDiodeDrainTerminal(), x);

    // Gate overlap capacitive currents (flowing from Gate to Source and from Gate to Drain)
    const double vgs = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_Source);
    const double vgd = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_Drain);
    const double igs = m_Gcgs * vgs + m_Ieqgs;
    const double igd = m_Gcgd * vgd + m_Ieqgd;

    switch (terminal) {
    case 0: // Drain
        return channel_into_drain + diode_into_drain - igd;
    case 1: // Gate
        return igs + igd;
    default: // Source
        return -(channel_into_drain + diode_into_drain) - igs;
    }
}

void MosfetDevice::StampAc(MnaSystem &reactive, const std::vector<double> &x_dc) const {
    m_BodyDiode.StampAc(reactive, x_dc);
    if (m_Cgs > 0.0) {
        StampConductance(reactive, m_Gate, m_Source, m_Cgs);
    }
    if (m_Cgd > 0.0) {
        StampConductance(reactive, m_Gate, m_Drain, m_Cgd);
    }
}

void MosfetDevice::StampCharge(MnaSystem &sys, const std::vector<double> &x) const {
    m_BodyDiode.StampCharge(sys, x);
    if (m_Cgs > 0.0) {
        StampConductance(sys, m_Gate, m_Source, m_Cgs);
    }
    if (m_Cgd > 0.0) {
        StampConductance(sys, m_Gate, m_Drain, m_Cgd);
    }
}

double MosfetDevice::TerminalCharge(const int terminal, const std::vector<double> &x) const {
    const double q_gs = m_Cgs * (NodeVoltage(x, m_Gate) - NodeVoltage(x, m_Source));
    const double q_gd = m_Cgd * (NodeVoltage(x, m_Gate) - NodeVoltage(x, m_Drain));
    const double q_diode_drain = m_BodyDiode.TerminalCharge(GetBodyDiodeDrainTerminal(), x);
    switch (terminal) {
    case 0: // Drain
        return -q_gd + q_diode_drain;
    case 1: // Gate
        return q_gs + q_gd;
    default: // Source
        return -q_gs - q_diode_drain;
    }
}

std::complex<double> MosfetDevice::AcTerminalCurrent(const int terminal,
                                                     const std::vector<double> &x_dc,
                                                     const std::vector<std::complex<double>> &x_ac,
                                                     const double omega) const {
    const ChannelState state = EvaluateChannel(x_dc);
    const Channel &channel = state.Conduction;

    const std::complex<double> vg_ac = AcNodeVoltage(x_ac, m_Gate);
    const std::complex<double> vd_eff_ac = AcNodeVoltage(x_ac, state.Drain);
    const std::complex<double> vs_eff_ac = AcNodeVoltage(x_ac, state.Source);
    const std::complex<double> i_d_eff_to_s_eff =
        channel.Gm * (vg_ac - vs_eff_ac) + channel.Gds * (vd_eff_ac - vs_eff_ac);
    const std::complex<double> channel_into_drain = state.IsReversed ? -i_d_eff_to_s_eff : i_d_eff_to_s_eff;

    const std::complex<double> diode_into_drain =
        m_BodyDiode.AcTerminalCurrent(GetBodyDiodeDrainTerminal(), x_dc, x_ac, omega);

    const std::complex<double> igs_ac =
        std::complex<double>(0.0, omega * m_Cgs) * (vg_ac - AcNodeVoltage(x_ac, m_Source));
    const std::complex<double> igd_ac =
        std::complex<double>(0.0, omega * m_Cgd) * (vg_ac - AcNodeVoltage(x_ac, m_Drain));

    switch (terminal) {
    case 0: // Drain
        return channel_into_drain + diode_into_drain - igd_ac;
    case 1: // Gate
        return igs_ac + igd_ac;
    default: // Source
        return -(channel_into_drain + diode_into_drain) - igs_ac;
    }
}

/**
 * @brief   The thermal noise of the drain and source resistances and of the channel, seen at the output.
 * @details The body diode adds none, as the level-1 MOSFET of ngspice (`mos1noi.c`) gives its junctions no noise.
 * @param[in] x_dc          Converged DC operating point vector.
 * @param[in] adjoint       Adjoint vector solving \f$Y(j\omega)^T \cdot \lambda = e_{\text{out}}\f$.
 * @param[in] frequency_hz  Evaluation frequency in Hertz, which the white noise of the MOSFET does not depend on.
 * @return  Output noise variance density in \f$\text{V}^2/\text{Hz}\f$.
 */
double MosfetDevice::OutputNoiseVariance(const std::vector<double> &x_dc,
                                         const std::vector<std::complex<double>> &adjoint,
                                         const double /*frequency_hz*/) const {
    const MosfetParameters &p = m_Parameters;
    const double four_kt = GetFourKt(m_Thermal);
    double variance = 0.0;
    if (m_D != m_Drain && p.DrainResistance > 0.0) {
        const std::complex<double> rd_tf = AcNodeVoltage(adjoint, m_Drain) - AcNodeVoltage(adjoint, m_D);
        variance += (four_kt / p.DrainResistance) * std::norm(rd_tf);
    }
    if (m_S != m_Source && p.SourceResistance > 0.0) {
        const std::complex<double> rs_tf = AcNodeVoltage(adjoint, m_Source) - AcNodeVoltage(adjoint, m_S);
        variance += (four_kt / p.SourceResistance) * std::norm(rs_tf);
    }
    const Channel channel = EvaluateChannel(x_dc).Conduction;
    const std::complex<double> ch_tf = AcNodeVoltage(adjoint, m_D) - AcNodeVoltage(adjoint, m_S);
    variance += (2.0 / 3.0) * four_kt * std::fabs(channel.Gm) * std::norm(ch_tf);
    return variance;
}

bool MosfetDevice::Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const {
    return m_BodyDiode.Limit(x_new, x_old);
}

bool MosfetDevice::HasOverlapCapacitance() const {
    return m_Cgs > 0.0 || m_Cgd > 0.0;
}

void MosfetDevice::ResetTransientState() {
    m_BodyDiode.ResetTransientState();
    m_HistoryGs = {};
    m_SavedHistoryGs = {};
    m_HistoryGd = {};
    m_SavedHistoryGd = {};
    m_Gcgs = m_Ieqgs = m_Gcgd = m_Ieqgd = 0.0;
}

void MosfetDevice::AcceptStep(const std::vector<double> &x) {
    m_BodyDiode.AcceptStep(x);
    if (!HasOverlapCapacitance()) {
        return;
    }
    const double vgs = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_Source);
    const double vgd = NodeVoltage(x, m_Gate) - NodeVoltage(x, m_Drain);
    m_HistoryGs = AdvanceHistory(m_HistoryGs, m_Cgs * vgs, m_Gcgs * vgs + m_Ieqgs);
    m_HistoryGd = AdvanceHistory(m_HistoryGd, m_Cgd * vgd, m_Gcgd * vgd + m_Ieqgd);
    m_SavedHistoryGs = m_HistoryGs;
    m_SavedHistoryGd = m_HistoryGd;
}

void MosfetDevice::RejectStep() {
    m_BodyDiode.RejectStep();
    m_HistoryGs = m_SavedHistoryGs;
    m_HistoryGd = m_SavedHistoryGd;
}

/**
 * @brief   Moves the MOSFET to the temperature of the run.
 * @param[in] thermal  Temperature of the run and the nominal temperature the parameters are given at.
 */
void MosfetDevice::SetTemperature(const ThermalConditions &thermal) {
    ApplyTemperature(thermal);
}

std::unique_ptr<Device> MosfetDevice::Clone() const {
    return std::make_unique<MosfetDevice>(*this);
}

} // namespace Nodalys
