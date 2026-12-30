/**
 * @file    charge_pump_math.cpp
 * @brief   Shared smoothing constants, transfer-curve helpers, and stamping utilities for DC-DC charge pump devices.
 */

#include "devices/power/charge_pump_math.h"

#include "devices/stamp_helpers.h"
#include <cmath>

namespace Nodalys {

/**
 * @brief   Evaluates a C1-smooth softplus approximation of `max(x, floor_value)`.
 * @param[in] x            Input value.
 * @param[in] floor_value  Lower asymptote.
 * @param[in] width        Transition smoothing width (must be positive).
 * @return  Smoothed value and derivative with respect to `x`.
 */
SmoothValue EvaluateSmoothMax(const double x, const double floor_value, const double width) {
    const double scaled = (x - floor_value) / width;
    if (scaled > SOFTPLUS_CLAMP) {
        return {.Value = x, .Derivative = 1.0};
    }
    if (scaled < -SOFTPLUS_CLAMP) {
        return {.Value = floor_value, .Derivative = 0.0};
    }
    const double exp_term = std::exp(scaled);
    return {.Value = floor_value + width * std::log1p(exp_term), .Derivative = exp_term / (1.0 + exp_term)};
}

/**
 * @brief   Evaluates the smoothly gated quiescent supply current drawn from `VDD` to `GND`.
 * @param[in] v_dd               Supply voltage across `VDD` and `GND` in Volts.
 * @param[in] quiescent_current  Nominal quiescent current in Amperes.
 * @return  Current and differential conductance with respect to `v_dd`.
 */
SupplyPoint EvaluateSupplyCurrent(const double v_dd, const double quiescent_current) {
    if (v_dd <= 0.0 || quiescent_current <= 0.0) {
        return {};
    }
    const double t = std::tanh(v_dd / VDD_GATE_KNEE_VOLTS);
    return {
        .Current = quiescent_current * t,
        .Conductance = quiescent_current * (1.0 - t * t) / VDD_GATE_KNEE_VOLTS,
    };
}

/**
 * @brief   Applies asymmetric smooth tanh current limiting around the linear output range.
 * @param[in] i_raw        Unlimited output current in Amperes.
 * @param[in] max_current  Positive current limit in Amperes.
 * @return  Limited current and derivative with respect to `i_raw`.
 */
SmoothValue EvaluateOutputLimit(const double i_raw, const double max_current) {
    const double pos_knee = POSITIVE_LINEAR_FRACTION * max_current;
    const double pos_width = (1.0 - POSITIVE_LINEAR_FRACTION) * max_current;
    if (i_raw > pos_knee) {
        const double t = std::tanh((i_raw - pos_knee) / pos_width);
        return {.Value = pos_knee + pos_width * t, .Derivative = 1.0 - t * t};
    }
    const double neg_knee = -NEGATIVE_LINEAR_FRACTION * max_current;
    const double neg_width = NEGATIVE_LINEAR_FRACTION * max_current;
    if (i_raw < neg_knee) {
        const double t = std::tanh((i_raw - neg_knee) / neg_width);
        return {.Value = neg_knee + neg_width * t, .Derivative = 1.0 - t * t};
    }
    return {.Value = i_raw, .Derivative = 1.0};
}

/**
 * @brief   Evaluates a smooth rectifier diode with forward knee `diode_drop` and on-conductance `g_on`.
 * @param[in] v_diode     Anode-to-cathode voltage in Volts.
 * @param[in] diode_drop  Forward knee drop in Volts.
 * @param[in] g_on        Forward on-state conductance in Siemens.
 * @return  Current and differential conductance with respect to `v_diode`.
 */
DiodePoint EvaluateRectifierDiode(const double v_diode, const double diode_drop, const double g_on) {
    const SmoothValue excess = EvaluateSmoothMax(v_diode - diode_drop, 0.0, VOLTAGE_SMOOTH_WIDTH);
    return {
        .Current = excess.Value * g_on + SWITCH_OFF_CONDUCTANCE * v_diode,
        .Conductance = excess.Derivative * g_on + SWITCH_OFF_CONDUCTANCE,
    };
}

/**
 * @brief   Stamps a voltage-controlled current contribution `gm * (v(ctrl_pos) - v(ctrl_neg))`.
 * @param[in,out] sys       MNA system to stamp into.
 * @param[in]     out_pos   Positive output node index (current leaves here into the device).
 * @param[in]     out_neg   Negative output node index.
 * @param[in]     ctrl_pos  Positive controlling node index.
 * @param[in]     ctrl_neg  Negative controlling node index.
 * @param[in]     gm        Transconductance in Siemens.
 */
void StampTransconductance(MnaSystem &sys,
                           const int out_pos,
                           const int out_neg,
                           const int ctrl_pos,
                           const int ctrl_neg,
                           const double gm) {
    if (gm == 0.0) {
        return;
    }
    sys.AddA(out_pos, ctrl_pos, gm);
    sys.AddA(out_pos, ctrl_neg, -gm);
    sys.AddA(out_neg, ctrl_pos, -gm);
    sys.AddA(out_neg, ctrl_neg, gm);
}

/**
 * @brief   Stamps a linearized two-variable branch current relative to `gnd_node`.
 * @param[in,out] sys              MNA system to stamp into.
 * @param[in]     branch_node      Node whose entering current is stamped.
 * @param[in]     other_ctrl_node  Second controlling node index.
 * @param[in]     gnd_node         Reference node index.
 * @param[in]     self_g           Self-conductance `dI/dv_self` in Siemens.
 * @param[in]     cross_gm         Cross-conductance `dI/dv_other` in Siemens.
 * @param[in]     current          Branch current at `(v_self, v_other)` in Amperes.
 * @param[in]     v_self           Linearization voltage `v(branch_node) - v(gnd_node)`.
 * @param[in]     v_other          Linearization voltage `v(other_ctrl_node) - v(gnd_node)`.
 */
void StampControlledBranch(MnaSystem &sys,
                           const int branch_node,
                           const int other_ctrl_node,
                           const int gnd_node,
                           const double self_g,
                           const double cross_gm,
                           const double current,
                           const double v_self,
                           const double v_other) {
    StampConductance(sys, branch_node, gnd_node, self_g);
    StampTransconductance(sys, branch_node, gnd_node, other_ctrl_node, gnd_node, cross_gm);
    const double i_eq = current - self_g * v_self - cross_gm * v_other;
    StampCurrentSource(sys, branch_node, gnd_node, i_eq);
}

} // namespace Nodalys
