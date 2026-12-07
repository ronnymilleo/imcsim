/**
 * @file    fet_gate_helpers.h
 * @brief   Shared channel-reversal stamping, gate PN junction evaluation, depletion charge, and noise helpers for
 *          field-effect transistor compact models.
 */

#ifndef NODALYS_SEMICONDUCTORS_FET_GATE_HELPERS_H
#define NODALYS_SEMICONDUCTORS_FET_GATE_HELPERS_H

#include "devices/pn_junction.h"
#include "devices/semiconductor_math.h"
#include "devices/thermal.h"
#include <complex>
#include <vector>

namespace Nodalys {

/**
 * @struct  FetChannel
 * @brief   Channel current and linearized transconductances evaluated in the effective D/S frame.
 */
struct FetChannel {
    double Current = 0.0;
    double Gm = 0.0;
    double Gds = 0.0;
};

/**
 * @struct  FetChannelFrame
 * @brief   Active effective drain/source orientation after D/S reversal check and resulting channel state.
 */
struct FetChannelFrame {
    int Drain = -1;
    int Source = -1;
    bool IsReversed = false;
    double Polarity = 1.0;
    FetChannel Conduction;
};

/**
 * @struct  FetGateDiode
 * @brief   Evaluated gate diode current and small-signal conductance.
 */
struct FetGateDiode {
    double Current = 0.0;
    double Conductance = 0.0;
};

/**
 * @struct  FetNoiseInputs
 * @brief   Terminal nodes, series resistances, flicker coefficients, and bias operating point for FET noise evaluation.
 */
struct FetNoiseInputs {
    int ExtDrain = -1;
    int IntDrain = -1;
    int ExtSource = -1;
    int IntSource = -1;
    int Gate = -1;
    double DrainResistance = 0.0;
    double SourceResistance = 0.0;
    double FlickerCoeff = 0.0;
    double FlickerExponent = 1.0;
    double GateShotCurrentSum = 0.0;
    FetChannel Channel;
};

/**
 * @brief   Evaluates channel currents in the swapped D/S frame where \f$v_{ds,\text{eff}} \ge 0\f$.
 * @param[in] gate              Gate MNA unknown index.
 * @param[in] intrinsic_drain   Intrinsic drain MNA unknown index.
 * @param[in] intrinsic_source  Intrinsic source MNA unknown index.
 * @param[in] is_p_channel      True for P-channel polarity, false for N-channel.
 * @param[in] x                 Current MNA iterate vector.
 * @param[in] evaluate_fn       Channel IV evaluator taking `(vgs_eff, vds_eff)`.
 * @return  Effective drain/source nodes, polarity sign, reversal flag, and channel evaluation.
 */
template <typename EvalFn>
FetChannelFrame EvaluateSymmetricFetChannel(const int gate,
                                            const int intrinsic_drain,
                                            const int intrinsic_source,
                                            const bool is_p_channel,
                                            const std::vector<double> &x,
                                            EvalFn evaluate_fn) {
    const double vg = NodeVoltage(x, gate);
    const double vd = NodeVoltage(x, intrinsic_drain);
    const double vs = NodeVoltage(x, intrinsic_source);
    const double polarity = is_p_channel ? -1.0 : 1.0;
    const bool reversed = (polarity * (vd - vs)) < 0.0;
    const int d_eff = reversed ? intrinsic_source : intrinsic_drain;
    const int s_eff = reversed ? intrinsic_drain : intrinsic_source;
    const double vgs_eff = polarity * (vg - NodeVoltage(x, s_eff));
    const double vds_eff = polarity * (NodeVoltage(x, d_eff) - NodeVoltage(x, s_eff));
    return {.Drain = d_eff,
            .Source = s_eff,
            .IsReversed = reversed,
            .Polarity = polarity,
            .Conduction = evaluate_fn(vgs_eff, vds_eff)};
}

// Channel & junction helpers
void StampFetChannel(MnaSystem &sys, int gate, const FetChannelFrame &frame, const std::vector<double> &x);
[[nodiscard]] std::complex<double>
ComputeAcFetChannelIntoDrain(const FetChannelFrame &frame, int gate, const std::vector<std::complex<double>> &x_ac);
[[nodiscard]] FetGateDiode EvaluateFetGateDiode(double v_gate_other, double polarity, double is_sat, double vt);
[[nodiscard]] bool LimitFetGateJunction(std::vector<double> &x_new,
                                        const std::vector<double> &x_old,
                                        int gate,
                                        int other,
                                        bool is_p_channel,
                                        double critical,
                                        double vt);
[[nodiscard]] double ComputeFetOutputNoise(const ThermalConditions &thermal,
                                           const std::vector<std::complex<double>> &adjoint,
                                           const FetNoiseInputs &inputs,
                                           double frequency_hz);

} // namespace Nodalys

#endif // NODALYS_SEMICONDUCTORS_FET_GATE_HELPERS_H
