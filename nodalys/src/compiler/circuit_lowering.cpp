/**
 * @file    circuit_lowering.cpp
 * @brief   Lowers individual CircuitElementSpec variants into MNA devices inside CircuitCompiler.
 */

#include "compiler/circuit_compiler.h"

#include "compiler/macromodels/electromechanical_macromodels.h"
#include "compiler/macromodels/logic_macromodels.h"
#include "compiler/macromodels/opamp_macromodels.h"
#include "devices/passive/fuse_device.h"
#include "devices/passive/passive_devices.h"
#include "devices/passive/s_parameter_block_device.h"
#include "devices/passive/smooth_logic.h"
#include "devices/passive/switch_device.h"
#include "devices/passive/transmission_line_device.h"
#include "devices/sources/controlled_sources.h"
#include "devices/sources/laplace_device.h"
#include "devices/sources/rf_block_device.h"
#include "devices/sources/z_domain_device.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <format>
#include <memory>
#include <numeric>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Nodalys {

namespace {

/// Control branch of a current-controlled source until Compile() binds it to its source, or refuses the circuit.
constexpr int UNBOUND_CONTROL_BRANCH = -1;

bool IsFinitePositive(const double value) {
    return std::isfinite(value) && value > 0.0;
}

bool IsFiniteNonNegative(const double value) {
    return std::isfinite(value) && value >= 0.0;
}

/**
 * @brief   Checks the figures of a transmission line before it is built.
 * @param[in] p  Figures of the line.
 * @return  What is wrong, or nothing when the line can be simulated.
 */
std::optional<std::string> CheckTransmissionLine(const TransmissionLineParameters &p) {
    if (!IsFinitePositive(p.ImpedanceOhms)) {
        return "characteristic impedance Z0 must be positive";
    }
    if (!IsFinitePositive(p.DelaySeconds)) {
        return "propagation delay Td must be positive";
    }
    if (!IsFiniteNonNegative(p.DcResistanceOhms) || !IsFiniteNonNegative(p.SkinResistanceOhms)
        || !IsFiniteNonNegative(p.DcConductanceSiemens) || !IsFiniteNonNegative(p.LossTangent)) {
        return "transmission line loss parameters must be non-negative";
    }
    if (!IsFinitePositive(p.ReferenceFrequencyHz)) {
        return "reference frequency must be positive";
    }
    return std::nullopt;
}

/**
 * @brief   Tells whether every entry of a matrix is a finite number.
 */
bool IsFiniteMatrix(const std::vector<std::complex<double>> &matrix) {
    return std::ranges::all_of(matrix, [](const std::complex<double> value) {
        return std::isfinite(value.real()) && std::isfinite(value.imag());
    });
}

/**
 * @brief   Checks a table of scattering matrices against the ports of its block.
 * @return  What is wrong, or nothing when the block can be simulated.
 */
std::optional<std::string> CheckSParameterBlock(const SParameterBlockSpec &spec) {
    const std::size_t ports = spec.PortNodes.size();
    if (ports == 0) {
        return "an S-parameter block needs at least one port";
    }
    if (!IsFinitePositive(spec.Params.ReferenceOhms)) {
        return "the reference impedance must be positive";
    }
    if (spec.Params.Points.empty()) {
        return "the S-parameter table has no frequency point";
    }
    std::optional<double> previous_hz;
    for (const SParameterPoint &point : spec.Params.Points) {
        if (!IsFiniteNonNegative(point.FrequencyHz) || (previous_hz && point.FrequencyHz <= *previous_hz)) {
            return "the frequencies of the S-parameter table must be finite, non-negative and increasing";
        }
        if (point.Matrix.size() != ports * ports) {
            return std::format("each S-parameter matrix must hold {} entries for {} ports", ports * ports, ports);
        }
        if (!IsFiniteMatrix(point.Matrix)) {
            return "the S-parameter table holds a value that is not a finite number";
        }
        previous_hz = point.FrequencyHz;
    }
    return std::nullopt;
}

bool IsFiniteVector(const std::vector<double> &values) {
    return std::ranges::all_of(values, [](const double value) { return std::isfinite(value); });
}

void TrimTrailingZeros(std::vector<double> &coeffs, const std::size_t min_size = 0) {
    while (coeffs.size() > min_size && coeffs.back() == 0.0) {
        coeffs.pop_back();
    }
}

std::expected<LaplaceSourceParameters, std::string> NormalizeLaplaceParameters(LaplaceSourceParameters params) {
    if (!IsFiniteVector(params.Numerator) || !IsFiniteVector(params.Denominator)) {
        return std::unexpected("transfer function coefficients must be finite numbers");
    }
    TrimTrailingZeros(params.Denominator);
    if (params.Denominator.empty()) {
        return std::unexpected("transfer function denominator must have at least one non-zero coefficient");
    }
    TrimTrailingZeros(params.Numerator);
    if (params.Numerator.size() > params.Denominator.size()) {
        return std::unexpected(
            std::format("transfer function is improper (numerator degree {} exceeds denominator degree {})",
                        params.Numerator.size() - 1,
                        params.Denominator.size() - 1));
    }
    return params;
}

std::expected<ZDomainSourceParameters, std::string> NormalizeZDomainParameters(ZDomainSourceParameters params) {
    if (!IsFinitePositive(params.SampleRateHz)) {
        return std::unexpected("Z-domain sample rate must be finite and positive");
    }
    if (!IsFiniteVector(params.Numerator) || !IsFiniteVector(params.Denominator)) {
        return std::unexpected("Z-domain transfer function coefficients must be finite numbers");
    }
    if (params.Denominator.empty() || params.Denominator.front() == 0.0) {
        return std::unexpected("Z-domain denominator must be non-empty with a non-zero leading coefficient a0");
    }
    TrimTrailingZeros(params.Numerator);
    TrimTrailingZeros(params.Denominator, 1);
    return params;
}

/**
 * @brief   Checks the datasheet parameters of an RF IC block before building its device.
 * @param[in] p  Parameters of the RF block.
 * @return  What is wrong, or nothing when the block can be simulated.
 */
std::optional<std::string> CheckRfBlock(const RfBlockParameters &p) {
    if (!std::isfinite(p.GainDecibels) || !std::isfinite(std::pow(10.0, p.GainDecibels / 10.0))) {
        return "gain must be a finite number";
    }
    if (!IsFiniteNonNegative(p.NoiseFigureDecibels) || !std::isfinite(std::pow(10.0, p.NoiseFigureDecibels / 10.0))) {
        return "noise figure must be finite and non-negative";
    }
    if (!IsFinitePositive(p.InputImpedanceOhms)) {
        return "input impedance must be positive";
    }
    if (!IsFinitePositive(p.OutputImpedanceOhms)) {
        return "output impedance must be positive";
    }
    if (p.InputP1dBDbm && (!std::isfinite(*p.InputP1dBDbm) || !std::isfinite(std::pow(10.0, *p.InputP1dBDbm / 10.0)))) {
        return "input P1dB must be finite when set";
    }
    if (p.InputIip3Dbm && (!std::isfinite(*p.InputIip3Dbm) || !std::isfinite(std::pow(10.0, *p.InputIip3Dbm / 10.0)))) {
        return "input IIP3 must be finite when set";
    }
    if (p.LoPhaseNoiseDbcHz && !std::isfinite(*p.LoPhaseNoiseDbcHz)) {
        return "LO phase noise must be finite when set";
    }
    if (!IsFinitePositive(p.LoPhaseNoiseOffsetHz)) {
        return "LO phase noise offset frequency must be positive";
    }
    if (!IsFiniteNonNegative(p.SupplyCurrentAmps)) {
        return "supply current must be non-negative";
    }
    return std::nullopt;
}

} // namespace

