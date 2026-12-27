/**
 * @file    circuit_builder_power.cpp
 * @brief   Power-management builder methods of CircuitBuilder.
 */

#include "nodalys/circuit_builder.h"

#include "api/circuit_builder_impl.h"
#include "compiler/circuit_description.h"
#include <utility>

namespace Nodalys {

/**
 * @brief   Adds a three-terminal fixed or adjustable linear voltage regulator (78Lxx / 78xx / 79xx / LM317).
 * @details Terminal currents are reported as `name.IN`, `name.REF`, and `name.OUT`. Positive `RegulatedVoltage`
 *          models positive regulators; negative values model negative regulators (79xx).
 * @param[in] name    Element designator.
 * @param[in] in      Unregulated input supply node.
 * @param[in] ref     Reference node (`GND` for fixed regulators, `ADJ` for LM317).
 * @param[in] out     Regulated output node.
 * @param[in] params  Voltage, dropout, output resistance, current limit, quiescent current, and PSRR parameters.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddLinearRegulator(std::string name,
                                                   const NodeId in,
                                                   const NodeId ref,
                                                   const NodeId out,
                                                   const LinearRegulatorParameters &params) {
    m_Impl->Description.TrackNodes({in, ref, out});
    m_Impl->Description.Elements.push_back(LinearRegulatorSpec{
        .Name = std::move(name),
        .In = in,
        .Ref = ref,
        .Out = out,
        .Params = params,
    });
    return *this;
}

} // namespace Nodalys
