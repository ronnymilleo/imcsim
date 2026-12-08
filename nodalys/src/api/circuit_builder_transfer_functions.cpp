/**
 * @file    circuit_builder_transfer_functions.cpp
 * @brief   Laplace \f$H(s)\f$ and Z-domain \f$H(z)\f$ transfer-function source builder methods of CircuitBuilder.
 */

#include "nodalys/circuit_builder.h"

#include "api/circuit_builder_impl.h"
#include "compiler/circuit_description.h"
#include <utility>

namespace Nodalys {

/**
 * @brief   Adds a voltage-controlled voltage source realizing a proper rational Laplace transfer function \f$H(s)\f$.
 * @param[in] name      Element designator.
 * @param[in] out_pos   Output positive node.
 * @param[in] out_neg   Output negative node.
 * @param[in] ctrl_pos  Controlling positive node.
 * @param[in] ctrl_neg  Controlling negative node.
 * @param[in] params    Numerator and denominator polynomial coefficients in ascending powers of \f$s\f$.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddLaplaceVoltage(std::string name,
                                                  const NodeId out_pos,
                                                  const NodeId out_neg,
                                                  const NodeId ctrl_pos,
                                                  const NodeId ctrl_neg,
                                                  LaplaceSourceParameters params) {
    m_Impl->Description.TrackNodes({out_pos, out_neg, ctrl_pos, ctrl_neg});
    m_Impl->Description.Elements.push_back(LaplaceSourceSpec{.Name = std::move(name),
                                                             .OutPos = out_pos,
                                                             .OutNeg = out_neg,
                                                             .CtrlPos = ctrl_pos,
                                                             .CtrlNeg = ctrl_neg,
                                                             .IsVoltage = true,
                                                             .Params = std::move(params)});
    return *this;
}

/**
 * @brief   Adds a voltage-controlled current source realizing a proper rational Laplace transfer function \f$H(s)\f$.
 * @param[in] name      Element designator.
 * @param[in] out_pos   Output positive node (current flows from `out_pos` to `out_neg`).
 * @param[in] out_neg   Output negative node.
 * @param[in] ctrl_pos  Controlling positive node.
 * @param[in] ctrl_neg  Controlling negative node.
 * @param[in] params    Numerator and denominator polynomial coefficients in ascending powers of \f$s\f$.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddLaplaceCurrent(std::string name,
                                                  const NodeId out_pos,
                                                  const NodeId out_neg,
                                                  const NodeId ctrl_pos,
                                                  const NodeId ctrl_neg,
                                                  LaplaceSourceParameters params) {
    m_Impl->Description.TrackNodes({out_pos, out_neg, ctrl_pos, ctrl_neg});
    m_Impl->Description.Elements.push_back(LaplaceSourceSpec{.Name = std::move(name),
                                                             .OutPos = out_pos,
                                                             .OutNeg = out_neg,
                                                             .CtrlPos = ctrl_pos,
                                                             .CtrlNeg = ctrl_neg,
                                                             .IsVoltage = false,
                                                             .Params = std::move(params)});
    return *this;
}

/**
 * @brief   Adds a voltage-controlled voltage source realizing a discrete-time Z-domain transfer function \f$H(z)\f$.
 * @param[in] name      Element designator.
 * @param[in] out_pos   Output positive node.
 * @param[in] out_neg   Output negative node.
 * @param[in] ctrl_pos  Controlling positive node.
 * @param[in] ctrl_neg  Controlling negative node.
 * @param[in] params    Numerator/denominator coefficients in \f$z^{-1}\f$ and sampling frequency in Hertz.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddZDomainVoltage(std::string name,
                                                  const NodeId out_pos,
                                                  const NodeId out_neg,
                                                  const NodeId ctrl_pos,
                                                  const NodeId ctrl_neg,
                                                  ZDomainSourceParameters params) {
    m_Impl->Description.TrackNodes({out_pos, out_neg, ctrl_pos, ctrl_neg});
    m_Impl->Description.Elements.push_back(ZDomainSourceSpec{.Name = std::move(name),
                                                             .OutPos = out_pos,
                                                             .OutNeg = out_neg,
                                                             .CtrlPos = ctrl_pos,
                                                             .CtrlNeg = ctrl_neg,
                                                             .IsVoltage = true,
                                                             .Params = std::move(params)});
    return *this;
}

/**
 * @brief   Adds a voltage-controlled current source realizing a discrete-time Z-domain transfer function \f$H(z)\f$.
 * @param[in] name      Element designator.
 * @param[in] out_pos   Output positive node (current flows from `out_pos` to `out_neg`).
 * @param[in] out_neg   Output negative node.
 * @param[in] ctrl_pos  Controlling positive node.
 * @param[in] ctrl_neg  Controlling negative node.
 * @param[in] params    Numerator/denominator coefficients in \f$z^{-1}\f$ and sampling frequency in Hertz.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddZDomainCurrent(std::string name,
                                                  const NodeId out_pos,
                                                  const NodeId out_neg,
                                                  const NodeId ctrl_pos,
                                                  const NodeId ctrl_neg,
                                                  ZDomainSourceParameters params) {
    m_Impl->Description.TrackNodes({out_pos, out_neg, ctrl_pos, ctrl_neg});
    m_Impl->Description.Elements.push_back(ZDomainSourceSpec{.Name = std::move(name),
                                                             .OutPos = out_pos,
                                                             .OutNeg = out_neg,
                                                             .CtrlPos = ctrl_pos,
                                                             .CtrlNeg = ctrl_neg,
                                                             .IsVoltage = false,
                                                             .Params = std::move(params)});
    return *this;
}

} // namespace Nodalys
