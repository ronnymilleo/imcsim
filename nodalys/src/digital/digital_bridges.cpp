/**
 * @file    digital_bridges.cpp
 * @brief   Analog-to-digital threshold bridges and digital-to-analog Thevenin output drivers.
 */

#include "digital/digital_bridges.h"

#include <algorithm>
#include <cstddef>

namespace Nodalys {

namespace {

double
ComputeLinearCrossing(const double t0, const double t1, const double v0, const double v1, const double threshold) {
    const double frac = (v1 != v0) ? std::clamp((threshold - v0) / (v1 - v0), 0.0, 1.0) : 1.0;
    return t0 + frac * (t1 - t0);
}

} // namespace

/**
 * @brief   Safely reads an MNA solution voltage for `unknown`, returning `0.0` for ground or out-of-range indices.
 * @param[in] x        MNA solution vector.
 * @param[in] unknown  Zero-based unknown index or `-1` for ground.
 * @return  Voltage in Volts.
 */
double ReadUnknownVoltage(const std::vector<double> &x, const int unknown) {
    return (unknown >= 0 && static_cast<std::size_t>(unknown) < x.size()) ? x[static_cast<std::size_t>(unknown)] : 0.0;
}

/**
 * @brief   Classifies an analog voltage against the midpoint of an A2D bridge's switching thresholds at DC.
 * @param[in] voltage  Sampled analog voltage in Volts.
 * @param[in] bridge   A2D bridge thresholds.
 * @return  Discrete `LOW` or `HIGH` logic level.
 */
DigitalLevel ClassifyDcBridgeVoltage(const double voltage, const AnalogToDigitalBridge &bridge) {
    const double mid = 0.5 * (bridge.VThresholdLow + bridge.VThresholdHigh);
    return voltage >= mid ? DigitalLevel::HIGH : DigitalLevel::LOW;
}

/**
 * @brief   Converts a discrete four-value logic level to its target output voltage on `bridge`.
 * @param[in] level   Four-value logic level.
 * @param[in] bridge  D2A output bridge defining `VLow` and `VHigh`.
 * @return  Analog voltage target in Volts.
 */
double LevelToBridgeVoltage(const DigitalLevel level, const DigitalToAnalogBridge &bridge) {
    switch (level) {
    case DigitalLevel::LOW:
        return bridge.VLow;
    case DigitalLevel::HIGH:
        return bridge.VHigh;
    case DigitalLevel::UNKNOWN:
    case DigitalLevel::HIGH_Z:
    default:
        return 0.5 * (bridge.VLow + bridge.VHigh);
    }
}

/**
 * @brief   Registers an input pin load onto `net`, creating or accumulating conductance on its A2D bridge.
 * @param[in]     net            Discrete net handle.
 * @param[in]     unknown        MNA unknown index.
 * @param[in]     params         Gate bridge parameters.
 * @param[in,out] net_a2d_index  Lookup mapping net handles to indices in `a2d`.
 * @param[in,out] a2d            Collection of A2D bridges.
 */
void AddInputBridgePin(const DigitalNetId net,
                       const int unknown,
                       const DigitalGateParameters &params,
                       std::vector<int> &net_a2d_index,
                       std::vector<AnalogToDigitalBridge> &a2d) {
    const double g_in = params.InputResistance > 0.0 ? (1.0 / params.InputResistance) : 0.0;
    if (net_a2d_index[net] < 0) {
        net_a2d_index[net] = static_cast<int>(a2d.size());
        a2d.push_back({.Net = net,
                       .Unknown = unknown,
                       .VThresholdLow = params.VThresholdLow,
                       .VThresholdHigh = params.VThresholdHigh,
                       .InputConductance = g_in,
                       .LastVoltage = 0.0});
    } else {
        a2d[static_cast<std::size_t>(net_a2d_index[net])].InputConductance += g_in;
    }
}

/**
 * @brief   Creates the D2A Thevenin output driver entry for a digital-driven `net` if none exists yet.
 * @param[in]     net            Discrete net handle.
 * @param[in]     unknown        MNA unknown index.
 * @param[in]     params         Gate bridge parameters.
 * @param[in,out] net_d2a_index  Lookup mapping net handles to indices in `d2a`.
 * @param[in,out] d2a            Collection of D2A bridges.
 */
void AddOutputBridgePin(const DigitalNetId net,
                        const int unknown,
                        const DigitalGateParameters &params,
                        std::vector<int> &net_d2a_index,
                        std::vector<DigitalToAnalogBridge> &d2a) {
    if (net == 0 || net_d2a_index[net] >= 0) {
        return;
    }
    net_d2a_index[net] = static_cast<int>(d2a.size());
    d2a.push_back({.Net = net,
                   .Unknown = unknown,
                   .VLow = params.VLow,
                   .VHigh = params.VHigh,
                   .RiseTime = std::max(params.RiseTime, 0.0),
                   .FallTime = std::max(params.FallTime, 0.0),
                   .OutputResistance = std::max(params.OutputResistance, 1e-6),
                   .Transition = {}});
}

/**
 * @brief   Samples analog input voltages over `[t0, t1]`, scheduling interpolated hysteresis crossings into
 * `scheduler`.
 * @param[in,out] a2d             A2D bridges updated with latest voltages.
 * @param[in]     x               Current trial MNA iterate at `t1`.
 * @param[in]     t0              Committed start time of the step.
 * @param[in]     t1              Trial end time of the step.
 * @param[in,out] scheduler       Digital scheduler receiving threshold crossing events.
 * @param[in,out] first_crossing  Updated with the earliest crossing timestamp observed in this step.
 */
void SampleA2DBridges(std::vector<AnalogToDigitalBridge> &a2d,
                      const std::vector<double> &x,
                      const double t0,
                      const double t1,
                      DigitalScheduler &scheduler,
                      double &first_crossing) {
    for (AnalogToDigitalBridge &bridge : a2d) {
        const double v_now = ReadUnknownVoltage(x, bridge.Unknown);
        const double v_prev = bridge.LastVoltage;
        const DigitalLevel cur = scheduler.GetLevel(bridge.Net);
        double t_cross = -1.0;
        DigitalLevel next = cur;
        if (cur == DigitalLevel::LOW && v_now >= bridge.VThresholdHigh) {
            t_cross = ComputeLinearCrossing(t0, t1, v_prev, v_now, bridge.VThresholdHigh);
            next = DigitalLevel::HIGH;
        } else if (cur == DigitalLevel::HIGH && v_now <= bridge.VThresholdLow) {
            t_cross = ComputeLinearCrossing(t0, t1, v_prev, v_now, bridge.VThresholdLow);
            next = DigitalLevel::LOW;
        } else if (cur == DigitalLevel::UNKNOWN && (v_now >= bridge.VThresholdHigh || v_now <= bridge.VThresholdLow)) {
            t_cross = t1;
            next = (v_now >= bridge.VThresholdHigh) ? DigitalLevel::HIGH : DigitalLevel::LOW;
        }
        bridge.LastVoltage = v_now;
        if (next != cur && t_cross >= 0.0) {
            first_crossing = std::min(first_crossing, t_cross);
            scheduler.Schedule(bridge.Net, next, t_cross);
        }
    }
}

/**
 * @brief   Starts a smooth `C^inf` voltage transition on `bridge` from its instantaneous voltage at `event_time`.
 * @param[in,out] bridge      D2A output bridge being updated.
 * @param[in]     new_value   New discrete logic level.
 * @param[in]     event_time  Timestamp of the discrete net transition in seconds.
 */
void UpdateD2ATransition(DigitalToAnalogBridge &bridge, const DigitalLevel new_value, const double event_time) {
    const double v_now = EvaluateSmoothTransition(bridge.Transition, event_time);
    const double v_target = LevelToBridgeVoltage(new_value, bridge);
    const double duration = (v_target > v_now) ? bridge.RiseTime : ((v_target < v_now) ? bridge.FallTime : 0.0);
    bridge.Transition = {.StartTime = event_time,
                         .Duration = duration,
                         .StartVoltage = v_now,
                         .TargetVoltage = v_target};
}

/**
 * @brief   Refines `earliest` with the next active edge start or end time of `bridge` strictly past `cutoff`.
 * @param[in]     bridge    D2A output bridge.
 * @param[in]     cutoff    Lower time cutoff including floating-point tolerance.
 * @param[in,out] earliest  Running minimum breakpoint timestamp.
 */
void ConsiderTransitionBreakpoint(const DigitalToAnalogBridge &bridge, const double cutoff, double &earliest) {
    const SmoothTransition &tr = bridge.Transition;
    if (tr.Duration <= 0.0 || tr.StartVoltage == tr.TargetVoltage) {
        return;
    }
    if (tr.StartTime > cutoff) {
        earliest = std::min(earliest, tr.StartTime);
    }
    const double edge_end = tr.StartTime + tr.Duration;
    if (edge_end > cutoff) {
        earliest = std::min(earliest, edge_end);
    }
}

/**
 * @brief   Stamps linear A2D input conductances and D2A Thevenin companions evaluated at `time` into `sys`.
 * @param[in,out] sys   Target MNA system.
 * @param[in]     a2d   A2D input bridges.
 * @param[in]     d2a   D2A output bridges.
 * @param[in]     time  Evaluation instant in seconds.
 */
void StampDigitalBridges(MnaSystem &sys,
                         const std::vector<AnalogToDigitalBridge> &a2d,
                         const std::vector<DigitalToAnalogBridge> &d2a,
                         const double time) {
    for (const AnalogToDigitalBridge &bridge : a2d) {
        if (bridge.Unknown >= 0 && bridge.InputConductance > 0.0) {
            sys.AddA(bridge.Unknown, bridge.Unknown, bridge.InputConductance);
        }
    }
    for (const DigitalToAnalogBridge &bridge : d2a) {
        if (bridge.Unknown >= 0) {
            const double g = 1.0 / bridge.OutputResistance;
            const double v_out = EvaluateSmoothTransition(bridge.Transition, time);
            sys.AddA(bridge.Unknown, bridge.Unknown, g);
            sys.AddRhs(bridge.Unknown, g * v_out);
        }
    }
}

} // namespace Nodalys
