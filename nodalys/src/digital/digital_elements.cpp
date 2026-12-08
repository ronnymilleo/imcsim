/**
 * @file    digital_elements.cpp
 * @brief   Four-value logic primitives, stateful latches/flip-flops, and extensible callback element descriptors.
 */

#include "digital/digital_elements.h"

#include <array>
#include <cstddef>

namespace Nodalys {

namespace {

DigitalLevel NormalizeInput(const DigitalLevel level) {
    return (level == DigitalLevel::LOW || level == DigitalLevel::HIGH) ? level : DigitalLevel::UNKNOWN;
}

DigitalLevel EvaluateAnd(const std::vector<DigitalLevel> &inputs) {
    if (inputs.empty()) {
        return DigitalLevel::UNKNOWN;
    }
    bool has_unknown = false;
    for (const DigitalLevel raw : inputs) {
        const DigitalLevel level = NormalizeInput(raw);
        if (level == DigitalLevel::LOW) {
            return DigitalLevel::LOW;
        }
        if (level == DigitalLevel::UNKNOWN) {
            has_unknown = true;
        }
    }
    return has_unknown ? DigitalLevel::UNKNOWN : DigitalLevel::HIGH;
}

DigitalLevel EvaluateOr(const std::vector<DigitalLevel> &inputs) {
    if (inputs.empty()) {
        return DigitalLevel::UNKNOWN;
    }
    bool has_unknown = false;
    for (const DigitalLevel raw : inputs) {
        const DigitalLevel level = NormalizeInput(raw);
        if (level == DigitalLevel::HIGH) {
            return DigitalLevel::HIGH;
        }
        if (level == DigitalLevel::UNKNOWN) {
            has_unknown = true;
        }
    }
    return has_unknown ? DigitalLevel::UNKNOWN : DigitalLevel::LOW;
}

DigitalLevel EvaluateXor(const std::vector<DigitalLevel> &inputs) {
    if (inputs.empty()) {
        return DigitalLevel::UNKNOWN;
    }
    bool is_odd = false;
    for (const DigitalLevel raw : inputs) {
        const DigitalLevel level = NormalizeInput(raw);
        if (level == DigitalLevel::UNKNOWN) {
            return DigitalLevel::UNKNOWN;
        }
        if (level == DigitalLevel::HIGH) {
            is_odd = !is_odd;
        }
    }
    return is_odd ? DigitalLevel::HIGH : DigitalLevel::LOW;
}

std::vector<DigitalLevel>
EvaluateSrLatch(const std::vector<DigitalLevel> &inputs, DigitalElementState &state, const bool is_dc) {
    const DigitalLevel set = inputs.size() > 0 ? NormalizeInput(inputs[0]) : DigitalLevel::LOW;
    const DigitalLevel reset = inputs.size() > 1 ? NormalizeInput(inputs[1]) : DigitalLevel::LOW;
    if (set == DigitalLevel::HIGH && reset == DigitalLevel::HIGH) {
        state.StoredQ = DigitalLevel::UNKNOWN;
        return {DigitalLevel::LOW, DigitalLevel::LOW};
    }
    if (set == DigitalLevel::HIGH && reset == DigitalLevel::LOW) {
        state.StoredQ = DigitalLevel::HIGH;
        return {DigitalLevel::HIGH, DigitalLevel::LOW};
    }
    if (set == DigitalLevel::LOW && reset == DigitalLevel::HIGH) {
        state.StoredQ = DigitalLevel::LOW;
        return {DigitalLevel::LOW, DigitalLevel::HIGH};
    }
    if (set == DigitalLevel::LOW && reset == DigitalLevel::LOW) {
        const DigitalLevel q = is_dc ? DigitalLevel::UNKNOWN : state.StoredQ;
        return {q, InvertDigitalLevel(q)};
    }
    if (set == DigitalLevel::HIGH) {
        state.StoredQ = DigitalLevel::UNKNOWN;
        return {DigitalLevel::UNKNOWN, DigitalLevel::LOW};
    }
    if (reset == DigitalLevel::HIGH) {
        state.StoredQ = DigitalLevel::LOW;
        return {DigitalLevel::LOW, DigitalLevel::UNKNOWN};
    }
    return {DigitalLevel::UNKNOWN, DigitalLevel::UNKNOWN};
}

std::vector<DigitalLevel>
ResolveAsyncDff(const DigitalLevel set, const DigitalLevel reset, DigitalElementState &state) {
    if (set == DigitalLevel::HIGH && reset == DigitalLevel::HIGH) {
        state.StoredQ = DigitalLevel::HIGH;
        return {DigitalLevel::HIGH, DigitalLevel::HIGH};
    }
    if (set == DigitalLevel::HIGH) {
        state.StoredQ = DigitalLevel::HIGH;
        return {DigitalLevel::HIGH, DigitalLevel::LOW};
    }
    if (reset == DigitalLevel::HIGH) {
        state.StoredQ = DigitalLevel::LOW;
        return {DigitalLevel::LOW, DigitalLevel::HIGH};
    }
    return {};
}

std::vector<DigitalLevel>
EvaluateDFlipFlop(const std::vector<DigitalLevel> &inputs, DigitalElementState &state, const bool is_dc) {
    const DigitalLevel d = inputs.size() > 0 ? NormalizeInput(inputs[0]) : DigitalLevel::LOW;
    const DigitalLevel clk = inputs.size() > 1 ? NormalizeInput(inputs[1]) : DigitalLevel::LOW;
    const DigitalLevel set = inputs.size() > 2 ? NormalizeInput(inputs[2]) : DigitalLevel::LOW;
    const DigitalLevel reset = inputs.size() > 3 ? NormalizeInput(inputs[3]) : DigitalLevel::LOW;
    const DigitalLevel prev_clk = state.LastClock;
    state.LastClock = clk;
    if (const std::vector<DigitalLevel> async_out = ResolveAsyncDff(set, reset, state); !async_out.empty()) {
        return async_out;
    }
    if (!is_dc && prev_clk == DigitalLevel::LOW && clk == DigitalLevel::HIGH) {
        state.StoredQ = d;
    }
    return {state.StoredQ, InvertDigitalLevel(state.StoredQ)};
}

std::vector<DigitalLevel> EvaluateTriStateBuffer(const std::vector<DigitalLevel> &inputs,
                                                 const bool active_low_enable) {
    const DigitalLevel data = !inputs.empty() ? NormalizeInput(inputs[0]) : DigitalLevel::UNKNOWN;
    const DigitalLevel enable = inputs.size() > 1 ? NormalizeInput(inputs[1]) : DigitalLevel::LOW;
    const bool is_disabled = active_low_enable ? (enable == DigitalLevel::HIGH) : (enable == DigitalLevel::LOW);
    if (is_disabled) {
        return {DigitalLevel::HIGH_Z};
    }
    const bool is_enabled = active_low_enable ? (enable == DigitalLevel::LOW) : (enable == DigitalLevel::HIGH);
    return {is_enabled ? data : DigitalLevel::UNKNOWN};
}

std::vector<DigitalLevel> ApplyModeToOutputs(std::vector<DigitalLevel> outputs, const DigitalOutputMode mode) {
    for (DigitalLevel &level : outputs) {
        level = ApplyOutputMode(level, mode);
    }
    return outputs;
}

std::vector<DigitalLevel>
ResolveShiftRegisterOutputs(const DigitalElement &element, const DigitalElementState &state, const DigitalLevel oe) {
    const bool oe_disabled = element.ActiveLowEnable ? (oe == DigitalLevel::HIGH) : (oe == DigitalLevel::LOW);
    const bool oe_enabled = element.ActiveLowEnable ? (oe == DigitalLevel::LOW) : (oe == DigitalLevel::HIGH);
    std::vector<DigitalLevel> outputs(9, DigitalLevel::UNKNOWN);
    for (std::size_t i = 0; i < 8; ++i) {
        if (oe_disabled) {
            outputs[i] = DigitalLevel::HIGH_Z;
        } else if (oe_enabled) {
            const DigitalLevel bit =
                element.InvertParallelOutputs ? InvertDigitalLevel(state.LatchBits[i]) : state.LatchBits[i];
            outputs[i] = ApplyOutputMode(bit, element.OutputMode);
        }
    }
    outputs[8] = state.ShiftBits[7];
    return outputs;
}

std::vector<DigitalLevel> EvaluateShiftRegister8(const DigitalElement &element,
                                                 const std::vector<DigitalLevel> &inputs,
                                                 DigitalElementState &state,
                                                 const bool is_dc) {
    const DigitalLevel ser = !inputs.empty() ? NormalizeInput(inputs[0]) : DigitalLevel::LOW;
    const DigitalLevel srclk = inputs.size() > 1 ? NormalizeInput(inputs[1]) : DigitalLevel::LOW;
    const DigitalLevel rclk = inputs.size() > 2 ? NormalizeInput(inputs[2]) : DigitalLevel::LOW;
    const DigitalLevel srclr = inputs.size() > 3 ? NormalizeInput(inputs[3])
                                                 : (element.ActiveLowClear ? DigitalLevel::HIGH : DigitalLevel::LOW);
    const DigitalLevel oe = inputs.size() > 4 ? NormalizeInput(inputs[4])
                                              : (element.ActiveLowEnable ? DigitalLevel::LOW : DigitalLevel::HIGH);
    const DigitalLevel prev_srclk = state.LastClock;
    const DigitalLevel prev_rclk = state.LastLatchClock;
    state.LastClock = srclk;
    state.LastLatchClock = rclk;
    if (!is_dc && prev_rclk == DigitalLevel::LOW && rclk == DigitalLevel::HIGH) {
        state.LatchBits = state.ShiftBits;
    }
    const bool clear_active = element.ActiveLowClear ? (srclr == DigitalLevel::LOW) : (srclr == DigitalLevel::HIGH);
    if (clear_active) {
        state.ShiftBits.fill(DigitalLevel::LOW);
    } else if (!is_dc && prev_srclk == DigitalLevel::LOW && srclk == DigitalLevel::HIGH) {
        for (std::size_t bit = 7; bit > 0; --bit) {
            state.ShiftBits[bit] = state.ShiftBits[bit - 1];
        }
        state.ShiftBits[0] = ser;
    }
    return ResolveShiftRegisterOutputs(element, state, oe);
}

} // namespace

/**
 * @brief   Inverts a four-value logic level (`LOW` <-> `HIGH`; `UNKNOWN` and `HIGH_Z` map to `UNKNOWN`).
 * @param[in] level  Input four-value logic level.
 * @return  Logical complement or `DigitalLevel::UNKNOWN`.
 */
DigitalLevel InvertDigitalLevel(const DigitalLevel level) {
    switch (level) {
    case DigitalLevel::LOW:
        return DigitalLevel::HIGH;
    case DigitalLevel::HIGH:
        return DigitalLevel::LOW;
    case DigitalLevel::UNKNOWN:
    case DigitalLevel::HIGH_Z:
    default:
        return DigitalLevel::UNKNOWN;
    }
}

/**
 * @brief   Evaluates an IEEE-1364 four-value combinational gate truth table with controlling-value propagation.
 * @param[in] gate_type  Logic gate function.
 * @param[in] inputs     Current input net levels.
 * @return  Resulting output four-value level.
 */
DigitalLevel EvaluateCombinationalGate(const LogicGateType gate_type, const std::vector<DigitalLevel> &inputs) {
    switch (gate_type) {
    case LogicGateType::NOT:
        return inputs.empty() ? DigitalLevel::UNKNOWN : InvertDigitalLevel(NormalizeInput(inputs[0]));
    case LogicGateType::BUFFER:
    case LogicGateType::SCHMITT_TRIGGER:
        return inputs.empty() ? DigitalLevel::UNKNOWN : NormalizeInput(inputs[0]);
    case LogicGateType::AND:
        return EvaluateAnd(inputs);
    case LogicGateType::NAND:
        return InvertDigitalLevel(EvaluateAnd(inputs));
    case LogicGateType::OR:
        return EvaluateOr(inputs);
    case LogicGateType::NOR:
        return InvertDigitalLevel(EvaluateOr(inputs));
    case LogicGateType::XOR:
        return EvaluateXor(inputs);
    case LogicGateType::XNOR:
        return InvertDigitalLevel(EvaluateXor(inputs));
    default:
        return DigitalLevel::UNKNOWN;
    }
}

/**
 * @brief   Applies the electrical output stage mode to a driven discrete logic level.
 * @param[in] level  Logical output level computed by the element truth table.
 * @param[in] mode   Output stage mode (`PUSH_PULL`, `OPEN_DRAIN`, or `TRI_STATE`).
 * @return  `HIGH_Z` when `OPEN_DRAIN` drives logical `HIGH`, otherwise `level` unchanged.
 */
DigitalLevel ApplyOutputMode(const DigitalLevel level, const DigitalOutputMode mode) {
    if (mode == DigitalOutputMode::OPEN_DRAIN && level == DigitalLevel::HIGH) {
        return DigitalLevel::HIGH_Z;
    }
    return level;
}

/**
 * @brief   Evaluates an element's steady-state DC operating-point outputs without firing clock edges.
 * @param[in]     element  Element descriptor.
 * @param[in]     inputs   Input net levels sampled at the DC iterate.
 * @param[in,out] state    Sequential state updated with async set/reset and initial clock level.
 * @return  Vector of output four-value levels matching `element.Outputs`.
 */
std::vector<DigitalLevel>
EvaluateElementDc(const DigitalElement &element, const std::vector<DigitalLevel> &inputs, DigitalElementState &state) {
    switch (element.Kind) {
    case DigitalElementKind::GATE:
        return ApplyModeToOutputs({EvaluateCombinationalGate(element.GateType, inputs)}, element.OutputMode);
    case DigitalElementKind::SR_LATCH:
        return ApplyModeToOutputs(EvaluateSrLatch(inputs, state, true), element.OutputMode);
    case DigitalElementKind::D_FLIP_FLOP:
        return ApplyModeToOutputs(EvaluateDFlipFlop(inputs, state, true), element.OutputMode);
    case DigitalElementKind::TRI_STATE_BUFFER:
        return ApplyModeToOutputs(EvaluateTriStateBuffer(inputs, element.ActiveLowEnable), element.OutputMode);
    case DigitalElementKind::SHIFT_REGISTER_8:
        return EvaluateShiftRegister8(element, inputs, state, true);
    case DigitalElementKind::CALLBACK:
        return element.Callback ? element.Callback(inputs, state)
                                : std::vector<DigitalLevel>(element.Outputs.size(), DigitalLevel::UNKNOWN);
    default:
        return std::vector<DigitalLevel>(element.Outputs.size(), DigitalLevel::UNKNOWN);
    }
}

/**
 * @brief   Evaluates an element in transient simulation, updating edge-triggered state when appropriate.
 * @param[in]     element  Element descriptor.
 * @param[in]     inputs   Current discrete input net levels.
 * @param[in,out] state    Sequential element state updated in place.
 * @return  Vector of new output four-value levels matching `element.Outputs`.
 */
std::vector<DigitalLevel> EvaluateElementTransient(const DigitalElement &element,
                                                   const std::vector<DigitalLevel> &inputs,
                                                   DigitalElementState &state) {
    switch (element.Kind) {
    case DigitalElementKind::GATE:
        return ApplyModeToOutputs({EvaluateCombinationalGate(element.GateType, inputs)}, element.OutputMode);
    case DigitalElementKind::SR_LATCH:
        return ApplyModeToOutputs(EvaluateSrLatch(inputs, state, false), element.OutputMode);
    case DigitalElementKind::D_FLIP_FLOP:
        return ApplyModeToOutputs(EvaluateDFlipFlop(inputs, state, false), element.OutputMode);
    case DigitalElementKind::TRI_STATE_BUFFER:
        return ApplyModeToOutputs(EvaluateTriStateBuffer(inputs, element.ActiveLowEnable), element.OutputMode);
    case DigitalElementKind::SHIFT_REGISTER_8:
        return EvaluateShiftRegister8(element, inputs, state, false);
    case DigitalElementKind::CALLBACK:
        return element.Callback ? element.Callback(inputs, state)
                                : std::vector<DigitalLevel>(element.Outputs.size(), DigitalLevel::UNKNOWN);
    default:
        return std::vector<DigitalLevel>(element.Outputs.size(), DigitalLevel::UNKNOWN);
    }
}

} // namespace Nodalys
