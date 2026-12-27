/**
 * @file    circuit_description.h
 * @brief   Typed intermediate representation of a circuit collected by CircuitBuilder before MNA compilation.
 */

#ifndef NODALYS_COMPILER_CIRCUIT_DESCRIPTION_H
#define NODALYS_COMPILER_CIRCUIT_DESCRIPTION_H

#include "compiler/digital_specs.h"
#include "compiler/source_specs.h"
#include "devices/sources/behavioral_device.h"
#include "devices/thermal.h"
#include "nodalys/expression.h"
#include "nodalys/types.h"
#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace Nodalys {

/// Deferred current input reference inside a behavioral source expression (`i(Vx)`).
struct BehavioralCurrentInput {
    std::string Owner;
    std::size_t Input = 0;
    std::string Source;
};

/// Specification for a two-phase BBD clock driver (MN3101 / MN3102) device.
struct BbdClockDriverSpec {
    std::string Name;
    NodeId Osc = 0;
    NodeId Mod = 0;
    NodeId Vdd = 0;
    NodeId Gnd = 0;
    NodeId Cp1 = 0;
    NodeId Cp2 = 0;
    NodeId Vgg = 0;
    BbdClockDriverParameters Params;
};

/// Specification for a dual-output bucket-brigade delay line (BBD) device.
struct BbdSpec {
    std::string Name;
    NodeId In = 0;
    NodeId Ctrl = 0;
    NodeId Vdd = 0;
    NodeId Gnd = 0;
    NodeId Out1 = 0;
    NodeId Out2 = 0;
    BbdParameters Params;
};

/// Specification for a behavioral voltage or current source (`B` element).
struct BehavioralSpec {
    std::string Name;
    NodeId Pos = 0;
    NodeId Neg = 0;
    bool IsVoltage = true;
    Expression Expr;
    std::vector<BehavioralBinding> Bindings;
    std::vector<BehavioralCurrentInput> CurrentInputs;
};

/// Specification for an NPN or PNP bipolar junction transistor (`Q` element).
struct BjtSpec {
    std::string Name;
    NodeId Collector = 0;
    NodeId Base = 0;
    NodeId Emitter = 0;
    bool IsNpn = true;
    BjtParameters Params;
    double Area = 1.0;
};

/// Specification for a Boyle operational amplifier macromodel.
struct BoyleOpAmpSpec {
    std::string Name;
    NodeId Out = 0;
    NodeId InPos = 0;
    NodeId InNeg = 0;
    NodeId VccPos = 0;
    NodeId VccNeg = 0;
    BoyleOpAmpParameters Params;
};

/// Specification for a linear capacitor (`C` element).
struct CapacitorSpec {
    std::string Name;
    NodeId N1 = 0;
    NodeId N2 = 0;
    double Capacitance = 0.0;
    double InitialVoltage = 0.0;
};

/// Specification for a linear current-controlled current source (`F` element).
struct CccsSpec {
    std::string Name;
    NodeId Pos = 0;
    NodeId Neg = 0;
    std::string ControlSource;
    double Gain = 0.0;
};

/// Specification for a linear current-controlled voltage source (`H` element).
struct CcvsSpec {
    std::string Name;
    NodeId Pos = 0;
    NodeId Neg = 0;
    std::string ControlSource;
    double Transresistance = 0.0;
};

/// Specification for a single-section dual compander (NE570 / SA571 / V571) device.
struct CompanderSpec {
    std::string Name;
    NodeId In = 0;
    NodeId Crect = 0;
    NodeId Vdd = 0;
    NodeId Gnd = 0;
    NodeId Out = 0;
    NodeId Vref = 0;
    CompanderParameters Params;
};

/// Specification for an edge-triggered D flip-flop macromodel.
struct DFlipFlopSpec {
    std::string Name;
    NodeId Q = 0;
    NodeId QBar = 0;
    NodeId D = 0;
    NodeId Clk = 0;
    SmoothLogicParameters Params;
    std::optional<NodeId> Set;
    std::optional<NodeId> Reset;
};

