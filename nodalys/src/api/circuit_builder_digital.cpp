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
