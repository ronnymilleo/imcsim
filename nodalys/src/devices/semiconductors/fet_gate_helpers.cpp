/**
 * @file    fet_gate_helpers.cpp
 * @brief   Shared channel-reversal stamping, gate PN junction evaluation, depletion charge, and noise helpers for
 *          field-effect transistor compact models.
 */

#include "devices/semiconductors/fet_gate_helpers.h"

#include <cmath>
#include <cstddef>

namespace Nodalys {

/**
 * @brief   Stamps linearized FET channel conductance, transconductance, and Norton companion current.
 * @param[in,out] sys    Target MNA system.
 * @param[in]     gate   Gate MNA unknown index.
 * @param[in]     frame  Channel evaluation in effective drain/source frame.
 * @param[in]     x      Current MNA iterate vector.
 */
void StampFetChannel(MnaSystem &sys, const int gate, const FetChannelFrame &frame, const std::vector<double> &x) {
    const FetChannel &ch = frame.Conduction;
    const int d_eff = frame.Drain;
    const int s_eff = frame.Source;
    const double ieq = frame.Polarity * ch.Current - ch.Gm * (NodeVoltage(x, gate) - NodeVoltage(x, s_eff))
                     - ch.Gds * (NodeVoltage(x, d_eff) - NodeVoltage(x, s_eff));
    StampConductance(sys, d_eff, s_eff, ch.Gds);
    sys.AddA(d_eff, gate, ch.Gm);
    sys.AddA(d_eff, s_eff, -ch.Gm);
    sys.AddA(s_eff, gate, -ch.Gm);
    sys.AddA(s_eff, s_eff, ch.Gm);
    StampCurrentSource(sys, d_eff, s_eff, ieq);
}

/**
 * @brief   Computes small-signal AC channel phasor current entering `intrinsic_drain`.
 * @param[in] frame  Channel evaluation at the DC operating point.
 * @param[in] gate   Gate MNA unknown index.
 * @param[in] x_ac   Complex AC solution vector.
 * @return  Complex channel phasor current entering the physical intrinsic drain terminal.
 */
std::complex<double> ComputeAcFetChannelIntoDrain(const FetChannelFrame &frame,
                                                  const int gate,
                                                  const std::vector<std::complex<double>> &x_ac) {
    const FetChannel &ch = frame.Conduction;
    const std::complex<double> i_eff = ch.Gm * (AcNodeVoltage(x_ac, gate) - AcNodeVoltage(x_ac, frame.Source))
                                     + ch.Gds * (AcNodeVoltage(x_ac, frame.Drain) - AcNodeVoltage(x_ac, frame.Source));
    return frame.IsReversed ? -i_eff : i_eff;
}

/**
 * @brief   Evaluates a Shockley gate-junction diode in its N/P polarity frame.
 * @param[in] v_gate_other  Voltage difference \f$v_{\text{gate}} - v_{\text{other}}\f$ in Volts.
 * @param[in] polarity      `+1.0` for N-channel, `-1.0` for P-channel.
 * @param[in] is_sat        Saturation current \f$I_S\f$ in Amperes.
 * @param[in] vt            Thermal voltage \f$V_T\f$ in Volts.
 * @return  Signed gate-to-other current and small-signal conductance.
 */
FetGateDiode
EvaluateFetGateDiode(const double v_gate_other, const double polarity, const double is_sat, const double vt) {
    const double v_pn = polarity * v_gate_other;
    const double e = Exponential(v_pn / vt);
    return {.Current = polarity * is_sat * (e - 1.0), .Conductance = (is_sat * e) / vt};
}

/**
 * @brief   Applies `PnLimit` across a gate junction `(gate, other)` with N/P polarity awareness.
 * @param[in,out] x_new         Candidate solution vector modified when clamped.
 * @param[in]     x_old         Previous Newton iterate vector.
 * @param[in]     gate          Gate unknown index.
 * @param[in]     other         Source or drain unknown index.
 * @param[in]     is_p_channel  True for P-channel polarity, false for N-channel.
 * @param[in]     critical      Critical forward voltage returned by `PnCriticalVoltage()`.
 * @param[in]     vt            Thermal voltage in Volts.
 * @return  True when `x_new` was modified.
 */
bool LimitFetGateJunction(std::vector<double> &x_new,
                          const std::vector<double> &x_old,
                          const int gate,
                          const int other,
                          const bool is_p_channel,
                          const double critical,
                          const double vt) {
    double v_new = NodeVoltage(x_new, gate) - NodeVoltage(x_new, other);
    double v_old = NodeVoltage(x_old, gate) - NodeVoltage(x_old, other);
    if (is_p_channel) {
        v_new = -v_new;
        v_old = -v_old;
    }
    const double limited = PnLimit(v_new, v_old, critical, vt);
    const double delta = limited - v_new;
    if (delta == 0.0) {
        return false;
    }
    const double signed_delta = is_p_channel ? -delta : delta;
    if (other >= 0) {
        x_new[static_cast<std::size_t>(other)] -= signed_delta;
        return true;
    }
    if (gate >= 0) {
        x_new[static_cast<std::size_t>(gate)] += signed_delta;
        return true;
    }
    return false;
}

/**
 * @brief   Computes FET output noise variance contribution from series R, channel thermal/flicker, and gate shot noise.
 * @param[in] thermal       Active simulation thermal conditions.
 * @param[in] adjoint       Adjoint solution vector for output noise transfer.
 * @param[in] inputs        FET node indices, resistances, noise coefficients, and DC bias state.
 * @param[in] frequency_hz  Noise evaluation frequency in Hertz.
 * @return  Output voltage noise variance density in \f$\text{V}^2/\text{Hz}\f$.
 */
double ComputeFetOutputNoise(const ThermalConditions &thermal,
                             const std::vector<std::complex<double>> &adjoint,
                             const FetNoiseInputs &inputs,
                             const double frequency_hz) {
    const double four_kt = GetFourKt(thermal);
    double variance = 0.0;
    if (inputs.IntDrain != inputs.ExtDrain && inputs.DrainResistance > 0.0) {
        variance += (four_kt / inputs.DrainResistance)
                  * std::norm(AcNodeVoltage(adjoint, inputs.ExtDrain) - AcNodeVoltage(adjoint, inputs.IntDrain));
    }
    if (inputs.IntSource != inputs.ExtSource && inputs.SourceResistance > 0.0) {
        variance += (four_kt / inputs.SourceResistance)
                  * std::norm(AcNodeVoltage(adjoint, inputs.ExtSource) - AcNodeVoltage(adjoint, inputs.IntSource));
    }
    const double ch_norm =
        std::norm(AcNodeVoltage(adjoint, inputs.IntDrain) - AcNodeVoltage(adjoint, inputs.IntSource));
    const double thermal_ch = (2.0 / 3.0) * four_kt * std::fabs(inputs.Channel.Gm);
    const double flicker =
        (inputs.FlickerCoeff > 0.0 && frequency_hz > 0.0)
            ? (inputs.FlickerCoeff * std::pow(std::fabs(inputs.Channel.Current), inputs.FlickerExponent) / frequency_hz)
            : 0.0;
    variance += (thermal_ch + flicker) * ch_norm;
    if (inputs.GateShotCurrentSum > 0.0) {
        variance += TWO_Q * inputs.GateShotCurrentSum
                  * std::norm(AcNodeVoltage(adjoint, inputs.Gate) - AcNodeVoltage(adjoint, inputs.IntSource));
    }
    return variance;
}

} // namespace Nodalys
