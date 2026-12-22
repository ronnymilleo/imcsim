/**
 * @file    nodalys_results.cpp
 * @brief   Conversions from Nodalys engine analysis outputs to imcsim Core simulation results.
 */

#include "backends/nodalys/nodalys_results.h"

#include "backends/nodalys/changeover_currents.h"
#include "simulation/ac_sensitivity.h"
#include "simulation/pole_zero.h"
#include "simulation/ratings.h"
#include <algorithm>
#include <cctype>
#include <format>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace Core {

namespace {

/**
 * @brief   Keeps the rows of the nodes of the circuit and drops the rest.
 * @details Nodalys also reports the nodes it adds, one for each probe that carries a current a source reads and one
 *          for each node inside a block. ngspice gives the nodes of the circuit only, and what reads a result by node
 *          number, such as the table of the operating point, must not meet nodes that are not in the schematic.
 */
template <typename Row>
void KeepCircuitNodes(std::vector<Row> &rows, const int node_count) {
    if (rows.size() > static_cast<std::size_t>(node_count)) {
        rows.resize(static_cast<std::size_t>(node_count));
    }
}

std::vector<ComponentTrace> ToTraces(std::vector<Nodalys::ComponentTrace> traces) {
    std::vector<ComponentTrace> converted;
    converted.reserve(traces.size());
    for (Nodalys::ComponentTrace &trace : traces) {
        converted.push_back({std::move(trace.Name), std::move(trace.Values)});
    }
    return converted;
}

/**
 * @brief   Says why a transfer function has no pole or zero to show.
 * @param[in] settings         Output node and input source of the run.
 * @param[in] cancelled_pairs  Poles that a zero at the same place left out.
 * @return  The text of the error, which tells the user what to look at in the circuit.
 */
std::string DescribeConstantTransfer(const PoleZeroSettings &settings, const int cancelled_pairs) {
    std::string text = std::format("The transfer from {} to node {} has no poles or zeros: it is a constant gain at "
                                   "every frequency. Either no capacitor or inductor lies between them, or the output "
                                   "is the node the source holds",
                                   settings.InputSource,
                                   settings.OutputNode);
    if (cancelled_pairs > 0) {
        text += std::format(", or what does lie between them cancels out ({} pole-zero {} at the same place)",
                            cancelled_pairs,
                            cancelled_pairs == 1 ? "pair" : "pairs");
    }
    return text;
}

std::vector<std::optional<TwoPortNoise>>
ToTwoPortNoise(const std::vector<std::optional<Nodalys::TwoPortNoise>> &parameters) {
    std::vector<std::optional<TwoPortNoise>> converted;
    converted.reserve(parameters.size());
    for (const std::optional<Nodalys::TwoPortNoise> &point : parameters) {
        if (!point) {
            converted.emplace_back();
            continue;
        }
        converted.push_back(TwoPortNoise{.NoiseFigureDecibels = point->NoiseFigureDecibels,
                                         .MinimumNoiseFigureDecibels = point->MinimumNoiseFigureDecibels,
                                         .NoiseResistanceOhms = point->NoiseResistanceOhms,
                                         .OptimumReflection = point->OptimumReflection});
    }
    return converted;
}

bool EqualsIgnoreCase(const std::string_view left, const std::string_view right) {
    return std::ranges::equal(left, right, [](const unsigned char a, const unsigned char b) {
        return std::tolower(a) == std::tolower(b);
    });
}

void AddUniqueName(std::vector<std::string> &names, const std::string &name) {
    if (!name.empty() && !std::ranges::contains(names, name)) {
        names.push_back(name);
    }
}

std::string JoinNames(const std::vector<std::string> &names) {
    std::string joined;
    for (std::size_t index = 0; index < names.size(); ++index) {
        if (index > 0) {
            joined += ", ";
        }
        joined += names[index];
    }
    return joined;
}

std::vector<std::string> FindComponentsOnNode(const Circuit &circuit, const int node) {
    std::vector<std::string> names;
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        if (GetFamily(entry.Part->GetType()) == ComponentFamily::MARKER) {
            continue;
        }
        if (std::ranges::contains(entry.Nodes, node)) {
            AddUniqueName(names, entry.Part->GetName());
        }
    }
    return names;
}

