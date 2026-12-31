/**
 * @file    circuit_builder_ota.cpp
 * @brief   Operational transconductance amplifier builder method of CircuitBuilder.
 */

#include "nodalys/circuit_builder.h"

#include "api/circuit_builder_impl.h"
#include "compiler/circuit_description.h"
#include <utility>

namespace Nodalys {

/**
 * @brief   Adds an operational transconductance amplifier (LM13700 / CA3080 / CA3094) device.
 * @details Terminal currents are reported as `name.INP`, `name.INN`, `name.IABC`, `name.VDD`, `name.VEE`, and
 *          `name.OUT`.
 * @param[in] name    Element designator.
 * @param[in] in_pos  Non-inverting differential input node (`IN+`).
 * @param[in] in_neg  Inverting differential input node (`IN-`).
 * @param[in] i_abc   Amplifier bias current control node (`I_ABC`).
 * @param[in] vdd     Positive supply rail node (`VDD`).
 * @param[in] vee     Negative supply rail node (`VEE`).
 * @param[in] out     High-impedance current output node (`OUT`).
 * @param[in] params  OTA transconductance, bias pin, impedance, headroom, supply current, and linearizing-diode
 *                    parameters.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddOta(std::string name,
                                       const NodeId in_pos,
                                       const NodeId in_neg,
                                       const NodeId i_abc,
                                       const NodeId vdd,
                                       const NodeId vee,
                                       const NodeId out,
                                       const OtaParameters &params) {
    m_Impl->Description.TrackNodes({in_pos, in_neg, i_abc, vdd, vee, out});
    m_Impl->Description.Elements.push_back(OtaSpec{
        .Name = std::move(name),
        .InPos = in_pos,
        .InNeg = in_neg,
        .Iabc = i_abc,
        .Vdd = vdd,
        .Vee = vee,
        .Out = out,
        .Params = params,
    });
    return *this;
}

/**
 * @brief   Adds an uncommitted LM13700 NPN Darlington output buffer lowered to two Gummel-Poon NPN transistors.
 * @details Terminal currents are reported as `name.IN`, `name.VDD`, and `name.OUT`, summing both collectors into
 *          `VDD` so KCL holds identically across DC, AC, and transient analyses.
 * @param[in] name    Element designator.
 * @param[in] in      Buffer base input node (`IN`).
 * @param[in] vdd     Positive supply collector rail node (`VDD`).
 * @param[in] out     Open-emitter output node (`OUT`), requiring an external pull-down or current sink.
 * @param[in] params  Darlington NPN Gummel-Poon parameters and output transistor area scale.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddOtaBuffer(std::string name,
                                             const NodeId in,
                                             const NodeId vdd,
                                             const NodeId out,
                                             const OtaBufferParameters &params) {
    m_Impl->Description.TrackNodes({in, vdd, out});
    m_Impl->Description.Elements.push_back(OtaBufferSpec{
        .Name = std::move(name),
        .In = in,
        .Vdd = vdd,
        .Out = out,
        .Params = params,
    });
    return *this;
}

} // namespace Nodalys