void CircuitCompiler::Lower(BehavioralSpec &spec) {
    const int u_pos = MapNode(spec.Pos);
    const int u_neg = MapNode(spec.Neg);
    BehavioralSourceDevice *device = nullptr;
    if (spec.IsVoltage) {
        const int branch = AllocateBranch();
        device = static_cast<BehavioralSourceDevice *>(
            AddDevice(std::make_unique<BehavioralVoltageDevice>(spec.Name,
                                                                u_pos,
                                                                u_neg,
                                                                branch,
                                                                std::move(spec.Expr),
                                                                std::move(spec.Bindings))));
    } else {
        device = static_cast<BehavioralSourceDevice *>(
            AddDevice(std::make_unique<BehavioralCurrentDevice>(spec.Name,
                                                                u_pos,
                                                                u_neg,
                                                                std::move(spec.Expr),
                                                                std::move(spec.Bindings))));
    }
    RegisterElement(spec.Name, device);
    for (BehavioralCurrentInput &current : spec.CurrentInputs) {
        m_PendingCurrents.push_back({.Owner = std::move(current.Owner),
                                     .Device = device,
                                     .Input = current.Input,
                                     .Source = std::move(current.Source)});
    }
}

void CircuitCompiler::Lower(const BoyleOpAmpSpec &spec) {
    CompileBoyleOpAmp(*this, spec);
}