std::string FindCanonicalComponentName(const Circuit &circuit, const std::string_view element) {
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        const std::string &name = entry.Part->GetName();
        if (!name.empty() && EqualsIgnoreCase(name, element)) {
            return name;
        }
    }
    return std::string(element);
}

} // namespace

/**
 * @brief   Converts a Nodalys operating point result to an imcsim OperatingPoint and attaches rating warnings.
 * @param[in] circuit  Circuit that was simulated.
 * @param[in] result   Raw Nodalys operating point output.
 * @return  Converted OperatingPoint result.
 */
OperatingPoint ToOperatingPoint(const Circuit &circuit, Nodalys::OperatingPointResult result) {
    KeepCircuitNodes(result.NodeVoltages, circuit.GetNodeCount());
    OperatingPoint point{.NodeVoltages = std::move(result.NodeVoltages),
                         .Currents = {},
                         .Warnings = std::move(result.Warnings)};
    for (Nodalys::ComponentCurrent &current : result.Currents) {
        point.Currents.push_back({std::move(current.Name), current.Current});
    }
    for (const Nodalys::NewtonIteration &iteration : result.NewtonTrace) {
        point.NewtonTrace.push_back({.Iteration = iteration.Iteration,
                                     .Residual = iteration.Residual,
                                     .StepDelta = iteration.StepDelta,
                                     .IsLimited = iteration.IsLimited});
    }
    AddChangeoverCurrents(circuit, point.Currents);
    AddRatingWarnings(circuit, point);
    return point;
}

/**
 * @brief   Converts a Nodalys transient chunk or result to an imcsim Transient trimmed to top-level circuit nodes.
 * @param[in] result      Raw Nodalys transient output.
 * @param[in] node_count  Number of top-level circuit nodes.
 * @return  Converted Transient result.
 */
Transient ToTransient(Nodalys::TransientResult result, const int node_count) {
    KeepCircuitNodes(result.NodeVoltages, node_count);
    return {.Times = std::move(result.Times),
            .NodeVoltages = std::move(result.NodeVoltages),
            .Currents = ToTraces(std::move(result.Currents)),
            .Warnings = std::move(result.Warnings),
            .IsComplete = result.IsComplete};
}

/**
 * @brief   Converts a completed Nodalys transient result and attaches initial-condition and rating warnings.
 * @param[in] circuit                 Circuit that was simulated.
 * @param[in] result                  Raw Nodalys transient output.
 * @param[in] has_initial_conditions  Whether the run started from `.ic` (`uic`).
 * @return  Converted Transient result with warnings.
 */
Transient
ToFinishedTransient(const Circuit &circuit, Nodalys::TransientResult result, const bool has_initial_conditions) {
    Transient transient = ToTransient(std::move(result), circuit.GetNodeCount());
    if (has_initial_conditions) {
        transient.Warnings.emplace_back(
            "The transient starts from the initial conditions (uic): the parts that have one start from it "
            "and the other capacitors and inductors from zero, since the operating point is not computed "
            "first");
    }
    AddChangeoverCurrents(circuit, transient.Currents);
    AddRatingWarnings(circuit, transient);
    return transient;
}

/**
 * @brief   Converts a Nodalys DC sweep result to an imcsim DCSweep trimmed to top-level circuit nodes.
 * @param[in] result      Raw Nodalys DC sweep output.
 * @param[in] node_count  Number of top-level circuit nodes.
 * @return  Converted DCSweep result.
 */
DCSweep ToDCSweep(Nodalys::DcSweepResult result, const int node_count) {
    DCSweep sweep{.SweptSource = std::move(result.SweptSource),
                  .SweptUnit = std::move(result.SweptUnit),
                  .SweptValues = std::move(result.SweptValues),
                  .SteppedSource = std::move(result.SteppedSource),
                  .SteppedUnit = std::move(result.SteppedUnit),
                  .Curves = {},
                  .IsComplete = result.IsComplete};
    for (Nodalys::DcSweepCurve &curve : result.Curves) {
        KeepCircuitNodes(curve.NodeVoltages, node_count);
        sweep.Curves.push_back({.StepValue = curve.StepValue,
                                .NodeVoltages = std::move(curve.NodeVoltages),
                                .Currents = ToTraces(std::move(curve.Currents))});
    }
    return sweep;
}

