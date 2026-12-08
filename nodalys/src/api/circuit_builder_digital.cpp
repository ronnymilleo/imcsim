/**
 * @file    circuit_builder_digital.cpp
 * @brief   Event-driven digital logic builder methods of CircuitBuilder.
 */

#include "nodalys/circuit_builder.h"

#include "api/circuit_builder_impl.h"
#include "compiler/circuit_description.h"
#include <utility>

namespace Nodalys {

/**
 * @brief   Adds a multi-input event-driven combinational digital gate.
 * @param[in] name    Element designator.
 * @param[in] type    Logic gate function.
 * @param[in] out     Output node.
 * @param[in] inputs  Input node list.
 * @param[in] params  Switching thresholds, propagation delay, edge times, and bridge impedances.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddDigitalGate(std::string name,
                                               const LogicGateType type,
                                               const NodeId out,
                                               std::vector<NodeId> inputs,
                                               const DigitalGateParameters &params) {
    m_Impl->Description.TrackNode(out);
    for (const NodeId in_id : inputs) {
        m_Impl->Description.TrackNode(in_id);
    }
    m_Impl->Description.Elements.push_back(DigitalGateSpec{
        .Name = std::move(name),
        .Type = type,
        .Out = out,
        .Inputs = std::move(inputs),
        .Params = params,
    });
    return *this;
}

/**
 * @brief   Adds a single-input event-driven digital inverter (NOT gate).
 * @param[in] name    Element designator.
 * @param[in] out     Output node.
 * @param[in] in      Input node.
 * @param[in] params  Digital gate parameters.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddDigitalInverter(std::string name,
                                                   const NodeId out,
                                                   const NodeId in,
                                                   const DigitalGateParameters &params) {
    return AddDigitalGate(std::move(name), LogicGateType::NOT, out, {in}, params);
}

/**
 * @brief   Adds a single-input event-driven digital buffer.
 * @param[in] name    Element designator.
 * @param[in] out     Output node.
 * @param[in] in      Input node.
 * @param[in] params  Digital gate parameters.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddDigitalBuffer(std::string name,
                                                 const NodeId out,
                                                 const NodeId in,
                                                 const DigitalGateParameters &params) {
    return AddDigitalGate(std::move(name), LogicGateType::BUFFER, out, {in}, params);
}

/**
 * @brief   Adds a tri-state event-driven digital buffer with active-high or active-low output enable.
 * @details When disabled, the output releases into high impedance (`HIGH_Z`). Passing `OutputMode::OPEN_DRAIN`
 *          combines tri-state enable gating with open-drain pull-down behavior on `HIGH`.
 * @param[in] name               Element designator.
 * @param[in] out                Output node.
 * @param[in] in                 Data input node.
 * @param[in] enable             Output enable input node.
 * @param[in] active_low_enable  True for active-low `/OE`, false for active-high `OE`.
 * @param[in] params             Digital gate timing, thresholds, and impedances.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddDigitalTriStateBuffer(std::string name,
                                                         const NodeId out,
                                                         const NodeId in,
                                                         const NodeId enable,
                                                         const bool active_low_enable,
                                                         const DigitalGateParameters &params) {
    DigitalGateParameters effective_params = params;
    if (effective_params.OutputMode == DigitalOutputMode::PUSH_PULL) {
        effective_params.OutputMode = DigitalOutputMode::TRI_STATE;
    }
    m_Impl->Description.TrackNodes({out, in, enable});
    m_Impl->Description.Elements.push_back(DigitalTriStateSpec{
        .Name = std::move(name),
        .Out = out,
        .In = in,
        .Enable = enable,
        .ActiveLowEnable = active_low_enable,
        .Params = effective_params,
    });
    return *this;
}

/**
 * @brief   Adds a native event-driven SR latch with active-high Set and Reset inputs.
 * @param[in] name    Element designator.
 * @param[in] q       Primary output node Q.
 * @param[in] q_bar   Complementary output node Q-bar.
 * @param[in] set     Active-high Set input node.
 * @param[in] reset   Active-high Reset input node.
 * @param[in] params  Digital gate parameters.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddDigitalSRLatch(std::string name,
                                                  const NodeId q,
                                                  const NodeId q_bar,
                                                  const NodeId set,
                                                  const NodeId reset,
                                                  const DigitalGateParameters &params) {
    m_Impl->Description.TrackNodes({q, q_bar, set, reset});
    m_Impl->Description.Elements.push_back(DigitalSRLatchSpec{
        .Name = std::move(name),
        .Q = q,
        .QBar = q_bar,
        .Set = set,
        .Reset = reset,
        .Params = params,
    });
    return *this;
}

/**
 * @brief   Adds a native event-driven 8-bit latched serial-in parallel-out shift register (`74HC595` / `TPIC6B595`).
 * @param[in] name    Element designator.
 * @param[in] pins    Shift register terminal nodes (`SER`, `SRCLK`, `RCLK`, `SRCLR`, `OE`, `Q0..Q7`, `QH'`).
 * @param[in] params  Timing, active-level polarity, output stage mode, and cascade driver parameters.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddDigitalShiftRegister8(std::string name,
                                                         const DigitalShiftRegister8Pins &pins,
                                                         const DigitalShiftRegisterParameters &params) {
    m_Impl->Description.TrackNodes({pins.Ser, pins.SrClk, pins.RClk, pins.SrClr, pins.Oe, pins.QhPrime});
    for (const NodeId q_node : pins.Q) {
        m_Impl->Description.TrackNode(q_node);
    }
    m_Impl->Description.Elements.push_back(DigitalShiftRegister8Spec{
        .Name = std::move(name),
        .Pins = pins,
        .Params = params,
    });
    return *this;
}

/**
 * @brief   Builds default parameters for a push-pull/tri-state `74HC595` 8-bit shift register at `v_high`.
 * @param[in] v_high  Supply/logic-high voltage in Volts.
 * @return  Configured `DigitalShiftRegisterParameters` preset.
 */
DigitalShiftRegisterParameters Make74HC595Parameters(const double v_high) {
    return {
        .Gate =
            {
                .VLow = 0.0,
                .VHigh = v_high,
                .VThresholdLow = 0.3 * v_high,
                .VThresholdHigh = 0.7 * v_high,
                .PropagationDelay = 12e-9,
                .RiseTime = 1e-9,
                .FallTime = 1e-9,
                .OutputResistance = 50.0,
                .InputResistance = 1e9,
                .HighZResistance = 1e9,
                .OutputMode = DigitalOutputMode::TRI_STATE,
            },
        .ActiveLowClear = true,
        .ActiveLowEnable = true,
        .InvertParallelOutputs = false,
        .CascadeOutputResistance = 50.0,
    };
}

/**
 * @brief   Builds default parameters for an open-drain low-side power sink `TPIC6B595` 8-bit shift register.
 * @param[in] v_high  Logic input/cascade voltage in Volts.
 * @return  Configured `DigitalShiftRegisterParameters` preset with active-low open-drain `DRAIN0..DRAIN7`.
 */
DigitalShiftRegisterParameters MakeTPIC6B595Parameters(const double v_high) {
    return {
        .Gate =
            {
                .VLow = 0.0,
                .VHigh = v_high,
                .VThresholdLow = 0.3 * v_high,
                .VThresholdHigh = 0.7 * v_high,
                .PropagationDelay = 15e-9,
                .RiseTime = 1e-9,
                .FallTime = 1e-9,
                .OutputResistance = 5.0,
                .InputResistance = 1e9,
                .HighZResistance = 1e9,
                .OutputMode = DigitalOutputMode::OPEN_DRAIN,
            },
        .ActiveLowClear = true,
        .ActiveLowEnable = true,
        .InvertParallelOutputs = true,
        .CascadeOutputResistance = 50.0,
    };
}

/**
 * @brief   Adds a rising-edge-triggered event-driven D flip-flop with optional asynchronous Set and Reset.
 * @param[in] name    Element designator.
 * @param[in] q       Primary output node Q.
 * @param[in] q_bar   Complementary output node Q-bar.
 * @param[in] d       Data input node D.
 * @param[in] clk     Clock input node.
 * @param[in] params  Digital gate parameters.
 * @param[in] set     Optional active-high asynchronous Set node.
 * @param[in] reset   Optional active-high asynchronous Reset node.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddDigitalDFlipFlop(std::string name,
                                                    const NodeId q,
                                                    const NodeId q_bar,
                                                    const NodeId d,
                                                    const NodeId clk,
                                                    const DigitalGateParameters &params,
                                                    const std::optional<NodeId> set,
                                                    const std::optional<NodeId> reset) {
    m_Impl->Description.TrackNodes({q, q_bar, d, clk});
    if (set) {
        m_Impl->Description.TrackNode(*set);
    }
    if (reset) {
        m_Impl->Description.TrackNode(*reset);
    }
    m_Impl->Description.Elements.push_back(DigitalDFlipFlopSpec{
        .Name = std::move(name),
        .Q = q,
        .QBar = q_bar,
        .D = d,
        .Clk = clk,
        .Params = params,
        .Set = set,
        .Reset = reset,
    });
    return *this;
}

} // namespace Nodalys
