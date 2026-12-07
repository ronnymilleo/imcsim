/**
 * @file    digital_engine.cpp
 * @brief   Event-driven digital simulation device with A2D hysteresis bridges, D2A Thevenin drivers, and rollback.
 */

#include "digital/digital_engine.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace Nodalys {

namespace {

constexpr int MAX_DC_PASSES = 64;
constexpr double BREAKPOINT_EPS = 1e-15;
constexpr double MIN_EDGE_DURATION = 1e-12;
constexpr double CROSSING_NUDGE_FRACTION = 1e-9;

std::vector<DigitalLevel> GatherInputs(const DigitalElement &element, const DigitalScheduler &scheduler) {
    std::vector<DigitalLevel> inputs;
    inputs.reserve(element.Inputs.size());
    for (const DigitalNetId net : element.Inputs) {
        inputs.push_back(net == INVALID_DIGITAL_NET ? DigitalLevel::LOW : scheduler.GetLevel(net));
    }
    return inputs;
}

std::vector<DigitalLevel> GatherDcInputs(const DigitalElement &element, const std::vector<DigitalLevel> &levels) {
    std::vector<DigitalLevel> inputs;
    inputs.reserve(element.Inputs.size());
    for (const DigitalNetId net : element.Inputs) {
        inputs.push_back((net < levels.size()) ? levels[net] : DigitalLevel::LOW);
    }
    return inputs;
}

void ResolveDcFixedPoint(const std::vector<DigitalElement> &elements,
                         std::vector<DigitalLevel> &levels,
                         std::vector<DigitalElementState> &states) {
    for (int pass = 0; pass < MAX_DC_PASSES; ++pass) {
        bool changed = false;
        for (std::size_t elem_i = 0; elem_i < elements.size(); ++elem_i) {
            const DigitalElement &elem = elements[elem_i];
            const std::vector<DigitalLevel> outs =
                EvaluateElementDc(elem, GatherDcInputs(elem, levels), states[elem_i]);
            for (std::size_t k = 0; k < elem.Outputs.size() && k < outs.size(); ++k) {
                const DigitalNetId out_net = elem.Outputs[k];
                if (out_net != 0 && levels[out_net] != outs[k]) {
                    levels[out_net] = outs[k];
                    changed = true;
                }
            }
        }
        if (!changed) {
            break;
        }
    }
}

} // namespace

/**
 * @brief   Constructs an event-driven digital simulation engine from lowered compiler specifications.
 * @param[in] specs  List of compiled gates, latches, flip-flops, and callback elements.
 */
DigitalEngineDevice::DigitalEngineDevice(const std::vector<CompiledDigitalElementSpec> &specs) {
    std::vector<int> unknown_to_net;
    std::vector<int> net_to_unknown = {-1};
    std::vector<bool> net_is_driven = {false};

    m_Elements.reserve(specs.size());
    for (const CompiledDigitalElementSpec &spec : specs) {
        DigitalElement elem{.Name = spec.Name,
                            .Kind = spec.Kind,
                            .GateType = spec.GateType,
                            .Inputs = {},
                            .Outputs = {},
                            .PropagationDelay = std::max(spec.Params.PropagationDelay, 0.0),
                            .Callback = spec.Callback};
        for (const int u : spec.InputUnknowns) {
            elem.Inputs.push_back(RegisterUnknownNet(u, unknown_to_net, net_to_unknown, net_is_driven));
        }
        for (const int u : spec.OutputUnknowns) {
            const DigitalNetId net = RegisterUnknownNet(u, unknown_to_net, net_to_unknown, net_is_driven);
            if (net != 0) {
                net_is_driven[net] = true;
            }
            elem.Outputs.push_back(net);
        }
        m_Elements.push_back(std::move(elem));
    }

    m_NetCount = net_to_unknown.size();
    m_NetConsumers.assign(m_NetCount, {});
    for (std::size_t i = 0; i < m_Elements.size(); ++i) {
        for (const DigitalNetId net : m_Elements[i].Inputs) {
            if (net < m_NetCount) {
                m_NetConsumers[net].push_back(i);
            }
        }
    }
    BuildBridges(specs, net_to_unknown, net_is_driven);
    InitializeState();
}

