/**
 * @file    circuit_builder_comparator.cpp
 * @brief   Analog voltage comparator builder method of CircuitBuilder.
 */

#include "nodalys/circuit_builder.h"

#include "api/circuit_builder_impl.h"
#include "compiler/circuit_description.h"
#include <utility>

namespace Nodalys {

/**
 * @brief   Adds an analog voltage comparator (LM311 / LM393 / TLV3501) device.
 * @details Terminal currents are reported as `name.INP`, `name.INN`, `name.VDD`, `name.VEE`, and `name.OUT`.
 * @param[in] name    Element designator.
 * @param[in] in_pos  Non-inverting differential input node (`IN+`).
 * @param[in] in_neg  Inverting differential input node (`IN-`).
 * @param[in] vdd     Positive supply rail node (`VDD`).
 * @param[in] vee     Negative supply rail node (`VEE`).
 * @param[in] out     Comparator output node (`OUT`).
 * @param[in] params  Comparator output stage, gain, impedances, headrooms, hysteresis, delay, and supply current.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddComparator(std::string name,
                                              const NodeId in_pos,
                                              const NodeId in_neg,
                                              const NodeId vdd,
                                              const NodeId vee,
                                              const NodeId out,
                                              const ComparatorParameters &params) {
    m_Impl->Description.TrackNodes({in_pos, in_neg, vdd, vee, out});
    m_Impl->Description.Elements.push_back(ComparatorSpec{
        .Name = std::move(name),
        .InPos = in_pos,
        .InNeg = in_neg,
        .Vdd = vdd,
        .Vee = vee,
        .Out = out,
        .Params = params,
    });
    return *this;
}

} // namespace Nodalys