/**
 * @brief   Converts a Nodalys DC sweep result and synthesizes SPDT/DPDT `COM` current traces.
 * @param[in] circuit  Circuit that was simulated.
 * @param[in] result   Raw Nodalys DC sweep output.
 * @return  Converted DCSweep result with synthesized changeover switch currents.
 */
DCSweep ToDCSweep(const Circuit &circuit, Nodalys::DcSweepResult result) {
    DCSweep sweep = ToDCSweep(std::move(result), circuit.GetNodeCount());
    for (DCSweepCurve &curve : sweep.Curves) {
        AddChangeoverCurrents(circuit, curve.Currents);
    }
    return sweep;
}

/**
 * @brief   Converts a Nodalys AC sweep result to an imcsim ACSweep trimmed to top-level circuit nodes.
 * @param[in] result      Raw Nodalys AC sweep output.
 * @param[in] node_count  Number of top-level circuit nodes.
 * @return  Converted ACSweep result.
 */
ACSweep ToACSweep(Nodalys::AcSweepResult result, const int node_count) {
    KeepCircuitNodes(result.NodeMagnitudesDecibels, node_count);
    KeepCircuitNodes(result.NodePhasesDegrees, node_count);
    return ACSweep{.Frequencies = std::move(result.Frequencies),
                   .NodeMagnitudesDecibels = std::move(result.NodeMagnitudesDecibels),
                   .NodePhasesDegrees = std::move(result.NodePhasesDegrees),
                   .CurrentMagnitudesDecibels = ToTraces(std::move(result.CurrentMagnitudesDecibels)),
                   .CurrentPhasesDegrees = ToTraces(std::move(result.CurrentPhasesDegrees)),
                   .IsComplete = result.IsComplete};
}

/**
 * @brief   Converts a Nodalys AC sweep result and synthesizes SPDT/DPDT `COM` current magnitude and phase traces.
 * @param[in] circuit  Circuit that was simulated.
 * @param[in] result   Raw Nodalys AC sweep output.
 * @return  Converted ACSweep result with synthesized changeover switch currents.
 */
ACSweep ToACSweep(const Circuit &circuit, Nodalys::AcSweepResult result) {
    ACSweep sweep = ToACSweep(std::move(result), circuit.GetNodeCount());
    AddChangeoverAcCurrents(circuit, sweep.CurrentMagnitudesDecibels, sweep.CurrentPhasesDegrees);
    return sweep;
}

/**
 * @brief   Converts a Nodalys noise analysis result to an imcsim Noise result.
 * @param[in] result  Raw Nodalys noise output.
 * @return  Converted Noise result.
 */
Noise ToNoise(Nodalys::NoiseResult result) {
    Noise noise{.OutputNode = result.OutputNode,
                .InputSource = std::move(result.InputSource),
                .InputUnit = std::move(result.InputUnit),
                .Frequencies = std::move(result.Frequencies),
                .OutputDensities = std::move(result.OutputDensities),
                .InputDensities = std::move(result.InputDensities),
                .OutputTotal = result.OutputTotal,
                .InputTotal = result.InputTotal,
                .Contributions = {}};
    for (Nodalys::NoiseContribution &contribution : result.Contributions) {
        noise.Contributions.push_back(
            {std::move(contribution.Name), std::move(contribution.OutputDensities), contribution.OutputTotal});
    }
    return noise;
}

/**
 * @brief   Converts a Nodalys DC transfer function result to an imcsim TransferFunction result.
 * @param[in] result  Raw Nodalys transfer function output.
 * @return  Converted TransferFunction result.
 */
TransferFunction ToTransferFunction(Nodalys::TransferFunctionResult result) {
    // A gain in V/A comes from a current source
    return TransferFunction{.OutputNode = result.OutputPositiveNode,
                            .InputSource = std::move(result.InputSource),
                            .InputUnit = result.GainUnit == "V/A" ? "A" : "V",
                            .Gain = result.Gain,
                            .InputImpedance = result.InputImpedance,
                            .OutputImpedance = result.OutputImpedance};
}

/**
 * @brief   Converts a Nodalys AC sensitivity result to an imcsim ACSensitivity result grouped by schematic part.
 * @param[in] circuit   Circuit that was simulated.
 * @param[in] settings  AC sensitivity settings.
 * @param[in] result    Raw Nodalys AC sensitivity output.
 * @return  Converted ACSensitivity result.
 */