/**
 * @brief   Evaluates the digital engine at DC or for a transient trial step and stamps linear A2D/D2A companions.
 * @param[in,out] sys      MNA linear system receiving bridge conductances and output RHS currents.
 * @param[in]     x        Current Newton iterate vector.
 * @param[in]     context  Current analysis mode and simulation time.
 */
void DigitalEngineDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &context) {
    if (!context.IsTransient || context.IsTransientStart) {
        m_LastEvalTime = 0.0;
        EvaluateDcState(x);
        StampDigitalBridges(sys, m_TrialA2D, m_TrialD2A, 0.0);
        return;
    }
    m_LastEvalTime = context.Time;
    EvaluateTransientTrial(x, context.Time);
    StampDigitalBridges(sys, m_TrialA2D, m_TrialD2A, context.Time);
}

/**
 * @brief   Calculates current entering a D2A output driver terminal using the passive sign convention.
 * @param[in] terminal  D2A bridge index returned by `FindElementOutputTerminal()`.
 * @param[in] x         Current solution vector.
 * @return  Current in Amperes entering the output node from the circuit, or `0.0` if out of range.
 */
double DigitalEngineDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    if (terminal < 0 || static_cast<std::size_t>(terminal) >= m_TrialD2A.size()) {
        return 0.0;
    }
    const DigitalToAnalogBridge &bridge = m_TrialD2A[static_cast<std::size_t>(terminal)];
    const double v_out = ReadUnknownVoltage(x, bridge.Unknown);
    const double v_drv = EvaluateSmoothTransition(bridge.Transition, m_LastEvalTime);
    return (v_out - v_drv) / bridge.OutputResistance;
}

/**
 * @brief   Calculates small-signal AC current entering a D2A output driver terminal.
 * @param[in] terminal  D2A bridge index returned by `FindElementOutputTerminal()`.
 * @param[in] x_dc      Unused DC vector.
 * @param[in] x_ac      Complex AC solution vector.
 * @param[in] omega     Unused angular frequency.
 * @return  Complex current phasor entering the output node.
 */
std::complex<double> DigitalEngineDevice::AcTerminalCurrent(const int terminal,
                                                            const std::vector<double> & /*x_dc*/,
                                                            const std::vector<std::complex<double>> &x_ac,
                                                            const double /*omega*/) const {
    if (terminal < 0 || static_cast<std::size_t>(terminal) >= m_TrialD2A.size()) {
        return {0.0, 0.0};
    }
    const DigitalToAnalogBridge &bridge = m_TrialD2A[static_cast<std::size_t>(terminal)];
    if (bridge.Unknown < 0 || static_cast<std::size_t>(bridge.Unknown) >= x_ac.size()) {
        return {0.0, 0.0};
    }
    return x_ac[static_cast<std::size_t>(bridge.Unknown)] / bridge.OutputResistance;
}

/**
 * @brief   Exposes the nonlinear and transient role interfaces implemented by this device.
 * @return  Populated DeviceRoles struct.
 */
DeviceRoles DigitalEngineDevice::GetRoles() {
    return {.Nonlinear = this, .Transient = this};
}

/**
 * @brief   Creates an isolated copy reset to its initial state for concurrent or repeated simulation runs.
 * @return  Newly owned `DigitalEngineDevice` clone.
 */
std::unique_ptr<Device> DigitalEngineDevice::Clone() const {
    auto copy = std::make_unique<DigitalEngineDevice>(*this);
    copy->InitializeState();
    return copy;
}

/**
 * @brief   Reports that event-driven digital blocks are unsupported in frequency-domain Harmonic Balance.
 * @return  Always false.
 */
bool DigitalEngineDevice::SupportsHarmonicBalance() const {
    return false;
}

/**
 * @brief   Commits the solved transient step's discrete events, sequential states, and sampled A2D voltages.
 * @param[in] x  Converged solution vector at the end of the accepted step.
 */
