/**
 * @file    digital_elements.h
 * @brief   Four-value logic primitives, stateful latches/flip-flops, and extensible callback element descriptors.
 */

#ifndef NODALYS_DIGITAL_ELEMENTS_H
#define NODALYS_DIGITAL_ELEMENTS_H

#include "digital/digital_scheduler.h"
#include "nodalys/types.h"
#include <array>
#include <functional>
#include <string>
#include <vector>

namespace Nodalys {

/**
 * @enum    DigitalElementKind
 * @brief   Behavioral class of an event-driven digital element.
 */
enum class DigitalElementKind {
    GATE,             ///< Multi-input combinational IEEE-1364 four-value gate.
    SR_LATCH,         ///< Active-high cross-coupled NOR set-reset latch.
    D_FLIP_FLOP,      ///< Rising-edge D flip-flop with optional active-high async Set and Reset.
    TRI_STATE_BUFFER, ///< Digital buffer gated by active-high or active-low output enable.
    SHIFT_REGISTER_8, ///< Latched 8-bit SIPO shift register (`74HC595` / `TPIC6B595`).
    CALLBACK          ///< User- or HDL-provided state evaluation callback for co-simulation extensions.
};

/**
 * @struct  DigitalElementState
 * @brief   Mutable sequential storage carried per element instance and snapshotted for rollback.
 */
struct DigitalElementState {
    DigitalLevel StoredQ = DigitalLevel::LOW;
    DigitalLevel LastClock = DigitalLevel::UNKNOWN;
    DigitalLevel LastLatchClock = DigitalLevel::UNKNOWN;
    std::array<DigitalLevel, 8> ShiftBits{DigitalLevel::LOW,
                                          DigitalLevel::LOW,
                                          DigitalLevel::LOW,
                                          DigitalLevel::LOW,
                                          DigitalLevel::LOW,
                                          DigitalLevel::LOW,
                                          DigitalLevel::LOW,
                                          DigitalLevel::LOW};
    std::array<DigitalLevel, 8> LatchBits{DigitalLevel::LOW,
                                          DigitalLevel::LOW,
                                          DigitalLevel::LOW,
                                          DigitalLevel::LOW,
                                          DigitalLevel::LOW,
                                          DigitalLevel::LOW,
                                          DigitalLevel::LOW,
                                          DigitalLevel::LOW};
};

/**
 * @struct  DigitalElement
 * @brief   Structural and timing definition of one event-driven digital gate, latch, flip-flop, or callback block.
 */
struct DigitalElement {
    /// Callback evaluating outputs and updating `state` given current input levels.
    using EvalCallback =
        std::function<std::vector<DigitalLevel>(const std::vector<DigitalLevel> &, DigitalElementState &)>;

    std::string Name;
    DigitalElementKind Kind = DigitalElementKind::GATE;
    LogicGateType GateType = LogicGateType::AND;
    bool ActiveLowEnable = false;
    bool ActiveLowClear = true;
    bool InvertParallelOutputs = false;
    DigitalOutputMode OutputMode = DigitalOutputMode::PUSH_PULL;
    std::vector<DigitalNetId> Inputs;
    std::vector<DigitalNetId> Outputs;
    double PropagationDelay = 1e-9;
    EvalCallback Callback;
};

// Combinational & Element Evaluation
[[nodiscard]] DigitalLevel InvertDigitalLevel(DigitalLevel level);
[[nodiscard]] DigitalLevel EvaluateCombinationalGate(LogicGateType gate_type, const std::vector<DigitalLevel> &inputs);
[[nodiscard]] DigitalLevel ApplyOutputMode(DigitalLevel level, DigitalOutputMode mode);
[[nodiscard]] std::vector<DigitalLevel>
EvaluateElementDc(const DigitalElement &element, const std::vector<DigitalLevel> &inputs, DigitalElementState &state);
[[nodiscard]] std::vector<DigitalLevel> EvaluateElementTransient(const DigitalElement &element,
                                                                 const std::vector<DigitalLevel> &inputs,
                                                                 DigitalElementState &state);
void ResolveDigitalDcFixedPoint(const std::vector<DigitalElement> &elements,
                                std::vector<DigitalLevel> &levels,
                                std::vector<DigitalElementState> &states);

} // namespace Nodalys

#endif // NODALYS_DIGITAL_ELEMENTS_H
