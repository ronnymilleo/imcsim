/**
 * @file    circuit_builder_charge_pump.cpp
 * @brief   DC-DC charge pump builder method of CircuitBuilder.
 */

#include "nodalys/circuit_builder.h"

#include "api/circuit_builder_impl.h"
#include "compiler/circuit_description.h"
#include <utility>

namespace Nodalys {

/**
 * @brief   Adds a five-terminal DC-DC charge pump (LT1054 / TC1044SCPA / MAX1044).
 * @details Terminal currents are reported as `name.VDD`, `name.GND`, `name.CAP_P`, `name.CAP_N`, and `name.VOUT`.
 * @param[in] name    Element designator.
 * @param[in] vdd     Positive supply input node.
 * @param[in] gnd     Ground reference node.
 * @param[in] cap_p   Flying capacitor positive terminal node.
 * @param[in] cap_n   Flying capacitor negative terminal node.
 * @param[in] vout    Doubled or inverted output node.
 * @param[in] params  Charge pump topology, simulation mode, oscillator, resistance, drop, and current parameters.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddChargePump(std::string name,
                                              const NodeId vdd,
                                              const NodeId gnd,
                                              const NodeId cap_p,
                                              const NodeId cap_n,
                                              const NodeId vout,
                                              const ChargePumpParameters &params) {
    m_Impl->Description.TrackNodes({vdd, gnd, cap_p, cap_n, vout});
    m_Impl->Description.Elements.push_back(ChargePumpSpec{
        .Name = std::move(name),
        .Vdd = vdd,
        .Gnd = gnd,
        .CapP = cap_p,
        .CapN = cap_n,
        .Vout = vout,
        .Params = params,
    });
    return *this;
}

/**
 * @brief   Adds a six-terminal single-converter dual-rail DC-DC charge pump.
 * @details Terminal currents are reported as `name.VDD`, `name.GND`, `name.CAP_P`, `name.CAP_N`, `name.VOUT_NEG`, and
 *          `name.VOUT_POS`.
 * @param[in] name      Element designator.
 * @param[in] vdd       Positive supply input node.
 * @param[in] gnd       Ground reference node.
 * @param[in] cap_p     Flying capacitor positive terminal node.
 * @param[in] cap_n     Flying capacitor negative terminal node.
 * @param[in] vout_neg  Inverted negative output rail node.
 * @param[in] vout_pos  Doubled positive output rail node.
 * @param[in] params    Dual-rail simulation mode, oscillator, resistance, drop, coupling, and current parameters.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddDualRailChargePump(std::string name,
                                                      const NodeId vdd,
                                                      const NodeId gnd,
                                                      const NodeId cap_p,
                                                      const NodeId cap_n,
                                                      const NodeId vout_neg,
                                                      const NodeId vout_pos,
                                                      const DualRailChargePumpParameters &params) {
    m_Impl->Description.TrackNodes({vdd, gnd, cap_p, cap_n, vout_neg, vout_pos});
    m_Impl->Description.Elements.push_back(DualRailChargePumpSpec{
        .Name = std::move(name),
        .Vdd = vdd,
        .Gnd = gnd,
        .CapP = cap_p,
        .CapN = cap_n,
        .VoutNeg = vout_neg,
        .VoutPos = vout_pos,
        .Params = params,
    });
    return *this;
}

} // namespace Nodalys