/// Specification for a semiconductor diode (`D` element).
struct DiodeSpec {
    std::string Name;
    NodeId Anode = 0;
    NodeId Cathode = 0;
    DiodeParameters Params;
    double Area = 1.0;
};

/// Specification for an \f$I^2 t\f$ thermal fuse.
struct FuseSpec {
    std::string Name;
    NodeId NodeA = 0;
    NodeId NodeB = 0;
    FuseParameters Params;
};

/// Specification for a single-pole rail-clamped ideal operational amplifier macromodel.
struct IdealOpAmpSpec {
    std::string Name;
    NodeId Out = 0;
    NodeId InPos = 0;
    NodeId InNeg = 0;
    NodeId VccPos = 0;
    NodeId VccNeg = 0;
    double BandwidthHz = 0.0;
};

/// Specification for an independent voltage or current source (`V` or `I` element).
struct IndependentSourceSpec {
    std::string Name;
    NodeId Pos = 0;
    NodeId Neg = 0;
    bool IsVoltage = true;
    SourceSpec Spec;
};

/// Specification for a linear inductor (`L` element).
struct InductorSpec {
    std::string Name;
    NodeId N1 = 0;
    NodeId N2 = 0;
    double Inductance = 0.0;
    double InitialCurrent = 0.0;
};

/// Specification for a `.ic` initial node voltage directive.
struct InitialVoltageSpec {
    NodeId Node = 0;
    double Voltage = 0.0;
};

/// Specification for an NJF or PJF JFET (`J` element).
struct JfetSpec {
    std::string Name;
    NodeId Drain = 0;
    NodeId Gate = 0;
    NodeId Source = 0;
    bool IsPjf = false;
    JfetParameters Params;
    double Area = 1.0;
};

/// Specification for a continuous-time Laplace transfer-function source (`E`/`G` `LAPLACE`).
struct LaplaceSourceSpec {
    std::string Name;
    NodeId OutPos = 0;
    NodeId OutNeg = 0;
    NodeId CtrlPos = 0;
    NodeId CtrlNeg = 0;
    bool IsVoltage = true;
    LaplaceSourceParameters Params;
};

/// Specification for a smooth continuous-time logic gate (`U` element).
struct LogicGateSpec {
    std::string Name;
    LogicGateType Type = LogicGateType::AND;
    NodeId Out = 0;
    std::vector<NodeId> Inputs;
    SmoothLogicParameters Params;
};

/// Specification for an NMF or PMF MESFET (`Z` element).
struct MesfetSpec {
    std::string Name;
    NodeId Drain = 0;
    NodeId Gate = 0;
    NodeId Source = 0;
    bool IsPmf = false;
    MesfetParameters Params;
    double Area = 1.0;
};

/// Specification for an NMOS or PMOS field-effect transistor (`M` element).
struct MosfetSpec {
    std::string Name;
    NodeId Drain = 0;
    NodeId Gate = 0;
    NodeId Source = 0;
    bool IsNmos = true;
    MosfetParameters Params;
};

/// Specification for magnetic coupling between two or more inductors (`K` element).
struct MutualInductanceSpec {
    std::string Name;
    std::vector<std::string> Inductors;
    double CouplingK = 0.0;
};

/// Specification for a `.nodeset` DC operating-point hint directive.
struct NodesetSpec {
    NodeId Node = 0;
    double Voltage = 0.0;
};

/// Specification for a four-terminal Norman Koren vacuum tube pentode / beam tetrode.
struct PentodeSpec {
    std::string Name;
    NodeId Plate = 0;
    NodeId ControlGrid = 0;
    NodeId ScreenGrid = 0;
    NodeId Cathode = 0;
    PentodeParameters Params;
};