void CircuitCompiler::Lower(const CapacitorSpec &spec) {
    const int u1 = MapNode(spec.N1);
    const int u2 = MapNode(spec.N2);
    MarkDynamic(u1);
    MarkDynamic(u2);
    const bool has_ic = (spec.InitialVoltage != 0.0);
    if (has_ic) {
        m_Compiled.HasInitialConditions = true;
    }
    auto capacitor = std::make_unique<CapacitorDevice>(u1, u2, spec.Capacitance, spec.InitialVoltage, has_ic);
    m_Capacitors.push_back(capacitor.get());
    Device *dev = AddDevice(std::move(capacitor));
    RegisterElement(spec.Name, dev);
}

void CircuitCompiler::Lower(const CccsSpec &spec) {
    auto device = std::make_unique<CccsDevice>(MapNode(spec.Pos), MapNode(spec.Neg), UNBOUND_CONTROL_BRANCH, spec.Gain);
    CccsDevice *cccs = device.get();
    RegisterElement(spec.Name, AddDevice(std::move(device)));
    m_PendingControls.push_back({.Owner = spec.Name, .Source = spec.ControlSource, .Bind = [cccs](const int ctrl) {
                                     cccs->BindControlBranch(ctrl);
                                 }});
}

void CircuitCompiler::Lower(const CcvsSpec &spec) {
    const int branch = AllocateBranch();
    auto device = std::make_unique<CcvsDevice>(MapNode(spec.Pos),
                                               MapNode(spec.Neg),
                                               branch,
                                               UNBOUND_CONTROL_BRANCH,
                                               spec.Transresistance);
    CcvsDevice *ccvs = device.get();
    RegisterElement(spec.Name, AddDevice(std::move(device)));
    m_PendingControls.push_back({.Owner = spec.Name, .Source = spec.ControlSource, .Bind = [ccvs](const int ctrl) {
                                     ccvs->BindControlBranch(ctrl);
                                 }});
}

void CircuitCompiler::Lower(const DFlipFlopSpec &spec) {
    CompileDFlipFlop(*this, spec);
}

void CircuitCompiler::Lower(const DigitalDFlipFlopSpec &spec) {
    std::vector<int> inputs = {MapNode(spec.D), MapNode(spec.Clk)};
    inputs.push_back(spec.Set ? MapNode(*spec.Set) : -1);
    inputs.push_back(spec.Reset ? MapNode(*spec.Reset) : -1);
    m_DigitalElements.push_back({.Kind = DigitalElementKind::D_FLIP_FLOP,
                                 .GateType = LogicGateType::AND,
                                 .InputUnknowns = std::move(inputs),
                                 .OutputUnknowns = {MapNode(spec.Q), MapNode(spec.QBar)},
                                 .Params = spec.Params,
                                 .Name = spec.Name});
}

void CircuitCompiler::Lower(const DigitalGateSpec &spec) {
    std::vector<int> inputs;
    inputs.reserve(spec.Inputs.size());
    for (const NodeId node : spec.Inputs) {
        inputs.push_back(MapNode(node));
    }
    m_DigitalElements.push_back({.Kind = DigitalElementKind::GATE,
                                 .GateType = spec.Type,
                                 .InputUnknowns = std::move(inputs),
                                 .OutputUnknowns = {MapNode(spec.Out)},
                                 .Params = spec.Params,
                                 .Name = spec.Name});
}