void DigitalEngineDevice::AcceptStep(const std::vector<double> &x) {
    for (AnalogToDigitalBridge &bridge : m_TrialA2D) {
        bridge.LastVoltage = ReadUnknownVoltage(x, bridge.Unknown);
    }
    m_CommittedTime = m_TrialScheduler.CurrentTime();
    m_LastEvalTime = m_CommittedTime;
    m_CommittedScheduler.RestoreSnapshot(m_TrialScheduler.CaptureSnapshot());
    m_CommittedA2D = m_TrialA2D;
    m_CommittedD2A = m_TrialD2A;
    m_CommittedElements = m_TrialElements;
    m_HasCommittedStart = true;
    m_TrialHasSwitched = false;
    m_TrialFirstCrossingTime = std::numeric_limits<double>::infinity();
}

/**
 * @brief   Discards all trial events and sequential mutations from a rejected transient step.
 */
void DigitalEngineDevice::RejectStep() {
    m_LastEvalTime = m_CommittedTime;
    m_TrialScheduler.RestoreSnapshot(m_CommittedScheduler.CaptureSnapshot());
    m_TrialA2D = m_CommittedA2D;
    m_TrialD2A = m_CommittedD2A;
    m_TrialElements = m_CommittedElements;
    m_TrialHasSwitched = false;
    m_TrialFirstCrossingTime = std::numeric_limits<double>::infinity();
}

/**
 * @brief   Reports whether any discrete signal or D2A output switched during the current trial step.
 * @return  True when a discontinuity occurred since the last accepted point.
 */
bool DigitalEngineDevice::HasSwitched() const {
    return m_TrialHasSwitched;
}

/**
 * @brief   Returns the earliest pending digital event or D2A transition edge strictly after `time`.
 * @param[in] time  Already-reached simulation time in seconds.
 * @return  Next digital breakpoint in seconds, or positive infinity.
 */
double DigitalEngineDevice::NextBreakpoint(const double time) const {
    double earliest = m_CommittedScheduler.NextEventTime(time);
    const double cutoff = time + BREAKPOINT_EPS * std::max(1.0, std::fabs(time));
    for (const DigitalToAnalogBridge &bridge : m_CommittedD2A) {
        ConsiderTransitionBreakpoint(bridge, cutoff, earliest);
    }
    return earliest;
}

/**
 * @brief   Commits the `t = 0` DC operating-point state when entering transient time stepping.
 * @param[in] time      Simulation time of the accepted corner.
 * @param[in] max_step  Maximum step limit (unused).
 */
void DigitalEngineDevice::NoteCorner(const double time, const double /*max_step*/) {
    if (time == 0.0 && !m_HasCommittedStart) {
        m_CommittedTime = 0.0;
        m_CommittedScheduler.RestoreSnapshot(m_TrialScheduler.CaptureSnapshot());
        m_CommittedA2D = m_TrialA2D;
        m_CommittedD2A = m_TrialD2A;
        m_CommittedElements = m_TrialElements;
        m_HasCommittedStart = true;
        m_TrialHasSwitched = false;
        m_TrialFirstCrossingTime = std::numeric_limits<double>::infinity();
    }
}

/**
 * @brief   Detects when an oversized step jumped past an analog-triggered threshold crossing and returns the refined
 *          breakpoint time to land on.
 * @param[in] step_start  Start time of the attempted step.
 * @param[in] step_end    End time of the attempted step.
 * @return  Refined landing timestamp inside `(step_start, step_end)`, or positive infinity when no refinement is
 * needed.
 */
double DigitalEngineDevice::MissedBreakpoint(const double step_start, const double step_end) const {
    const double span = step_end - step_start;
    if (!std::isfinite(m_TrialFirstCrossingTime) || span <= m_TrialMinEdgeDuration) {
        return std::numeric_limits<double>::infinity();
    }
    const double min_offset = 1e-3 * span;
    if (m_TrialFirstCrossingTime > step_start + min_offset
        && m_TrialFirstCrossingTime < step_end - 0.5 * m_TrialMinEdgeDuration) {
        return std::min(step_end - BREAKPOINT_EPS, m_TrialFirstCrossingTime + CROSSING_NUDGE_FRACTION * span);
    }
    return std::numeric_limits<double>::infinity();
}

