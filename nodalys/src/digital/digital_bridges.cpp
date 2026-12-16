/**
 * @file    digital_bridges.cpp
 * @brief   Analog-to-digital threshold bridges and digital-to-analog Thevenin output drivers.
 */

#include "digital/digital_bridges.h"

#include <algorithm>
#include <cstddef>

namespace Nodalys {

namespace {

struct NortonBridgeTarget {
    double Conductance = 0.0;
    double SourceCurrent = 0.0;
};

NortonBridgeTarget LevelToNortonTarget(const DigitalLevel level, const DigitalToAnalogBridge &bridge) {
    const double g_drv = 1.0 / bridge.OutputResistance;
    switch (level) {
    case DigitalLevel::LOW:
        return {.Conductance = g_drv, .SourceCurrent = g_drv * bridge.VLow};
    case DigitalLevel::HIGH:
        return {.Conductance = g_drv, .SourceCurrent = g_drv * bridge.VHigh};
    case DigitalLevel::HIGH_Z:
        return {.Conductance = 1.0 / bridge.HighZResistance, .SourceCurrent = 0.0};
    case DigitalLevel::UNKNOWN:
    default:
        return {.Conductance = g_drv, .SourceCurrent = g_drv * 0.5 * (bridge.VLow + bridge.VHigh)};
    }
}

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
                   .HighZResistance = std::max(params.HighZResistance, 1.0),
                   .ConductanceTransition = {},
                   .CurrentTransition = {}});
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
 * @brief   Initializes a D2A Norton bridge to a constant DC steady-state conductance and source current.
 * @param[in,out] bridge  D2A output bridge.
 * @param[in]     level   Steady-state discrete logic or `HIGH_Z` level.
 */
void SetD2ADcLevel(DigitalToAnalogBridge &bridge, const DigitalLevel level) {
    const NortonBridgeTarget target = LevelToNortonTarget(level, bridge);
    bridge.ConductanceTransition = {.StartTime = 0.0,
                                    .Duration = 0.0,
                                    .StartVoltage = target.Conductance,
                                    .TargetVoltage = target.Conductance};
    bridge.CurrentTransition = {.StartTime = 0.0,
                                .Duration = 0.0,
                                .StartVoltage = target.SourceCurrent,
                                .TargetVoltage = target.SourceCurrent};
}

/**
 * @brief   Starts smooth `C^inf` conductance and current transitions on `bridge` at `event_time`.
 * @param[in,out] bridge      D2A output bridge being updated.
 * @param[in]     new_value   New discrete logic or `HIGH_Z` level.
 * @param[in]     event_time  Timestamp of the discrete net transition in seconds.
 */
void UpdateD2ATransition(DigitalToAnalogBridge &bridge, const DigitalLevel new_value, const double event_time) {
    const double g_now = EvaluateSmoothTransition(bridge.ConductanceTransition, event_time);
    const double i_now = EvaluateSmoothTransition(bridge.CurrentTransition, event_time);
    const NortonBridgeTarget target = LevelToNortonTarget(new_value, bridge);
    double duration = 0.0;
    if (target.Conductance != g_now || target.SourceCurrent != i_now) {
        const bool is_rising =
            target.SourceCurrent > i_now || (target.SourceCurrent == i_now && target.Conductance < g_now);
        duration = is_rising ? bridge.RiseTime : bridge.FallTime;
    }
    bridge.ConductanceTransition = {.StartTime = event_time,
                                    .Duration = duration,
                                    .StartVoltage = g_now,
                                    .TargetVoltage = target.Conductance};
    bridge.CurrentTransition = {.StartTime = event_time,
                                .Duration = duration,
                                .StartVoltage = i_now,
                                .TargetVoltage = target.SourceCurrent};
}

/**
 * @brief   Refines `earliest` with active edge endpoints on either conductance or current transitions of `bridge`.
 * @param[in]     bridge    D2A output bridge.
 * @param[in]     cutoff    Lower time cutoff including floating-point tolerance.
 * @param[in,out] earliest  Running minimum breakpoint timestamp.
 */