void CircuitCompiler::Lower(const DigitalSRLatchSpec &spec) {
    m_DigitalElements.push_back({.Kind = DigitalElementKind::SR_LATCH,
                                 .GateType = LogicGateType::AND,
                                 .InputUnknowns = {MapNode(spec.Set), MapNode(spec.Reset)},
                                 .OutputUnknowns = {MapNode(spec.Q), MapNode(spec.QBar)},
                                 .Params = spec.Params,
                                 .Name = spec.Name});
}

void CircuitCompiler::Lower(const DigitalShiftRegister8Spec &spec) {
    std::vector<int> outputs;
    outputs.reserve(9);
    for (const NodeId q_node : spec.Pins.Q) {
        outputs.push_back(MapNode(q_node));
    }
    outputs.push_back(MapNode(spec.Pins.QhPrime));
    m_DigitalElements.push_back({.Kind = DigitalElementKind::SHIFT_REGISTER_8,
                                 .GateType = LogicGateType::AND,
                                 .ActiveLowEnable = spec.Params.ActiveLowEnable,
                                 .ActiveLowClear = spec.Params.ActiveLowClear,
                                 .InvertParallelOutputs = spec.Params.InvertParallelOutputs,
                                 .CascadeOutputResistance = spec.Params.CascadeOutputResistance,
                                 .InputUnknowns = {MapNode(spec.Pins.Ser),
                                                   MapNode(spec.Pins.SrClk),
                                                   MapNode(spec.Pins.RClk),
                                                   MapNode(spec.Pins.SrClr),
                                                   MapNode(spec.Pins.Oe)},
                                 .OutputUnknowns = std::move(outputs),
                                 .Params = spec.Params.Gate,
                                 .Name = spec.Name});
}

void CircuitCompiler::Lower(const DigitalTriStateSpec &spec) {
    m_DigitalElements.push_back({.Kind = DigitalElementKind::TRI_STATE_BUFFER,
                                 .GateType = LogicGateType::BUFFER,
                                 .ActiveLowEnable = spec.ActiveLowEnable,
                                 .InputUnknowns = {MapNode(spec.In), MapNode(spec.Enable)},
                                 .OutputUnknowns = {MapNode(spec.Out)},
                                 .Params = spec.Params,
                                 .Name = spec.Name});
}

void CircuitCompiler::Lower(const FuseSpec &spec) {
    Device *dev = AddDevice(std::make_unique<FuseDevice>(MapNode(spec.NodeA), MapNode(spec.NodeB), spec.Params));
    RegisterElement(spec.Name, dev);
}

void CircuitCompiler::Lower(const IdealOpAmpSpec &spec) {
    CompileIdealOpAmp(*this, spec);
}

void CircuitCompiler::Lower(IndependentSourceSpec &spec) {
    const int u_pos = MapNode(spec.Pos);
    const int u_neg = MapNode(spec.Neg);
    if (spec.IsVoltage) {
        const int branch = AllocateBranch();
        auto source = std::make_unique<VoltageSourceDevice>(u_pos,
                                                            u_neg,
                                                            branch,
                                                            spec.Spec.Dc,
                                                            std::move(spec.Spec.Waveform),
                                                            spec.Spec.AcMagnitude,
                                                            spec.Spec.Periodicity);
        InstallSource(spec.Name, std::move(source), std::move(spec.Spec));
        return;
    }
    auto source = std::make_unique<CurrentSourceDevice>(u_pos,
                                                        u_neg,
                                                        spec.Spec.Dc,
                                                        std::move(spec.Spec.Waveform),
                                                        spec.Spec.AcMagnitude,
                                                        spec.Spec.Periodicity);
    InstallSource(spec.Name, std::move(source), std::move(spec.Spec));
}