/**
 * @brief   Reports whether delta-cycle iteration hit the oscillation loop guard in the current trial step.
 * @return  True when delta iterations reached the guard cap.
 */
bool DigitalEngineDevice::HasHitLoopGuard() const {
    return m_TrialScheduler.HasHitLoopGuard();
}

/**
 * @brief   Returns the terminal index corresponding to an element's output D2A driver bridge.
 * @param[in] element_index  Zero-based element index in constructor `specs` order.
 * @param[in] output_index   Zero-based output pin index of that element.
 * @return  Bridge terminal index for `TerminalCurrent()`, or `-1` when unmapped or grounded.
 */
int DigitalEngineDevice::FindElementOutputTerminal(const std::size_t element_index,
                                                   const std::size_t output_index) const {
    if (element_index >= m_Elements.size() || output_index >= m_Elements[element_index].Outputs.size()) {
        return -1;
    }
    const DigitalNetId net = m_Elements[element_index].Outputs[output_index];
    return net < m_NetD2AIndex.size() ? m_NetD2AIndex[net] : -1;
}

DigitalNetId DigitalEngineDevice::RegisterUnknownNet(const int unknown,
                                                     std::vector<int> &unknown_to_net,
                                                     std::vector<int> &net_to_unknown,
                                                     std::vector<bool> &net_is_driven) {
    if (unknown < 0) {
        return 0;
    }
    const std::size_t idx = static_cast<std::size_t>(unknown);
    if (idx >= unknown_to_net.size()) {
        unknown_to_net.resize(idx + 1, -1);
    }
    if (unknown_to_net[idx] >= 0) {
        return static_cast<DigitalNetId>(unknown_to_net[idx]);
    }
    const DigitalNetId net = static_cast<DigitalNetId>(net_to_unknown.size());
    unknown_to_net[idx] = static_cast<int>(net);
    net_to_unknown.push_back(unknown);
    net_is_driven.push_back(false);
    return net;
}

void DigitalEngineDevice::BuildBridges(const std::vector<CompiledDigitalElementSpec> &specs,
                                       const std::vector<int> &net_to_unknown,
                                       const std::vector<bool> &net_is_driven) {
    m_NetD2AIndex.assign(m_NetCount, -1);
    std::vector<int> net_a2d_index(m_NetCount, -1);
    m_TrialMinEdgeDuration = std::numeric_limits<double>::infinity();
    for (std::size_t elem_i = 0; elem_i < specs.size(); ++elem_i) {
        const DigitalGateParameters &p = specs[elem_i].Params;
        const DigitalElement &elem = m_Elements[elem_i];
        m_TrialMinEdgeDuration = std::min(
            {m_TrialMinEdgeDuration, std::max(p.RiseTime, MIN_EDGE_DURATION), std::max(p.FallTime, MIN_EDGE_DURATION)});
        for (const DigitalNetId net : elem.Inputs) {
            if (net != 0 && !net_is_driven[net]) {
                AddInputBridgePin(net, net_to_unknown[net], p, net_a2d_index, m_InitialA2D);
            }
        }
        for (const DigitalNetId net : elem.Outputs) {
            AddOutputBridgePin(net, net_to_unknown[net], p, m_NetD2AIndex, m_InitialD2A);
        }
    }
    if (!std::isfinite(m_TrialMinEdgeDuration)) {
        m_TrialMinEdgeDuration = 1e-9;
    }
    m_InitialElementStates.assign(m_Elements.size(), {});
}

