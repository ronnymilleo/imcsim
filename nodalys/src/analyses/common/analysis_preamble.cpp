/**
 * @file    analysis_preamble.cpp
 * @brief   The steps that the small-signal analyses take before their own: the checks of the output node and the
 *          input source, the operating point and the reactive system linearized around it.
 */

#include "analyses/common/analysis_preamble.h"

#include "devices/sources/independent_sources.h"
#include <format>
#include <memory>
#include <utility>

namespace Nodalys {

/**
 * @brief   Tells which of the two kinds of source this is.
 * @return  True for a voltage source, false for a current source.
 */
bool InputSource::IsVoltage() const {
    return Source != nullptr && Source->IsVoltageSource();
}

/**
 * @brief   Gives the source as a device, whichever kind it is.
 * @return  The independent source as a Device reference.
 */
const Device &InputSource::GetDevice() const {
    return *Source;
}

/**
 * @brief   Gives the underlying independent source.
 * @return  The independent source reference.
 */
const IndependentSourceDevice &InputSource::GetSource() const {
    return *Source;
}

/**
 * @brief   Returns the source as a voltage source when it is one, or null for a current source.
 * @return  Pointer to the VoltageSourceDevice, or nullptr for a current source.
 */
const VoltageSourceDevice *InputSource::AsVoltage() const {
    return IsVoltage() ? static_cast<const VoltageSourceDevice *>(Source) : nullptr;
}

/**
 * @brief   Checks that a node can be the output of an analysis.
 * @param[in] compiled  Compiled circuit whose nodes are counted.
 * @param[in] node      Node number of the output; ground is not an output.
 * @return  The refusal, or nothing when the node is in the circuit.
 */
std::optional<std::string> CheckOutputNode(const CompiledCircuit &compiled, const int node) {
    if (node <= 0 || node >= compiled.CircuitNodeCount) {
        return std::format("The circuit has no output node {}", node);
    }
    return std::nullopt;
}

/**
 * @brief   Checks a voltage output port whose positive or negative terminal may be ground.
 * @param[in] compiled  Compiled circuit whose nodes are counted.
 * @param[in] positive  Circuit node number of the positive terminal.
 * @param[in] negative  Circuit node number of the negative terminal.
 * @return  The refusal, or nothing for two distinct nodes of the circuit.
 */
std::optional<std::string> CheckOutputNodes(const CompiledCircuit &compiled, const int positive, const int negative) {
    if (positive < 0 || positive >= compiled.CircuitNodeCount) {
        return std::format("The circuit has no output node {}", positive);
    }
    if (negative < 0 || negative >= compiled.CircuitNodeCount) {
        return std::format("The circuit has no negative output node {}", negative);
    }
    if (positive == negative) {
        return "Choose two distinct output nodes";
    }
    return std::nullopt;
}

/**
 * @brief   Builds the coefficients of V(positive) - V(negative) in MNA unknown order.
 * @param[in] system    Matrix with the circuit node indices.
 * @param[in] positive  Positive terminal, already validated; 0 denotes ground.
 * @param[in] negative  Negative terminal, already validated; 0 denotes ground.
 * @return  A selector with ground omitted, suitable as the right-hand side of an adjoint solve.
 */
std::vector<std::complex<double>> MakeVoltageSelector(const MnaSystem &system, const int positive, const int negative) {
    std::vector<std::complex<double>> selector(static_cast<std::size_t>(system.GetSize()));
    const int positive_index = system.NodeIndex(positive);
    const int negative_index = system.NodeIndex(negative);
    if (positive_index >= 0) {
        selector[static_cast<std::size_t>(positive_index)] += 1.0;
    }
    if (negative_index >= 0) {
        selector[static_cast<std::size_t>(negative_index)] -= 1.0;
    }
    return selector;
}

/**
 * @brief   Finds a source of the circuit by its name, in any case, as SPICE reads names.
 * @param[in] compiled  Compiled circuit with the sources by name.
 * @param[in] name      Name of the source.
 * @return  The source, which belongs to the circuit, or the refusal when there is none of that name.
 */
std::expected<Device *, std::string> FindSourceByName(const CompiledCircuit &compiled, const std::string_view name) {
    const auto found = compiled.SourcesByName.find(name);
    if (found == compiled.SourcesByName.end()) {
        return std::unexpected(std::format("The circuit has no source named {}", name));
    }
    return found->second;
}

/**
 * @brief   Finds the source that drives an analysis by its name.
 * @param[in] compiled  Compiled circuit with the sources by name.
 * @param[in] name      Name of the source.
 * @param[in] purpose   What the source would drive, such as "a noise analysis", for the refusal of any other device.
 * @return  The source, or the reason the name cannot drive the analysis.
 */
std::expected<InputSource, std::string>
ResolveInputSource(const CompiledCircuit &compiled, const std::string_view name, const std::string_view purpose) {
    const std::expected<Device *, std::string> found = FindSourceByName(compiled, name);
    if (!found) {
        return std::unexpected(found.error());
    }
    const IndependentSourceDevice *source = (*found)->AsIndependentSource();
    if (source == nullptr) {
        return std::unexpected(std::format("The source {} cannot drive {}", name, purpose));
    }
    return InputSource{.Source = source};
}

/**
 * @brief   Solves the operating point that an analysis linearizes around, and says how it converged.
 * @param[in,out] compiled          Compiled circuit with its matrix and devices.
 * @param[in]     options           Numerical limits of the solve.
 * @param[in]     failure_message   What the analysis says when no operating point is found.
 * @param[out]    messages          Receives the line about the convergence; may be null.
 * @param[in]     initial_solution  Solution to continue from, of the same size, or null to start cold from the
 *                                  nodesets; a warm start skips the nodeset pull, as a sweep point does.
 * @return  The solution vector, or the failure message with the fault of a device when one was seen.
 */
std::expected<std::vector<double>, std::string> SolveOperatingPoint(CompiledCircuit &compiled,
                                                                    const ConvergenceOptions &options,
                                                                    const std::string_view failure_message,
                                                                    std::vector<DiagnosticMessage> *messages,
                                                                    const std::vector<double> *initial_solution) {
    const auto size = static_cast<std::size_t>(compiled.System->GetSize());
    const bool is_warm = initial_solution != nullptr && initial_solution->size() == size;
    std::vector<double> x_dc = is_warm ? *initial_solution : std::vector<double>(size, 0.0);
    TimeContext time;
    time.AppliesNodesets = !is_warm;
    const NewtonOutcome outcome = SolveNewton(compiled, x_dc, time, options);
    if (!outcome.Converged) {
        return std::unexpected(FailAnalysis(outcome, "operating point", std::string(failure_message), messages));
    }
    DescribeOutcome(outcome, "operating point", messages);
    return x_dc;
}

/**
 * @brief   Adds to the messages the line that says how a solve converged.
 * @param[in]  outcome   Outcome of the solve.
 * @param[in]  analysis  What was solved, such as "operating point".
 * @param[out] messages  Receives the line; may be null.
 */
void DescribeOutcome(const NewtonOutcome &outcome, const char *analysis, std::vector<DiagnosticMessage> *messages) {
    if (!messages) {
        return;
    }
    std::string text = std::format("nodalys: {} converged in {} iterations", analysis, outcome.Iterations);
    if (!outcome.Strategy.empty()) {
        text += std::format(" (with {})", outcome.Strategy);
    }
    messages->push_back({std::move(text), false});
}

/**
 * @brief   Records a structured failure diagnostic pointing at the unknown with the largest residual, when available.
 * @param[in]  outcome   Failed Newton solve outcome.
 * @param[in]  analysis  What was solved, such as "operating point".
 * @param[out] messages  Receives the diagnostic; may be null.
 */
void RecordFailureDiagnostic(const NewtonOutcome &outcome,
                             const char *analysis,
                             std::vector<DiagnosticMessage> *messages) {
    if (!messages || (outcome.WorstResidualNode <= 0 && outcome.WorstResidualElement.empty())) {
        return;
    }
    const std::string text = DescribeFailure(std::format("nodalys: {} failed to converge", analysis), outcome);
    const std::optional<NodeId> node =
        outcome.WorstResidualNode > 0 ? std::optional<NodeId>(outcome.WorstResidualNode) : std::nullopt;
    messages->push_back({.Text = text, .IsError = true, .Node = node, .Element = outcome.WorstResidualElement});
}

/**
 * @brief   Records a structured failure diagnostic and returns the formatted failure message.
 * @param[in]  outcome   Failed Newton solve outcome.
 * @param[in]  analysis  What was solved, such as "operating point".
 * @param[in]  message   Base failure message from the analysis.
 * @param[out] messages  Receives the diagnostic; may be null.
 * @return  Formatted failure message including fault and worst-residual location.
 */
std::string FailAnalysis(const NewtonOutcome &outcome,
                         const char *analysis,
                         std::string message,
                         std::vector<DiagnosticMessage> *messages) {
    RecordFailureDiagnostic(outcome, analysis, messages);
    return DescribeFailure(std::move(message), outcome);
}

/**
 * @brief   Makes an empty system with the same unknowns as another, nodes and branches in the same places.
 * @param[in] system  System whose layout is copied.
 * @return  A system with no stamps.
 */
MnaSystem MakeEmptySystemLike(const MnaSystem &system) {
    const int size = system.GetSize();
    std::vector<bool> node_flags(static_cast<std::size_t>(size), false);
    for (int index = 0; index < size; ++index) {
        node_flags[static_cast<std::size_t>(index)] = system.IsNodeUnknown(index);
    }
    return MnaSystem(std::move(node_flags));
}

/**
 * @brief   Stamps the small-signal reactive parts of every device, and the excitation of the AC sources, at an
 *          operating point.
 * @param[in] compiled  Compiled circuit with its devices.
 * @param[in] x_dc      The operating point.
 * @return  The system that the AC solves of the analysis read.
 */
MnaSystem BuildReactiveSystem(const CompiledCircuit &compiled, const std::vector<double> &x_dc) {
    MnaSystem reactive = MakeEmptySystemLike(*compiled.System);
    for (const std::unique_ptr<Device> &device : compiled.Devices) {
        device->StampAc(reactive, x_dc);
        if (const FrequencyDevice *frequency_device = device->AsFrequency()) {
            reactive.AddFrequencyStamp(frequency_device->MakeStamp());
        }
    }
    return reactive;
}

} // namespace Nodalys