void CircuitCompiler::Lower(const InitialVoltageSpec &spec) {
    const int mapped = MapNode(spec.Node);
    if (mapped >= 0) {
        m_InitialNodeVoltages[mapped] = spec.Voltage;
    }
}

void CircuitCompiler::Lower(const LaplaceSourceSpec &spec) {
    const std::expected<LaplaceSourceParameters, std::string> normalized = NormalizeLaplaceParameters(spec.Params);
    if (!normalized) {
        m_Errors.push_back(std::format("{}: {}", spec.Name, normalized.error()));
        return;
    }
    const int out_pos = MapNode(spec.OutPos);
    const int out_neg = MapNode(spec.OutNeg);
    const int ctrl_pos = MapNode(spec.CtrlPos);
    const int ctrl_neg = MapNode(spec.CtrlNeg);
    const std::size_t order = normalized->Denominator.size() - 1;
    std::vector<int> state_unknowns;
    state_unknowns.reserve(order);
    if (order > 0) {
        MarkDynamic(out_pos);
        MarkDynamic(out_neg);
    }
    for (std::size_t k = 0; k < order; ++k) {
        const int state = AllocateBranch();
        MarkDynamic(state);
        state_unknowns.push_back(state);
    }
    const int output_branch = spec.IsVoltage ? AllocateBranch() : -1;
    Device *dev = AddDevice(std::make_unique<LaplaceSourceDevice>(out_pos,
                                                                  out_neg,
                                                                  ctrl_pos,
                                                                  ctrl_neg,
                                                                  output_branch,
                                                                  std::move(state_unknowns),
                                                                  spec.IsVoltage,
                                                                  *normalized));
    RegisterElement(spec.Name, dev);
}

void CircuitCompiler::Lower(const LogicGateSpec &spec) {
    std::vector<int> u_inputs;
    u_inputs.reserve(spec.Inputs.size());
    for (const NodeId in_id : spec.Inputs) {
        u_inputs.push_back(MapNode(in_id));
    }
    AddRawLogicGate(spec.Name, spec.Type, MapNode(spec.Out), std::move(u_inputs), spec.Params);
}

void CircuitCompiler::Lower(const NodesetSpec &spec) {
    const int mapped = MapNode(spec.Node);
    if (mapped >= 0) {
        m_NodesetVoltages[mapped] = spec.Voltage;
    }
}

void CircuitCompiler::Lower(const PotentiometerSpec &spec) {
    CompilePotentiometer(*this, spec);
}

void CircuitCompiler::Lower(const RelaySpec &spec) {
    CompileRelay(*this, spec);
}

void CircuitCompiler::Lower(const ResistorSpec &spec) {
    Device *dev = AddDevice(std::make_unique<ResistorDevice>(MapNode(spec.N1), MapNode(spec.N2), spec.Resistance));
    RegisterElement(spec.Name, dev);
    m_Compiled.NoiseGroups.push_back({spec.Name, {dev}});
}

void CircuitCompiler::Lower(const RfBlockSpec &spec) {
    if (const std::optional<std::string> problem = CheckRfBlock(spec.Params)) {
        m_Errors.push_back(std::format("{}: {}", spec.Name, *problem));
        return;
    }
    Device *dev = AddDevice(std::make_unique<RfBlockDevice>(MapNode(spec.InNode),
                                                            MapNode(spec.OutNode),
                                                            MapNode(spec.RefNode),
                                                            spec.Params));
    RegisterElementAlias(spec.Name, dev);
    AddCurrentReadout(spec.Name + ".IN", {{dev, 0}});
    AddCurrentReadout(spec.Name + ".OUT", {{dev, 1}});
    AddNoiseGroup(spec.Name, {dev});
}

void CircuitCompiler::Lower(const SParameterBlockSpec &spec) {
    if (const std::optional<std::string> problem = CheckSParameterBlock(spec)) {
        m_Errors.push_back(std::format("{}: {}", spec.Name, *problem));
        return;
    }
    std::vector<int> port_nodes;
    std::vector<int> branches;
    for (const NodeId node : spec.PortNodes) {
        port_nodes.push_back(MapNode(node));
        branches.push_back(AllocateBranch());
    }
    Device *dev = AddDevice(
        std::make_unique<SParameterBlockDevice>(std::move(port_nodes), MapNode(spec.Reference), branches, spec.Params));
    RegisterElementAlias(spec.Name, dev);
    for (std::size_t port = 0; port < branches.size(); ++port) {
        AddCurrentReadout(std::format("{}.P{}", spec.Name, port + 1), {{dev, static_cast<int>(port)}});
    }
    AddNoiseGroup(spec.Name, {dev});
}