/// Specification for a three-terminal potentiometer macromodel.
struct PotentiometerSpec {
    std::string Name;
    NodeId TerminalA = 0;
    NodeId Wiper = 0;
    NodeId TerminalB = 0;
    double TotalResistance = 0.0;
    double WiperFraction = 0.5;
};

/// Specification for an electromechanical relay macromodel.
struct RelaySpec {
    std::string Name;
    NodeId CoilPos = 0;
    NodeId CoilNeg = 0;
    NodeId ContactA = 0;
    NodeId ContactB = 0;
    double CoilResistance = 0.0;
    double CoilInductance = 0.0;
    SwitchParameters ContactParams;
};

/// Specification for an IGBT, with its capacitances and its optional co-packaged diode.
struct IgbtSpec {
    std::string Name;
    NodeId Collector = 0;
    NodeId Gate = 0;
    NodeId Emitter = 0;
    IgbtParameters Params;
};

/// Specification for a linear resistor (`R` element).
struct ResistorSpec {
    std::string Name;
    NodeId N1 = 0;
    NodeId N2 = 0;
    double Resistance = 0.0;
};

/// Specification for a behavioral unilateral two-port RF IC block.
struct RfBlockSpec {
    std::string Name;
    NodeId InNode = 0;
    NodeId OutNode = 0;
    NodeId RefNode = 0;
    RfBlockParameters Params;
};

/// Specification for a linear N-port given by a table of scattering matrices, every port referred to one node.
struct SParameterBlockSpec {
    std::string Name;
    std::vector<NodeId> PortNodes; ///< Positive terminal of each port, in port order.
    NodeId Reference = 0;          ///< Negative terminal shared by every port.
    SParameterBlockParameters Params;
};

/// Specification for a voltage-controlled hysteretic switch (`S` element).
struct SwitchSpec {
    std::string Name;
    NodeId NodeA = 0;
    NodeId NodeB = 0;
    NodeId CtrlPos = 0;
    NodeId CtrlNeg = 0;
    SwitchParameters Params;
};

/// Specification for a latching thyristor (SCR), TRIAC or DIAC.
struct ThyristorSpec {
    std::string Name;
    NodeId Anode = 0;
    NodeId Cathode = 0;
    NodeId Gate = 0;
    ThyristorParameters Params;
    /// False for a DIAC, whose gate is its MT1 and which reports one current, as a two-terminal part does.
    bool HasGate = true;
};

/// Specification for a two-winding magnetically coupled transformer macromodel.
struct TransformerSpec {
    std::string Name;
    NodeId Primary1 = 0;
    NodeId Primary2 = 0;
    NodeId Secondary1 = 0;
    NodeId Secondary2 = 0;
    double PrimaryInductance = 1.0;
    double SecondaryInductance = 1.0;
    double CouplingK = 0.999;
    double WindingResistance = 0.1;
};

/// Specification for a uniform two-port TEM transmission line (`T` element).
struct TransmissionLineSpec {
    std::string Name;
    NodeId Port1Pos = 0;
    NodeId Port1Neg = 0;
    NodeId Port2Pos = 0;
    NodeId Port2Neg = 0;
    TransmissionLineParameters Params;
};

/// Specification for a three-terminal Norman Koren vacuum tube triode.
struct TriodeSpec {
    std::string Name;
    NodeId Plate = 0;
    NodeId Grid = 0;
    NodeId Cathode = 0;
    TriodeParameters Params;
};

/// Specification for a linear voltage-controlled current source (`G` element).
struct VccsSpec {
    std::string Name;
    NodeId Pos = 0;
    NodeId Neg = 0;
    NodeId CtrlPos = 0;
    NodeId CtrlNeg = 0;
    double Transconductance = 0.0;
};

/// Specification for a linear voltage-controlled voltage source (`E` element).
struct VcvsSpec {
    std::string Name;
    NodeId Pos = 0;
    NodeId Neg = 0;
    NodeId CtrlPos = 0;
    NodeId CtrlNeg = 0;
    double Gain = 0.0;
};

