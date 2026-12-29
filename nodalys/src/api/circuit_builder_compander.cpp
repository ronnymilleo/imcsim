/**
 * @file    circuit_builder_compander.cpp
 * @brief   Dual compander builder method of CircuitBuilder.
 */

#include "nodalys/circuit_builder.h"

#include "api/circuit_builder_impl.h"
#include "compiler/circuit_description.h"
#include <utility>

namespace Nodalys {

/**
 * @brief   Adds a single-section dual compander (NE570 / SA571 / V571) device in compressor or expander mode.
 * @details Terminal currents are reported as `name.IN`, `name.CRECT`, `name.VDD`, `name.GND`, `name.OUT`, and
 *          `name.VREF`.
 * @param[in] name    Element designator.
 * @param[in] in      Audio signal input node.
 * @param[in] crect   External rectifier timing capacitor node.
 * @param[in] vdd     Positive supply rail node.
 * @param[in] gnd     Ground / negative supply rail node.
 * @param[in] out     Compressed or expanded audio output node.
 * @param[in] vref    Internal bias voltage reference node (`BiasRatio * VDD`).
 * @param[in] params  Compander mode, reference voltage, gain floor, impedances, bias ratio, headroom, and supply
 *                    current.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddCompander(std::string name,
                                             const NodeId in,
                                             const NodeId crect,
                                             const NodeId vdd,
                                             const NodeId gnd,
                                             const NodeId out,
                                             const NodeId vref,
                                             const CompanderParameters &params) {
    m_Impl->Description.TrackNodes({in, crect, vdd, gnd, out, vref});
    m_Impl->Description.Elements.push_back(CompanderSpec{
        .Name = std::move(name),
        .In = in,
        .Crect = crect,
        .Vdd = vdd,
        .Gnd = gnd,
        .Out = out,
        .Vref = vref,
        .Params = params,
    });
    return *this;
}

} // namespace Nodalys