ACSensitivity
ToACSensitivity(const Circuit &circuit, const ACSensitivitySettings &settings, Nodalys::AcSensitivityResult result) {
    ACElementFiguresByName elements;
    for (Nodalys::AcElementSensitivity &element : result.Elements) {
        elements[element.Name] = {.Value = element.Value,
                                  .MagnitudeDecibelsPerPercent = std::move(element.MagnitudeDecibelsPerPercent),
                                  .PhaseDegreesPerPercent = std::move(element.PhaseDegreesPerPercent)};
    }
    ACSensitivity header{.OutputNode = settings.OutputNode,
                         .InputSource = settings.InputSource,
                         .Frequencies = std::move(result.Frequencies),
                         .Output = std::move(result.Output),
                         .Parts = {},
                         .Warnings = std::move(result.Warnings)};
    return BuildACSensitivity(circuit, std::move(header), elements);
}

/**
 * @brief   Converts a Nodalys pole-zero result to an imcsim PoleZero result, or an error if the transfer is constant.
 * @param[in] circuit   Circuit that was simulated.
 * @param[in] settings  Pole-zero settings.
 * @param[in] result    Raw Nodalys pole-zero output.
 * @return  Converted PoleZero result, or a diagnostic error message when no poles or zeros remain.
 */
std::expected<PoleZero, std::string>
ToPoleZero(const Circuit &circuit, const PoleZeroSettings &settings, const Nodalys::PoleZeroResult &result) {
    PoleZero poles_and_zeros = BuildPoleZero(circuit, settings, result.Poles, result.Zeros);
    if (poles_and_zeros.Roots.empty()) {
        return std::unexpected(DescribeConstantTransfer(settings, poles_and_zeros.CancelledPairs));
    }
    poles_and_zeros.Warnings = result.Warnings;
    return poles_and_zeros;
}

/**
 * @brief   Converts a Nodalys S-parameter result to an imcsim SParameters result.
 * @param[in] result  Raw Nodalys S-parameter output.
 * @return  Converted SParameters result.
 */
SParameters ToSParameters(Nodalys::SParameterResult result) {
    return SParameters{.Frequencies = std::move(result.Frequencies),
                       .ReferenceOhms = std::move(result.ReferenceOhms),
                       .Values = std::move(result.Values),
                       .ImpedanceMatrices = std::move(result.ImpedanceMatrices),
                       .AdmittanceMatrices = std::move(result.AdmittanceMatrices),
                       .NoiseParameters = ToTwoPortNoise(result.NoiseParameters),
                       .Warnings = std::move(result.Warnings)};
}

/**
 * @brief   Converts a Nodalys Harmonic Balance result to an imcsim HarmonicBalance trimmed to top-level circuit nodes.
 * @param[in] settings    Harmonic Balance settings.
 * @param[in] result      Raw Nodalys Harmonic Balance output.
 * @param[in] node_count  Number of top-level circuit nodes.
 * @return  Converted HarmonicBalance result.
 */
HarmonicBalance ToHarmonicBalance(const HarmonicBalanceSettings &settings,
                                  Nodalys::HarmonicBalanceResult result,
                                  const int node_count) {
    KeepCircuitNodes(result.NodePhasors, node_count);
    KeepCircuitNodes(result.NodeWaveforms, node_count);
    HarmonicBalance balance{.FundamentalFrequency = settings.FundamentalFrequency,
                            .SecondToneFrequency = settings.SecondTone.IsEnabled
                                                     ? std::optional<double>(settings.SecondTone.Frequency)
                                                     : std::nullopt,
                            .Frequencies = std::move(result.Frequencies),
                            .Products = {},
                            .NodePhasors = std::move(result.NodePhasors),
                            .CurrentPhasors = {},
                            .Times = std::move(result.Times),
                            .NodeWaveforms = std::move(result.NodeWaveforms),
                            .CurrentWaveforms = ToTraces(std::move(result.CurrentWaveforms)),
                            .Warnings = std::move(result.Warnings),
                            .Iterations = result.Iterations,
                            .Strategy = std::move(result.Strategy)};
    balance.Products.reserve(result.Products.size());
    for (const Nodalys::MixingProduct &product : result.Products) {
        balance.Products.push_back({.Tone1Order = product.Tone1Order, .Tone2Order = product.Tone2Order});
    }
    balance.CurrentPhasors.reserve(result.CurrentPhasors.size());
    for (Nodalys::ComponentPhasors &current : result.CurrentPhasors) {
        balance.CurrentPhasors.push_back({std::move(current.Name), std::move(current.Phasors)});
    }
    return balance;
}