void CircuitCompiler::Lower(const SwitchSpec &spec) {
    Device *dev = AddDevice(std::make_unique<SwitchDevice>(MapNode(spec.NodeA),
                                                           MapNode(spec.NodeB),
                                                           MapNode(spec.CtrlPos),
                                                           MapNode(spec.CtrlNeg),
                                                           spec.Params));
    RegisterElement(spec.Name, dev);
}

void CircuitCompiler::Lower(const TransformerSpec &spec) {
    CompileTransformer(*this, spec);
}

void CircuitCompiler::Lower(const TransmissionLineSpec &spec) {
    const TransmissionLineParameters &p = spec.Params;
    if (const std::optional<std::string> problem = CheckTransmissionLine(p)) {
        m_Errors.push_back(std::format("{}: {}", spec.Name, *problem));
        return;
    }
    const int up1 = MapNode(spec.Port1Pos);
    const int un1 = MapNode(spec.Port1Neg);
    const int up2 = MapNode(spec.Port2Pos);
    const int un2 = MapNode(spec.Port2Neg);
    MarkDynamic(up1);
    MarkDynamic(un1);
    MarkDynamic(up2);
    MarkDynamic(un2);
    const int b1 = AllocateBranch();
    const int b2 = AllocateBranch();
    Device *dev = AddDevice(std::make_unique<TransmissionLineDevice>(up1, un1, up2, un2, b1, b2, p));
    RegisterElementAlias(spec.Name, dev);
    AddCurrentReadout(spec.Name + ".P1", {{dev, 0}});
    AddCurrentReadout(spec.Name + ".P2", {{dev, 2}});
    if (p.IsLossy()) {
        AddNoiseGroup(spec.Name, {dev});
    }
}

void CircuitCompiler::Lower(const VccsSpec &spec) {
    Device *dev = AddDevice(std::make_unique<VccsDevice>(MapNode(spec.Pos),
                                                         MapNode(spec.Neg),
                                                         MapNode(spec.CtrlPos),
                                                         MapNode(spec.CtrlNeg),
                                                         spec.Transconductance));
    RegisterElement(spec.Name, dev);
}

void CircuitCompiler::Lower(const VcvsSpec &spec) {
    const int branch = AllocateBranch();
    Device *dev = AddDevice(std::make_unique<VcvsDevice>(MapNode(spec.Pos),
                                                         MapNode(spec.Neg),
                                                         MapNode(spec.CtrlPos),
                                                         MapNode(spec.CtrlNeg),
                                                         branch,
                                                         spec.Gain));
    RegisterElement(spec.Name, dev);
}

void CircuitCompiler::Lower(const ZDomainSourceSpec &spec) {
    const std::expected<ZDomainSourceParameters, std::string> normalized = NormalizeZDomainParameters(spec.Params);
    if (!normalized) {
        m_Errors.push_back(std::format("{}: {}", spec.Name, normalized.error()));
        return;
    }
    const double den_sum = std::accumulate(normalized->Denominator.begin(), normalized->Denominator.end(), 0.0);
    const bool needs_branch = spec.IsVoltage || std::fabs(den_sum) == 0.0;
    const int output_branch = needs_branch ? AllocateBranch() : -1;
    Device *dev = AddDevice(std::make_unique<ZDomainSourceDevice>(MapNode(spec.OutPos),
                                                                  MapNode(spec.OutNeg),
                                                                  MapNode(spec.CtrlPos),
                                                                  MapNode(spec.CtrlNeg),
                                                                  output_branch,
                                                                  spec.IsVoltage,
                                                                  *normalized));
    RegisterElement(spec.Name, dev);
}

} // namespace Nodalys
