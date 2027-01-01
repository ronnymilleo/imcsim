/**
 * @file    digital_specs.h
 * @brief   Typed element specifications for event-driven digital logic primitives collected by CircuitBuilder.
 */

#ifndef NODALYS_COMPILER_DIGITAL_SPECS_H
#define NODALYS_COMPILER_DIGITAL_SPECS_H

#include "nodalys/types.h"
#include <optional>
#include <string>
#include <vector>

namespace Nodalys {

/// Specification for an event-driven edge-triggered D flip-flop.
struct DigitalDFlipFlopSpec {
    std::string Name;
    NodeId Q = 0;
    NodeId QBar = 0;
    NodeId D = 0;
    NodeId Clk = 0;
    DigitalGateParameters Params;
    std::optional<NodeId> Set;
    std::optional<NodeId> Reset;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const DigitalDFlipFlopSpec &) const = default;
};

/// Specification for an event-driven combinational digital logic gate.
struct DigitalGateSpec {
    std::string Name;
    LogicGateType Type = LogicGateType::AND;
    NodeId Out = 0;
    std::vector<NodeId> Inputs;
    DigitalGateParameters Params;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const DigitalGateSpec &) const = default;
};

/// Specification for an event-driven SR latch.
struct DigitalSRLatchSpec {
    std::string Name;
    NodeId Q = 0;
    NodeId QBar = 0;
    NodeId Set = 0;
    NodeId Reset = 0;
    DigitalGateParameters Params;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const DigitalSRLatchSpec &) const = default;
};

/// Specification for a native event-driven 8-bit latched SIPO shift register (`74HC595` / `TPIC6B595`).
struct DigitalShiftRegister8Spec {
    std::string Name;
    DigitalShiftRegister8Pins Pins;
    DigitalShiftRegisterParameters Params;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const DigitalShiftRegister8Spec &) const = default;
};

/// Specification for a tri-state event-driven digital buffer with active-high or active-low enable.
struct DigitalTriStateSpec {
    std::string Name;
    NodeId Out = 0;
    NodeId In = 0;
    NodeId Enable = 0;
    bool ActiveLowEnable = false;
    DigitalGateParameters Params;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const DigitalTriStateSpec &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_COMPILER_DIGITAL_SPECS_H