/**
 * @brief   Converts one point of a Nodalys power sweep to an imcsim one.
 * @param[in] point  The point as Nodalys measured it.
 * @return  The same figures; the iterations it took are left behind.
 */
PowerSweepPoint ToPowerSweepPoint(const Nodalys::PowerSweepPoint &point) {
    PowerSweepPoint mapped{.InputPowerDbm = point.InputPowerDbm,
                           .OutputPowerDbm = point.OutputPowerDbm,
                           .GainDecibels = point.GainDecibels,
                           .TransmissionS21 = point.TransmissionS21,
                           .PhaseDegrees = point.PhaseDegrees,
                           .SupplyPowerWatts = point.SupplyPowerWatts,
                           .PowerAddedEfficiencyPercent = point.PowerAddedEfficiencyPercent};
    if (const std::optional<Nodalys::TwoTonePowerMetrics> &two_tone = point.TwoTone) {
        mapped.TwoTone = TwoTonePowerMetrics{.Tone1OutputPowerDbm = two_tone->Tone1OutputPowerDbm,
                                             .Tone2OutputPowerDbm = two_tone->Tone2OutputPowerDbm,
                                             .Im3LowOutputPowerDbm = two_tone->Im3LowOutputPowerDbm,
                                             .Im3HighOutputPowerDbm = two_tone->Im3HighOutputPowerDbm,
                                             .Im3LowDbc = two_tone->Im3LowDbc,
                                             .Im3HighDbc = two_tone->Im3HighDbc,
                                             .InputInterceptDbm = two_tone->InputInterceptDbm,
                                             .OutputInterceptDbm = two_tone->OutputInterceptDbm};
    }
    return mapped;
}

/**
 * @brief   Converts a Nodalys harmonic balance power sweep to an imcsim one.
 * @param[in] result  The sweep as Nodalys made it.
 * @return  The points, compression and IP3 points, warnings and whether the sweep reached its stop power.
 */
PowerSweep ToPowerSweep(const Nodalys::PowerSweepResult &result) {
    PowerSweep sweep{.FundamentalFrequency = result.FundamentalFrequency,
                     .SecondToneFrequency = result.SecondToneFrequency,
                     .InputReferenceOhms = result.InputReferenceOhms,
                     .OutputReferenceOhms = result.OutputReferenceOhms,
                     .Points = {},
                     .OneDecibelCompression = std::nullopt,
                     .ThirdOrderIntercept = std::nullopt,
                     .Warnings = result.Warnings,
                     .IsComplete = result.IsComplete};
    sweep.Points.reserve(result.Points.size());
    for (const Nodalys::PowerSweepPoint &point : result.Points) {
        sweep.Points.push_back(ToPowerSweepPoint(point));
    }
    if (const std::optional<Nodalys::CompressionPoint> &compression = result.OneDecibelCompression) {
        sweep.OneDecibelCompression = CompressionPoint{.InputPowerDbm = compression->InputPowerDbm,
                                                       .OutputPowerDbm = compression->OutputPowerDbm};
    }
    if (const std::optional<Nodalys::InterceptPoint> &intercept = result.ThirdOrderIntercept) {
        sweep.ThirdOrderIntercept =
            InterceptPoint{.InputPowerDbm = intercept->InputPowerDbm, .OutputPowerDbm = intercept->OutputPowerDbm};
    }
    return sweep;
}

/**
 * @brief   Converts one point of a Nodalys load-pull to an imcsim one.
 * @param[in] point  The point as Nodalys measured it.
 * @return  The same load and figures; the iterations it took are left behind.
 */
LoadPullPoint ToLoadPullPoint(const Nodalys::LoadPullPoint &point) {
    return {.Row = point.Row,
            .Column = point.Column,
            .LoadReflection = point.LoadReflection,
            .LoadImpedance = point.LoadImpedance,
            .OutputPowerDbm = point.OutputPowerDbm,
            .GainDecibels = point.GainDecibels,
            .SupplyPowerWatts = point.SupplyPowerWatts,
            .PowerAddedEfficiencyPercent = point.PowerAddedEfficiencyPercent};
}