void ConsiderTransitionBreakpoint(const DigitalToAnalogBridge &bridge, const double cutoff, double &earliest) {
    ConsiderSingleTransition(bridge.ConductanceTransition, cutoff, earliest);
    ConsiderSingleTransition(bridge.CurrentTransition, cutoff, earliest);
}

/**
 * @brief   Refines `earliest` with the active endpoints of one smooth scalar transition strictly past `cutoff`.
 * @param[in]     transition  Smooth scalar transition segment.
 * @param[in]     cutoff      Lower time cutoff including floating-point tolerance.
 * @param[in,out] earliest    Running minimum breakpoint timestamp.
 */
void ConsiderSingleTransition(const SmoothTransition &transition, const double cutoff, double &earliest) {
    if (transition.Duration <= 0.0 || transition.StartVoltage == transition.TargetVoltage) {
        return;
    }
    if (transition.StartTime > cutoff) {
        earliest = std::min(earliest, transition.StartTime);
    }
    const double edge_end = transition.StartTime + transition.Duration;
    if (edge_end > cutoff) {
        earliest = std::min(earliest, edge_end);
    }
}

/**
 * @brief   Stamps linear A2D input conductances and D2A Norton companions evaluated at `time` into `sys`.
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
            const double g = EvaluateSmoothTransition(bridge.ConductanceTransition, time);
            const double i_src = EvaluateSmoothTransition(bridge.CurrentTransition, time);
            sys.AddA(bridge.Unknown, bridge.Unknown, g);
            sys.AddRhs(bridge.Unknown, i_src);
        }
    }
}

/**
 * @brief   Computes terminal current entering a D2A bridge output node using the passive sign convention.
 * @param[in] bridge  D2A Norton output bridge.
 * @param[in] x       Current MNA solution vector.
 * @param[in] time    Evaluation time in seconds.
 * @return  Current in Amperes entering the bridge terminal from the circuit.
 */
double
EvaluateD2ATerminalCurrent(const DigitalToAnalogBridge &bridge, const std::vector<double> &x, const double time) {
    const double g = EvaluateSmoothTransition(bridge.ConductanceTransition, time);
    const double i_src = EvaluateSmoothTransition(bridge.CurrentTransition, time);
    return g * ReadUnknownVoltage(x, bridge.Unknown) - i_src;
}

/**
 * @brief   Computes small-signal AC current entering a D2A bridge output node at its operating-point conductance.
 * @param[in] bridge  D2A Norton output bridge.
 * @param[in] x_ac    Complex AC solution vector.
 * @param[in] time    DC operating-point time (`0.0`).
 * @return  Complex current phasor entering the bridge terminal.
 */
std::complex<double> EvaluateD2AAcCurrent(const DigitalToAnalogBridge &bridge,
                                          const std::vector<std::complex<double>> &x_ac,
                                          const double time) {
    if (bridge.Unknown < 0 || static_cast<std::size_t>(bridge.Unknown) >= x_ac.size()) {
        return {0.0, 0.0};
    }
    const double g = EvaluateSmoothTransition(bridge.ConductanceTransition, time);
    return g * x_ac[static_cast<std::size_t>(bridge.Unknown)];
}

/**
 * @brief   Evaluates the signed A2D threshold indicator relative to `current_level`.
 * @param[in] bridge         Analog-to-digital input bridge.
 * @param[in] current_level  Committed discrete logic level of the bridge net.
 * @param[in] x              Solution vector to evaluate.
 * @return  Negative before crossing, zero at threshold, non-negative past it.
 */
double EvaluateA2DBridgeEvent(const AnalogToDigitalBridge &bridge,
                              const DigitalLevel current_level,
                              const std::vector<double> &x) {
    const double voltage = ReadUnknownVoltage(x, bridge.Unknown);
    switch (current_level) {
    case DigitalLevel::LOW:
        return voltage - bridge.VThresholdHigh;
    case DigitalLevel::HIGH:
        return bridge.VThresholdLow - voltage;
    case DigitalLevel::UNKNOWN:
        return std::max(voltage - bridge.VThresholdHigh, bridge.VThresholdLow - voltage);
    case DigitalLevel::HIGH_Z:
    default:
        return -1.0;
    }
}

} // namespace Nodalys
