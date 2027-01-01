/**
 * @file    electromechanical_macromodels.cpp
 * @brief   Composite electromechanical and passive macromodels (relay, transformer, potentiometer).
 */

#include "compiler/macromodels/electromechanical_macromodels.h"

#include "compiler/circuit_compiler.h"
#include "devices/passive/mutual_inductor_device.h"
#include "devices/passive/passive_devices.h"
#include "devices/passive/switch_device.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <memory>

namespace Nodalys {

namespace {

constexpr double MIN_POTENTIOMETER_WIPER = 1e-6;

} // namespace

/**
 * @brief   Compiles a potentiometer macromodel as two series resistors meeting at the wiper node.
 * @param[in,out] compiler  Circuit compiler receiving the generated devices and readouts.
 * @param[in]     spec      Potentiometer terminals, total resistance, and wiper position.
 */
void CompilePotentiometer(CircuitCompiler &compiler, const PotentiometerSpec &spec) {
    const auto [first, second] = GetPotentiometerResistors(spec);
    Device *dev1 = compiler.AddDevice(
        std::make_unique<ResistorDevice>(compiler.MapNode(first.N1), compiler.MapNode(first.N2), first.Resistance));
    Device *dev2 = compiler.AddDevice(
        std::make_unique<ResistorDevice>(compiler.MapNode(second.N1), compiler.MapNode(second.N2), second.Resistance));
    compiler.RegisterElementAlias(spec.Name + "-R1", dev1);
    compiler.RegisterElementAlias(spec.Name + "-R2", dev2);
    compiler.RegisterElementAlias(first.Name, dev1);
    compiler.RegisterElementAlias(second.Name, dev2);
    compiler.AddCurrentReadout(spec.Name + ".A", {{dev1, 0}});
    compiler.AddCurrentReadout(spec.Name + ".W", {{dev1, 1}, {dev2, 0}});
    compiler.AddCurrentReadout(spec.Name + ".B", {{dev2, 1}});
    compiler.AddNoiseGroup(spec.Name, {dev1, dev2});
}

/**
 * @brief   Compiles a relay macromodel as an RL coil driving a voltage-controlled contact switch.
 * @param[in,out] compiler  Circuit compiler receiving the generated devices and readouts.
 * @param[in]     spec      Relay coil and contact specification.
 */
void CompileRelay(CircuitCompiler &compiler, const RelaySpec &spec) {
    const int u_cp = compiler.MapNode(spec.CoilPos);
    const int u_cn = compiler.MapNode(spec.CoilNeg);
    const int mid = compiler.AllocateInternalNode();
    Device *coil_res = compiler.AddDevice(std::make_unique<ResistorDevice>(u_cp, mid, spec.CoilResistance));
    const int branch = compiler.AllocateInductorBranch();
    compiler.AddDevice(std::make_unique<InductorDevice>(mid, u_cn, branch, spec.CoilInductance, 0.0, false));
    const int u_ca = compiler.MapNode(spec.ContactA);
    const int u_cb = compiler.MapNode(spec.ContactB);
    Device *sw = compiler.AddDevice(std::make_unique<SwitchDevice>(u_ca, u_cb, u_cp, mid, spec.ContactParams));
    compiler.RegisterElementAlias(spec.Name, sw);
    compiler.AddCurrentReadout(spec.Name + ".S", {{sw, 0}});
    compiler.AddCurrentReadout(spec.Name + ".C", {{coil_res, 0}});
}

/**
 * @brief   Compiles a transformer macromodel as two winding resistors feeding a coupled-inductor pair.
 * @param[in,out] compiler  Circuit compiler receiving the generated devices and readouts.
 * @param[in]     spec      Transformer windings, inductances, coupling coefficient, and winding resistance.
 */
void CompileTransformer(CircuitCompiler &compiler, const TransformerSpec &spec) {
    const int up1 = compiler.MapNode(spec.Primary1);
    const int up2 = compiler.MapNode(spec.Primary2);
    const int us1 = compiler.MapNode(spec.Secondary1);
    const int us2 = compiler.MapNode(spec.Secondary2);
    const int pri_mid = compiler.AllocateInternalNode();
    const int sec_mid = compiler.AllocateInternalNode();
    Device *primary = compiler.AddDevice(std::make_unique<ResistorDevice>(up1, pri_mid, spec.WindingResistance));
    Device *secondary = compiler.AddDevice(std::make_unique<ResistorDevice>(us1, sec_mid, spec.WindingResistance));
    const int b1 = compiler.AllocateInductorBranch();
    const int b2 = compiler.AllocateInductorBranch();
    const double mutual = spec.CouplingK * std::sqrt(spec.PrimaryInductance * spec.SecondaryInductance);
    std::vector<MutualWinding> windings = {
        {.NodeA = pri_mid, .NodeB = up2, .Branch = b1},
        {.NodeA = sec_mid, .NodeB = us2, .Branch = b2},
    };
    std::vector<double> inductance_matrix = {
        spec.PrimaryInductance,
        mutual,
        mutual,
        spec.SecondaryInductance,
    };
    compiler.AddDevice(std::make_unique<MutualInductorDevice>(std::move(windings), std::move(inductance_matrix)));
    compiler.AddCurrentReadout(spec.Name + ".P", {{primary, 0}});
    compiler.AddCurrentReadout(spec.Name + ".S", {{secondary, 0}});
}

/**
 * @brief   Calculates the two resistor tracks and the names used by live changes.
 * @param[in] spec  Potentiometer terminals, total resistance, and wiper position.
 * @return  The branches from A to the wiper and from the wiper to B.
 */
std::array<ResistorSpec, 2> GetPotentiometerResistors(const PotentiometerSpec &spec) {
    const double fraction = std::clamp(spec.WiperFraction, MIN_POTENTIOMETER_WIPER, 1.0 - MIN_POTENTIOMETER_WIPER);
    return {ResistorSpec{.Name = std::format("R-{}a", spec.Name),
                         .N1 = spec.TerminalA,
                         .N2 = spec.Wiper,
                         .Resistance = spec.TotalResistance * fraction},
            ResistorSpec{.Name = std::format("R-{}b", spec.Name),
                         .N1 = spec.Wiper,
                         .N2 = spec.TerminalB,
                         .Resistance = spec.TotalResistance * (1.0 - fraction)}};
}

} // namespace Nodalys