/**
 * @brief   Converts a Nodalys harmonic balance load-pull to an imcsim one.
 * @param[in] result  The load-pull as Nodalys made it.
 * @return  The grid, the points, the warnings and whether every load of the grid converged.
 */
LoadPull ToLoadPull(const Nodalys::LoadPullResult &result) {
    LoadPull load_pull{.FundamentalFrequency = result.FundamentalFrequency,
                       .InputPowerDbm = result.InputPowerDbm,
                       .InputReferenceOhms = result.InputReferenceOhms,
                       .OutputReferenceOhms = result.OutputReferenceOhms,
                       .GridCenter = result.GridCenter,
                       .GridRadius = result.GridRadius,
                       .PointsPerSide = result.PointsPerSide,
                       .LoadCount = result.LoadCount,
                       .Points = {},
                       .Warnings = result.Warnings,
                       .IsComplete = result.IsComplete};
    load_pull.Points.reserve(result.Points.size());
    for (const Nodalys::LoadPullPoint &point : result.Points) {
        load_pull.Points.push_back(ToLoadPullPoint(point));
    }
    return load_pull;
}

/**
 * @brief   Converts a Nodalys loop stability result to an imcsim LoopStability result.
 * @param[in] result  Raw Nodalys loop stability output.
 * @return  Converted LoopStability result.
 */
LoopStability ToLoopStability(Nodalys::LoopStabilityResult result) {
    return LoopStability{.Probe = std::move(result.ProbeSource),
                         .Frequencies = std::move(result.Frequencies),
                         .LoopGain = std::move(result.LoopGain),
                         .MagnitudesDecibels = std::move(result.MagnitudesDecibels),
                         .PhasesDegrees = std::move(result.PhasesDegrees),
                         .UnityGainFrequency = result.UnityGainFrequency,
                         .PhaseMarginDegrees = result.PhaseMarginDegrees,
                         .PhaseCrossoverFrequency = result.PhaseCrossoverFrequency,
                         .GainMarginDecibels = result.GainMarginDecibels,
                         .Warnings = std::move(result.Warnings)};
}

/**
 * @brief   Converts Nodalys diagnostic messages and maps node or element targets back to schematic components.
 * @param[in]     circuit       Schematic circuit that was compiled for the run.
 * @param[in]     messages      Raw diagnostics produced by Nodalys.
 * @param[in,out] out_messages  Destination message list receiving the mapped diagnostics.
 */
void AppendNodalysDiagnostics(const Circuit &circuit,
                              std::vector<Nodalys::DiagnosticMessage> messages,
                              std::vector<SimulatorMessage> &out_messages) {
    for (Nodalys::DiagnosticMessage &message : messages) {
        std::vector<std::string> component_names;
        std::optional<int> node;
        if (message.Node && *message.Node > 0 && *message.Node < circuit.GetNodeCount()) {
            node = *message.Node;
            component_names = FindComponentsOnNode(circuit, *node);
        }
        if (!message.Element.empty()) {
            AddUniqueName(component_names, FindCanonicalComponentName(circuit, message.Element));
        }
        if (!component_names.empty() && message.IsError) {
            message.Text += std::format(" (connected to {})", JoinNames(component_names));
        }
        out_messages.push_back({.Text = std::move(message.Text),
                                .FromErrorStream = message.IsError,
                                .Node = node,
                                .ComponentNames = std::move(component_names)});
    }
}

/**
 * @brief   Adds connected schematic component names to a Nodalys failure message when an error diagnostic names them.
 * @param[in] error     Original error string returned by Nodalys.
 * @param[in] messages  Mapped diagnostics collected from the run.
 * @return  Error string enriched with the offending component names when available.
 */
std::string EnrichNodalysFailure(std::string error, const std::vector<SimulatorMessage> &messages) {
    for (const SimulatorMessage &message : messages) {
        if (message.FromErrorStream && !message.ComponentNames.empty()) {
            const std::string parts = JoinNames(message.ComponentNames);
            if (!error.contains(parts)) {
                error += std::format(" (connected to {})", parts);
            }
            break;
        }
    }
    return error;
}

} // namespace Core