/// Specification for an N-channel or P-channel power VDMOS transistor.
struct VdmosSpec {
    std::string Name;
    NodeId Drain = 0;
    NodeId Gate = 0;
    NodeId Source = 0;
    bool IsPChannel = false;
    VdmosParameters Params;
};

/// Specification for a discrete-time Z-domain transfer-function source (`E`/`G` `ZDOMAIN`).
struct ZDomainSourceSpec {
    std::string Name;
    NodeId OutPos = 0;
    NodeId OutNeg = 0;
    NodeId CtrlPos = 0;
    NodeId CtrlNeg = 0;
    bool IsVoltage = true;
    ZDomainSourceParameters Params;
};

/**
 * @struct  CircuitDescription
 * @brief   Passive description of a circuit collected before MNA unknown allocation and branch binding.
 */
struct CircuitDescription {
    /// Ordered union of every primitive element, macromodel, and node directive collected by CircuitBuilder.
    using ElementSpec = std::variant<BbdClockDriverSpec,
                                     BbdSpec,
                                     BehavioralSpec,
                                     BjtSpec,
                                     BoyleOpAmpSpec,
                                     CapacitorSpec,
                                     CccsSpec,
                                     CcvsSpec,
                                     CompanderSpec,
                                     DFlipFlopSpec,
                                     DigitalDFlipFlopSpec,
                                     DigitalGateSpec,
                                     DigitalSRLatchSpec,
                                     DigitalShiftRegister8Spec,
                                     DigitalTriStateSpec,
                                     DiodeSpec,
                                     FuseSpec,
                                     IdealOpAmpSpec,
                                     IgbtSpec,
                                     IndependentSourceSpec,
                                     InductorSpec,
                                     InitialVoltageSpec,
                                     JfetSpec,
                                     LaplaceSourceSpec,
                                     LogicGateSpec,
                                     MesfetSpec,
                                     MosfetSpec,
                                     MutualInductanceSpec,
                                     NodesetSpec,
                                     PentodeSpec,
                                     PotentiometerSpec,
                                     RelaySpec,
                                     ResistorSpec,
                                     RfBlockSpec,
                                     SParameterBlockSpec,
                                     SwitchSpec,
                                     ThyristorSpec,
                                     TransformerSpec,
                                     TransmissionLineSpec,
                                     TriodeSpec,
                                     VccsSpec,
                                     VcvsSpec,
                                     VdmosSpec,
                                     ZDomainSourceSpec>;

    int CircuitNodeCount = 0;
    int MaxNode = 0;
    ThermalConditions Thermal;
    std::vector<CircuitPort> Ports;
    std::vector<ElementSpec> Elements;
    std::vector<std::string> Errors;
    bool HasInitialConditions = false;

    /**
     * @brief   Sets the minimum top-level circuit node count (clamped to at least 1 for ground).
     * @param[in] count  Total top-level node count including ground.
     */
    void SetCircuitNodeCount(int count) {
        CircuitNodeCount = std::max(count, 1);
        MaxNode = std::max(MaxNode, CircuitNodeCount - 1);
    }

    /**
     * @brief   Updates `MaxNode` to include `node`.
     * @param[in] node  Circuit node identifier to record.
     */
    void TrackNode(NodeId node) {
        if (node > MaxNode) {
            MaxNode = node;
        }
    }

    /**
     * @brief   Updates `MaxNode` to include every node in `nodes`.
     * @param[in] nodes  Circuit node identifiers to record.
     */
    void TrackNodes(std::initializer_list<NodeId> nodes) {
        for (const NodeId node : nodes) {
            TrackNode(node);
        }
    }
};

/// Alias for CircuitDescription::ElementSpec.
using CircuitElementSpec = CircuitDescription::ElementSpec;

} // namespace Nodalys

#endif // NODALYS_COMPILER_CIRCUIT_DESCRIPTION_H