void DigitalEngineDevice::InitializeState() {
    m_HasCommittedStart = false;
    m_CommittedTime = 0.0;
    m_LastEvalTime = 0.0;
    m_CommittedA2D = m_InitialA2D;
    m_CommittedD2A = m_InitialD2A;
    m_CommittedElements = m_InitialElementStates;
    m_TrialScheduler.Reset(m_NetCount, DigitalLevel::UNKNOWN);
    m_TrialScheduler.SetLevelDirect(0, DigitalLevel::LOW);
    m_CommittedScheduler.RestoreSnapshot(m_TrialScheduler.CaptureSnapshot());
    m_TrialA2D = m_CommittedA2D;
    m_TrialD2A = m_CommittedD2A;
    m_TrialElements = m_CommittedElements;
    m_TrialHasSwitched = false;
    m_TrialFirstCrossingTime = std::numeric_limits<double>::infinity();
}

void DigitalEngineDevice::EvaluateDcState(const std::vector<double> &x) {
    m_TrialScheduler.Reset(m_NetCount, DigitalLevel::UNKNOWN);
    m_TrialScheduler.SetLevelDirect(0, DigitalLevel::LOW);
    m_TrialA2D = m_InitialA2D;
    m_TrialD2A = m_InitialD2A;
    m_TrialElements = m_InitialElementStates;

    std::vector<DigitalLevel> levels(m_NetCount, DigitalLevel::UNKNOWN);
    levels[0] = DigitalLevel::LOW;
    for (AnalogToDigitalBridge &bridge : m_TrialA2D) {
        bridge.LastVoltage = ReadUnknownVoltage(x, bridge.Unknown);
        levels[bridge.Net] = ClassifyDcBridgeVoltage(bridge.LastVoltage, bridge);
    }
    ResolveDcFixedPoint(m_Elements, levels, m_TrialElements);
    for (std::size_t net = 0; net < m_NetCount; ++net) {
        m_TrialScheduler.SetLevelDirect(static_cast<DigitalNetId>(net), levels[net]);
    }
    for (DigitalToAnalogBridge &bridge : m_TrialD2A) {
        const double v = LevelToBridgeVoltage(levels[bridge.Net], bridge);
        bridge.Transition = {.StartTime = 0.0, .Duration = 0.0, .StartVoltage = v, .TargetVoltage = v};
    }
    m_TrialHasSwitched = false;
    m_TrialFirstCrossingTime = std::numeric_limits<double>::infinity();
}

void DigitalEngineDevice::EvaluateTransientTrial(const std::vector<double> &x, const double target_time) {
    m_TrialScheduler.RestoreSnapshot(m_CommittedScheduler.CaptureSnapshot());
    m_TrialA2D = m_CommittedA2D;
    m_TrialD2A = m_CommittedD2A;
    m_TrialElements = m_CommittedElements;
    m_TrialHasSwitched = false;
    m_TrialFirstCrossingTime = std::numeric_limits<double>::infinity();

    SampleA2DBridges(m_TrialA2D, x, m_CommittedTime, target_time, m_TrialScheduler, m_TrialFirstCrossingTime);
    m_TrialScheduler.AdvanceTo(target_time,
                               [this](const DigitalNetId net, const double event_time, const DigitalLevel level) {
                                   ProcessNetTransition(net, event_time, level);
                               });
}

void DigitalEngineDevice::ProcessNetTransition(const DigitalNetId net,
                                               const double event_time,
                                               const DigitalLevel new_value) {
    m_TrialHasSwitched = true;
    const int d2a_idx = net < m_NetD2AIndex.size() ? m_NetD2AIndex[net] : -1;
    if (d2a_idx >= 0) {
        UpdateD2ATransition(m_TrialD2A[static_cast<std::size_t>(d2a_idx)], new_value, event_time);
    }
    if (net >= m_NetConsumers.size()) {
        return;
    }
    for (const std::size_t elem_i : m_NetConsumers[net]) {
        const DigitalElement &elem = m_Elements[elem_i];
        const std::vector<DigitalLevel> outs =
            EvaluateElementTransient(elem, GatherInputs(elem, m_TrialScheduler), m_TrialElements[elem_i]);
        for (std::size_t k = 0; k < elem.Outputs.size() && k < outs.size(); ++k) {
            m_TrialScheduler.Schedule(elem.Outputs[k], outs[k], event_time + elem.PropagationDelay);
        }
    }
}

} // namespace Nodalys
