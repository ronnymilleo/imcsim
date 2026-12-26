/**
 * @file    circuit_builder_bbd.cpp
 * @brief   Bucket-brigade delay line builder methods of CircuitBuilder.
 */

#include "nodalys/circuit_builder.h"

#include "api/circuit_builder_impl.h"
#include "compiler/circuit_description.h"
#include <utility>

namespace Nodalys {

/**
 * @brief   Adds a dual-output bucket-brigade delay line (BBD) device with internal VCO or external clock mode.
 * @details Terminal currents are reported as `name.IN`, `name.CTRL`, `name.VDD`, `name.GND`, `name.OUT1`, and
 *          `name.OUT2`. `name.IN` and `name.GND` include the input shunt capacitance when non-zero.
 * @param[in] name    Element designator.
 * @param[in] in      Analog input node.
 * @param[in] ctrl    Clock control voltage (in `INTERNAL_VCO` mode) or external clock input (in `EXTERNAL_CLOCK`).
 * @param[in] vdd     Positive supply rail node.
 * @param[in] gnd     Local ground / reference rail node.
 * @param[in] out1    First delayed output tap node.
 * @param[in] out2    Second delayed output tap node (offset by one half-clock transfer).
 * @param[in] params  BBD stage count, clock, CTE, clipping, impedance, feedthrough, and noise parameters.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddBbd(std::string name,
                                       const NodeId in,
                                       const NodeId ctrl,
                                       const NodeId vdd,
                                       const NodeId gnd,
                                       const NodeId out1,
                                       const NodeId out2,
                                       const BbdParameters &params) {
    m_Impl->Description.TrackNodes({in, ctrl, vdd, gnd, out1, out2});
    m_Impl->Description.Elements.push_back(BbdSpec{
        .Name = std::move(name),
        .In = in,
        .Ctrl = ctrl,
        .Vdd = vdd,
        .Gnd = gnd,
        .Out1 = out1,
        .Out2 = out2,
        .Params = params,
    });
    return *this;
}

/**
 * @brief   Adds a two-phase BBD clock driver (MN3101 / MN3102) with `FAST_CV` or `TWO_PHASE_CLOCK` output mode.
 * @details Terminal currents are reported as `name.OSC`, `name.MOD`, `name.VDD`, `name.GND`, `name.CP1`, `name.CP2`,
 *          and `name.VGG`.
 * @param[in] name    Element designator.
 * @param[in] osc     External RC oscillator timing node (high-Z in `FAST_CV` mode).
 * @param[in] mod     Frequency/CV modulation input node.
 * @param[in] vdd     Positive supply rail node.
 * @param[in] gnd     Local ground / reference rail node.
 * @param[in] cp1     First clock or CV output node.
 * @param[in] cp2     Complementary clock or CV output node.
 * @param[in] vgg     BBD gate bias output node (`VggRatio * VDD`).
 * @param[in] params  Clock driver mode, frequency range, thresholds, impedances, and supply current.
 * @return  Reference to this builder for chaining.
 */
CircuitBuilder &CircuitBuilder::AddBbdClockDriver(std::string name,
                                                  const NodeId osc,
                                                  const NodeId mod,
                                                  const NodeId vdd,
                                                  const NodeId gnd,
                                                  const NodeId cp1,
                                                  const NodeId cp2,
                                                  const NodeId vgg,
                                                  const BbdClockDriverParameters &params) {
    m_Impl->Description.TrackNodes({osc, mod, vdd, gnd, cp1, cp2, vgg});
    m_Impl->Description.Elements.push_back(BbdClockDriverSpec{
        .Name = std::move(name),
        .Osc = osc,
        .Mod = mod,
        .Vdd = vdd,
        .Gnd = gnd,
        .Cp1 = cp1,
        .Cp2 = cp2,
        .Vgg = vgg,
        .Params = params,
    });
    return *this;
}

} // namespace Nodalys
