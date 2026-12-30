/**
 * @file    charge_pump_math.h
 * @brief   Shared smoothing constants, transfer-curve helpers, and stamping utilities for DC-DC charge pump devices.
 */

#ifndef NODALYS_DEVICES_POWER_CHARGE_PUMP_MATH_H
#define NODALYS_DEVICES_POWER_CHARGE_PUMP_MATH_H

#include "mna/mna_system.h"

namespace Nodalys {

/// Smooth turn-on knee voltage keeping output and supply currents zero when `VDD <= 0`.
inline constexpr double VDD_GATE_KNEE_VOLTS = 0.2;
/// Transition width of the softplus smooth-max used in doubler targets and rectifier diodes.
inline constexpr double VOLTAGE_SMOOTH_WIDTH = 0.02;
/// Transition width of the softplus smooth-max used when reflecting positive load current onto `VDD`.
inline constexpr double CURRENT_SMOOTH_WIDTH = 1.0e-4;
/// Upper linear fraction of `MaxOutputCurrent` before smooth saturation begins.
inline constexpr double POSITIVE_LINEAR_FRACTION = 0.90;
/// Lower linear fraction of `MaxOutputCurrent` before smooth reverse saturation begins.
inline constexpr double NEGATIVE_LINEAR_FRACTION = 0.05;
/// Tiny leak conductance across averaged output stages to keep the Jacobian nonsingular at deep saturation.
inline constexpr double OUTPUT_LEAK_CONDUCTANCE = 1.0e-9;
/// High-impedance bleed from unused flying-capacitor pins to `GND` in `FAST_AVERAGED` mode.
inline constexpr double AVERAGED_CAP_BLEED = 1.0e-6;
/// Off-state switch conductance and unloaded output bleed in `SWITCHED` mode.
inline constexpr double SWITCH_OFF_CONDUCTANCE = 1.0e-7;
/// Softplus clamping threshold preventing exponential overflow.
inline constexpr double SOFTPLUS_CLAMP = 40.0;
/// Relative tolerance for snapping breakpoint phase computation across floating-point rounding.
inline constexpr double PHASE_EPSILON = 1.0e-9;

/**
 * @struct  SmoothValue
 * @brief   Value and first derivative of a smooth scalar function.
 */
struct SmoothValue {
    double Value = 0.0;
    double Derivative = 0.0;
};

/**
 * @struct  SupplyPoint
 * @brief   Quiescent supply current and its derivative with respect to `VDD`.
 */
struct SupplyPoint {
    double Current = 0.0;
    double Conductance = 0.0;
};

/**
 * @struct  DiodePoint
 * @brief   Smooth rectifier diode current and differential conductance.
 */
struct DiodePoint {
    double Current = 0.0;
    double Conductance = 0.0;
};

// Smooth evaluation helpers
SmoothValue EvaluateSmoothMax(double x, double floor_value, double width);
SupplyPoint EvaluateSupplyCurrent(double v_dd, double quiescent_current);
SmoothValue EvaluateOutputLimit(double i_raw, double max_current);
DiodePoint EvaluateRectifierDiode(double v_diode, double diode_drop, double g_on);

// Stamping helpers
void StampTransconductance(MnaSystem &sys, int out_pos, int out_neg, int ctrl_pos, int ctrl_neg, double gm);
void StampControlledBranch(MnaSystem &sys,
                           int branch_node,
                           int other_ctrl_node,
                           int gnd_node,
                           double self_g,
                           double cross_gm,
                           double current,
                           double v_self,
                           double v_other);

} // namespace Nodalys

#endif // NODALYS_DEVICES_POWER_CHARGE_PUMP_MATH_H
