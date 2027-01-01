/**
 * @file    simulator.cpp
 * @brief   Checks a request and runs it on the simulation backend, then returns the results.
 */

#include "simulation/simulator.h"

#include "circuit/components/logic_input.h"
#include "circuit/subcircuit.h"
#include "simulation/analysis_sources.h"
#include "simulation/check_ac_sweep.h"
#include "simulation/check_dc_sweep.h"
#include "simulation/check_harmonic_balance.h"
#include "simulation/check_load_pull.h"
#include "simulation/check_loop_stability.h"
#include "simulation/check_noise.h"
#include "simulation/check_pole_zero.h"
#include "simulation/check_power_sweep.h"
#include "simulation/check_s_parameters.h"
#include "simulation/check_sensitivity.h"
#include "simulation/check_transfer_function.h"
#include "simulation/check_transient.h"
#include "simulation/check_truth_table.h"
#include "simulation/circuit_checks.h"
#include "simulation/parallel_runs.h"
#include "simulation/simulation_backend.h"
#include "simulation/stepped_circuit.h"
#include "simulation/structural_diagnostics.h"
#include <algorithm>
#include <format>
#include <utility>

namespace Core {

namespace {

/// The chosen logic inputs as copies that each row of a truth table sets, and the circuit that uses them in place of
/// the originals.
struct InputCopies {
    std::vector<LogicInput> Inputs;
    Circuit Simulated;
};

/// Why the first combination without an operating point failed, and what ngspice printed for it.
struct FirstFailure {
    std::optional<std::string> Reason;
    std::vector<SimulatorMessage> Messages;
};

/**
 * @brief   What one combination of a truth table leaves behind before the table is assembled in counting order.
 */
struct CombinationOutcome {
    TruthTableRow Row;
    OperatingPointRun Point;
};

/**
 * @brief   What stops a run before it reaches the backend: the circuit, a part or an analysis the backend does not run,
 *          and the settings the analysis takes.
 * @details What the backend refuses comes before the settings, since no change to the settings would make it run: a
 *          port count that ngspice needs means nothing for a circuit whose part it cannot simulate.
 */
std::optional<std::string>
FindProblem(const Circuit &circuit, const std::optional<std::string> &settings_error, const AnalysisKind kind) {
    if (const std::optional<std::string> error = CheckCircuit(circuit)) {
        return error;
    }
    if (const std::optional<std::string> reason = FindUnsupported(GetBackend(), circuit, kind)) {
        return reason;
    }
    return settings_error;
}

template <typename Run>
Run AttachStructuralDiagnostics(Run run, const Circuit &circuit) {
    run.Diagnostics = DiagnoseCircuitStructure(circuit);
    return run;
}

/**
 * @brief   The circuit of one run at its stepped value, refused when the value is a temperature the backend in use
 *          cannot simulate, which it would otherwise ignore.
 */
std::expected<ParameterCircuit, std::string> ApplyRunParameter(const Circuit &circuit,
                                                               const std::optional<ParameterValue> &parameter,
                                                               const std::optional<ParameterValue> &second_parameter) {
    std::vector<ParameterValue> values;
    if (parameter) {
        values.push_back(*parameter);
    }
    if (second_parameter) {
        values.push_back(*second_parameter);
    }
    auto applied = ApplyParameters(circuit, values);
    if (!applied || !applied->Temperature) {
        return applied;
    }
    if (const std::optional<std::string> &reason = GetBackend().GetCapabilities().TemperatureUnsupported) {
        return std::unexpected(*reason);
    }
    return applied;
}

InputCopies CopyInputs(const Circuit &circuit, const std::vector<std::string> &names) {
    InputCopies copies;
    // The simulated circuit points at the copies, so they must not move while it is built
    copies.Inputs.reserve(names.size());
    for (const std::string &name : names) {
        copies.Inputs.push_back(static_cast<const LogicInput &>(*FindLogicInput(circuit, name)));
    }
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        const auto chosen = std::ranges::find(names, entry.Part->GetName());
        const bool is_chosen = chosen != names.end() && entry.Part->GetType() == ComponentType::LOGIC_INPUT;
        copies.Simulated.Add(is_chosen ? copies.Inputs[static_cast<std::size_t>(chosen - names.begin())] : *entry.Part,
                             entry.Nodes);
    }
    copies.Simulated.AddDefinitionsOf(circuit);
    return copies;
}

/**
 * @brief   Sets the inputs to one combination, the first as the most significant bit, and starts the row of that
 *          combination.
 */
TruthTableRow SetCombination(std::vector<LogicInput> &inputs, const std::size_t combination) {
    TruthTableRow row;
    for (std::size_t input = 0; input < inputs.size(); ++input) {
        const bool is_high = ((combination >> (inputs.size() - 1 - input)) & 1u) != 0;
        inputs[input].SetHigh(is_high);
        row.InputsHigh.push_back(is_high);
    }
    return row;
}

/**
 * @brief   Runs all combinations of a truth table on the active backend, in parallel when supported.
 */
std::vector<std::optional<CombinationOutcome>> RunCombinations(const Circuit &circuit,
                                                               const std::vector<std::string> &input_names,
                                                               const std::size_t row_count,
                                                               RunControl *control) {
    std::vector<std::optional<CombinationOutcome>> outcomes(row_count);
    SimulationBackend &backend = GetBackend();
    const bool is_concurrent = backend.GetCapabilities().SupportsConcurrentRuns;
    RunBatch(row_count, is_concurrent, control, [&](const std::size_t combination) {
        InputCopies copies = CopyInputs(circuit, input_names);
        TruthTableRow row = SetCombination(copies.Inputs, combination);
        OperatingPointRun point = backend.RunOperatingPoint(copies.Simulated, std::nullopt, false);
        outcomes[combination] = CombinationOutcome{.Row = std::move(row), .Point = std::move(point)};
        return true;
    });
    return outcomes;
}

/**
 * @brief   Reads the output voltages of a combination, or remembers the first failure.
 */
void ReadRow(TruthTableRow &row,
             const OperatingPointRun &point,
             const std::vector<int> &output_nodes,
             FirstFailure &failure) {
    if (point.Result) {
        for (const int node : output_nodes) {
            row.OutputVoltages.push_back(point.Result->NodeVoltages[static_cast<std::size_t>(node)]);
        }
    } else if (!failure.Reason) {
        failure = {.Reason = point.Result.error(), .Messages = point.Messages};
    }
}

/**
 * @brief   The table with a warning for the combinations that have no operating point; a run fails only when none has
 *          one.
 */
TruthTableRun ConcludeTable(TruthTable table, TruthTableRun run, FirstFailure failure) {
    const std::size_t row_count = table.Rows.size();
    const std::size_t missing = static_cast<std::size_t>(
        std::ranges::count_if(table.Rows, [](const TruthTableRow &row) { return !row.HasOperatingPoint(); }));
    if (failure.Reason && missing == row_count) {
        return {std::unexpected(*failure.Reason), std::move(failure.Messages)};
    }
    if (missing > 0) {
        table.Warnings.push_back(std::format(
            "{} of {} combinations have no operating point, so their outputs read X; a circuit whose outputs depend on "
            "its history, such as a latch, has none for the combinations that hold its state",
            missing,
            row_count));
        run.Messages = std::move(failure.Messages);
    }
    run.Result = std::move(table);
    return run;
}

} // namespace

/**
 * @brief   Computes the DC operating point of a circuit with ngspice.
 * @param[in] circuit    Circuit to simulate; it needs a ground component, unless it holds only logic parts, logic
 *                       inputs and supply rails.
 * @param[in] parameter  Value of the stepped parameter for this run, a part value or the temperature; none runs the
 *                       circuit as it is.
 * @param[in] second_parameter  Value of the second stepped parameter of a two-dimensional step, applied together
 *                               with the first; none steps a single parameter. The two must differ.
 * @param[in] allow_warm_restart  True lets a backend with a kept model reuse it and warm-start from the previous
 *                       solution; only a single interactive run may ask, never a batch draw, whose results must not
 *                       depend on the order the draws run in. A backend without a kept model ignores it.
 * @return  The node voltages or an error, plus every line ngspice printed. Warnings such as "singular matrix"
 *          can come with a successful result whose values are meaningless, so show the messages to the user.
 * @note    Not thread-safe: the backend in use may be a single global instance, as ngspice is.
 */
OperatingPointRun RunOperatingPoint(const Circuit &circuit,
                                    const std::optional<ParameterValue> &parameter,
                                    bool allow_warm_restart,
                                    const std::optional<ParameterValue> &second_parameter) {
    if (const std::optional<std::string> error = FindProblem(circuit, std::nullopt, AnalysisKind::OPERATING_POINT)) {
        return {std::unexpected(*error), {}};
    }
    const auto applied = ApplyRunParameter(circuit, parameter, second_parameter);
    if (!applied) {
        return {std::unexpected(applied.error()), {}};
    }
    return AttachStructuralDiagnostics(
        GetBackend().RunOperatingPoint(applied->Simulated, applied->Temperature, allow_warm_restart),
        applied->Simulated);
}

/**
 * @brief   Simulates how the node voltages of a circuit change over time, starting from its operating point or from
 *          the initial conditions of its capacitors and inductors.
 * @param[in] circuit   Circuit to simulate; it needs a ground component, unless it holds only logic parts, logic inputs
 * and supply rails.
 * @param[in] settings  Stop time and time step.
 * @param[in] parameter Value of the stepped parameter for this run, a part value or the temperature; none runs the
 *                      circuit as it is.
 * @param[in] second_parameter Value of the second stepped parameter of a two-dimensional step, applied together
 *                             with the first; none steps a single parameter. The two must differ.
 * @param[in] monitor   Where the run looks for a stop request, reports its progress and hands over the points made so
 *                      far; the default runs it in one piece.
 * @param[in] allow_warm_restart  True lets a backend with a kept model reuse it and seed from the previous solution;
 *                      only a single interactive run may ask, never a batch draw. A backend without a kept model
 *                      ignores it.
 * @return  The voltages at every time point or an error, plus every line ngspice printed. Invalid settings
 *          are rejected before reaching the backend. A run that was stopped returns the points made until then, with
 *          IsComplete false.
 * @note    A circuit with an initial condition runs with uic, so it starts from those values instead of the operating
 *          point, with a warning in the result; the same holds for logic parts that never settle into an operating
 *          point, such as a latch with both inputs idle, which start from 0 V. Not thread-safe: ngspice is a single
 *          global library instance.
 */
TransientRun RunTransient(const Circuit &circuit,
                          const TransientSettings &settings,
                          const std::optional<ParameterValue> &parameter,
                          const RunMonitor &monitor,
                          bool allow_warm_restart,
                          const std::optional<ParameterValue> &second_parameter) {
    std::optional<std::string> settings_error = CheckTransientSettings(circuit, settings);
    if (!settings_error) {
        settings_error = CheckSourceSteps(circuit, settings);
    }
    if (const std::optional<std::string> error = FindProblem(circuit, settings_error, AnalysisKind::TRANSIENT)) {
        return {std::unexpected(*error), {}};
    }
    const auto applied = ApplyRunParameter(circuit, parameter, second_parameter);
    if (!applied) {
        return {std::unexpected(applied.error()), {}};
    }
    TransientRun run =
        GetBackend().RunTransient(applied->Simulated, settings, applied->Temperature, monitor, allow_warm_restart);
    if (run.Result) {
        if (const std::optional<std::string> warning = FindBbdClockResolutionWarning(applied->Simulated, settings)) {
            run.Result->Warnings.push_back(*warning);
        }
    }
    return AttachStructuralDiagnostics(std::move(run), applied->Simulated);
}

/**
 * @brief   Sweeps the small-signal response of a circuit across frequency, excited by its AC sources.
 * @param[in] circuit   Circuit to simulate; it needs a ground component (unless it holds only logic parts, logic inputs
 * and supply rails) and at least one AC source.
 * @param[in] settings  Frequency range and points per decade.
 * @param[in] parameter Value of the stepped parameter for this run, a part value or the temperature; none runs the
 *                      circuit as it is.
 * @param[in] second_parameter Value of the second stepped parameter of a two-dimensional step, applied together
 *                             with the first; none steps a single parameter. The two must differ.
 * @param[in] monitor   Where to look for a stop request and report progress, and who receives the sweep made so far;
 *                      a backend that cannot split the run ignores it.
 * @param[in] allow_warm_restart  True lets a backend with a kept model reuse it and seed from the previous solution;
 *                      only a single interactive run may ask, never a batch draw. A backend without a kept model
 *                      ignores it.
 * @return  The magnitude and phase of every node at every frequency or an error, plus every line ngspice
 *          printed. Invalid settings and circuits without an AC source are rejected before reaching the backend. A
 *          run that was stopped returns the points made until then, with IsComplete false.
 * @note    Not thread-safe: the backend in use may be a single global instance, as ngspice is.
 */
ACSweepRun RunACSweep(const Circuit &circuit,
                      const ACSweepSettings &settings,
                      const std::optional<ParameterValue> &parameter,
                      const RunMonitor &monitor,
                      bool allow_warm_restart,
                      const std::optional<ParameterValue> &second_parameter) {
    if (const std::optional<std::string> error =
            FindProblem(circuit, CheckACSweepSettings(circuit, settings), AnalysisKind::AC_SWEEP)) {
        return {std::unexpected(*error), {}};
    }
    const auto applied = ApplyRunParameter(circuit, parameter, second_parameter);
    if (!applied) {
        return {std::unexpected(applied.error()), {}};
    }
    return AttachStructuralDiagnostics(
        GetBackend().RunACSweep(applied->Simulated, settings, applied->Temperature, monitor, allow_warm_restart),
        applied->Simulated);
}

/**
 * @brief   Sweeps a source through a range of DC values and finds the operating point at each one.
 * @param[in] circuit   Circuit to simulate; it needs a ground component, unless it holds only logic parts, logic inputs
 * and supply rails.
 * @param[in] settings  Swept source and range, and optionally a second source stepped once per curve.
 * @param[in] parameter Value of the stepped parameter for this run, a part value or the temperature; none runs the
 *                      circuit as it is.
 * @param[in] second_parameter Value of the second stepped parameter of a two-dimensional step, applied together
 *                             with the first; none steps a single parameter. The two must differ.
 * @param[in] monitor   Where to look for a stop request and report progress, and who receives the sweep made so far;
 *                      a backend that cannot split the run ignores it.
 * @param[in] allow_warm_restart  True lets a backend with a kept model reuse it and seed from the previous solution;
 *                      only a single interactive run may ask, never a batch draw. A backend without a kept model
 *                      ignores it.
 * @return  The node voltages and currents along the sweep, one curve per stepped value, or an error, plus every
 *          line ngspice printed. Invalid settings are rejected before reaching the backend. A run that was stopped
 *          returns the curves made until then, with IsComplete false and the last curve possibly partial.
 * @note    AC and pulse sources are swept through their DC value. Not thread-safe: ngspice is a single global
 *          library instance.
 */
DCSweepRun RunDCSweep(const Circuit &circuit,
                      const DCSweepSettings &settings,
                      const std::optional<ParameterValue> &parameter,
                      const RunMonitor &monitor,
                      bool allow_warm_restart,
                      const std::optional<ParameterValue> &second_parameter) {
    if (const std::optional<std::string> error =
            FindProblem(circuit, CheckDCSweepSettings(circuit, settings), AnalysisKind::DC_SWEEP)) {
        return {std::unexpected(*error), {}};
    }
    const auto applied = ApplyRunParameter(circuit, parameter, second_parameter);
    if (!applied) {
        return {std::unexpected(applied.error()), {}};
    }
    return AttachStructuralDiagnostics(
        GetBackend().RunDCSweep(applied->Simulated, settings, applied->Temperature, monitor, allow_warm_restart),
        applied->Simulated);
}

/**
 * @brief   Computes the noise of a circuit at a node across frequency, and refers it to an input source.
 * @param[in] circuit   Circuit to simulate; it needs a ground component, unless it holds only logic parts, logic inputs
 * and supply rails.
 * @param[in] settings  Output node, input source (a voltage or current source set to AC) and frequency range.
 * @return  The output and input-referred noise densities, their totals over the range and the share of every part,
 *          or an error, plus every line ngspice printed. Invalid settings are rejected before reaching the backend.
 * @note    Resistors add thermal noise, and diodes and transistors shot and flicker noise as their models give;
 *          ideal sources, controlled sources and the ideal op-amp add none. Not thread-safe: ngspice is a single
 *          global library instance.
 */
NoiseRun RunNoise(const Circuit &circuit, const NoiseSettings &settings) {
    if (const std::optional<std::string> error =
            FindProblem(circuit, CheckNoiseSettings(circuit, settings), AnalysisKind::NOISE)) {
        return {std::unexpected(*error), {}};
    }
    return AttachStructuralDiagnostics(GetBackend().RunNoise(circuit, settings), circuit);
}

/**
 * @brief   Finds the small-signal DC transfer function from an input source to an output, with both impedances.
 * @param[in] circuit   Circuit to simulate; it needs a ground component, unless it holds only logic parts, logic inputs
 * and supply rails.
 * @param[in] settings  Output node and input source (an independent voltage source, current source, VCC rail,
 *                      clock or logic input).
 * @return  The DC gain, the input impedance and the output impedance, or an error, plus every line ngspice printed.
 *          Invalid settings are rejected before reaching the backend.
 * @note    The gain is dimensionless for a voltage source input and a transimpedance for a current source; ngspice
 *          linearizes the circuit at its DC operating point, so the input source only defines the gain, whatever its
 *          value or waveform. Not thread-safe: the backend in use may be a single global instance, as ngspice is.
 */
TransferFunctionRun RunTransferFunction(const Circuit &circuit, const TransferFunctionSettings &settings) {
    if (const std::optional<std::string> error =
            FindProblem(circuit, CheckTransferFunctionSettings(circuit, settings), AnalysisKind::TRANSFER_FUNCTION)) {
        return {std::unexpected(*error), {}};
    }
    return AttachStructuralDiagnostics(GetBackend().RunTransferFunction(circuit, settings), circuit);
}

/**
 * @brief   Finds how much the DC voltage of a node changes with the value of each part of the circuit.
 * @param[in] circuit   Circuit to simulate; it needs a ground component.
 * @param[in] settings  Output node.
 * @return  The sensitivity of every resistor, capacitor, inductor, source and potentiometer, and of every block by its
 *          most influential element, or an error, plus every line ngspice printed. Invalid settings are rejected
 *          before reaching the backend.
 * @note    ngspice linearizes the circuit at its DC operating point, so a circuit driven only by AC sources reads zero.
 *          Not thread-safe: the backend in use may be a single global instance, as ngspice is.
 */
SensitivityRun RunSensitivity(const Circuit &circuit, const SensitivitySettings &settings) {
    if (const std::optional<std::string> error =
            FindProblem(circuit, CheckSensitivitySettings(circuit, settings), AnalysisKind::SENSITIVITY)) {
        return {std::unexpected(*error), {}};
    }
    return AttachStructuralDiagnostics(GetBackend().RunSensitivity(circuit, settings), circuit);
}

/**
 * @brief   Finds how much the response of a node to an AC source changes with the value of each part, across frequency.
 * @param[in] circuit   Circuit to simulate; it needs a ground component.
 * @param[in] settings  Output node, AC input source and frequency range.
 * @return  The figures of every resistor, capacitor, inductor, source and potentiometer, and of every block by its
 *          most influential element, at every frequency, or an error, plus the messages of the backend. Invalid
 *          settings, and a backend that does not run the analysis, are rejected before the run.
 * @note    The response is the small-signal one around the DC operating point, so it depends on the bias of the
 *          nonlinear parts. Not thread-safe: the backend in use may be a single global instance.
 */
ACSensitivityRun RunACSensitivity(const Circuit &circuit, const ACSensitivitySettings &settings) {
    if (const std::optional<std::string> error =
            FindProblem(circuit, CheckACSensitivitySettings(circuit, settings), AnalysisKind::AC_SENSITIVITY)) {
        return {std::unexpected(*error), {}};
    }
    return AttachStructuralDiagnostics(GetBackend().RunACSensitivity(circuit, settings), circuit);
}

/**
 * @brief   Finds the poles and zeros of the transfer function from an input source to the voltage of a node.
 * @param[in] circuit   Circuit to simulate; it needs a ground component.
 * @param[in] settings  Output node and input source.
 * @return  The poles and zeros, with the natural frequency, quality factor and damping ratio of each, or an error, plus
 *          every line ngspice printed. Invalid settings are rejected before reaching the backend.
 * @note    The poles belong to the circuit linearized at its DC operating point, and only to the part of it between the
 *          input and the output; a circuit with no capacitor or inductor between them has none. Not thread-safe: the
 *          backend in use may be a single global instance, as ngspice is.
 */
PoleZeroRun RunPoleZero(const Circuit &circuit, const PoleZeroSettings &settings) {
    if (const std::optional<std::string> error =
            FindProblem(circuit, CheckPoleZeroSettings(circuit, settings), AnalysisKind::POLE_ZERO)) {
        return {std::unexpected(*error), {}};
    }
    return AttachStructuralDiagnostics(GetBackend().RunPoleZero(circuit, settings), circuit);
}

/**
 * @brief   Measures the scattering matrix of the ports of a circuit across frequency.
 * @param[in] circuit   Circuit to simulate; it needs a ground component and as many ports as the backend asks for
 *                      (one for Nodalys, two for ngspice), which are the pin markers set as ports in the top-level
 *                      schematic.
 * @param[in] settings  Frequency range and points.
 * @return  The S matrix at every frequency or an error, plus every line the backend printed. Invalid settings, and
 *          fewer ports than the backend asks for, are rejected before reaching it, since ngspice stops for good on
 * them.
 * @note    The ports load the circuit through their reference impedance and hold their nodes at 0 V in DC, so a port
 *          belongs behind a capacitor where the node has a bias. Not thread-safe: the backend in use may be a single
 *          global instance, as ngspice is.
 */
SParametersRun RunSParameters(const Circuit &circuit, const SParameterSettings &settings) {
    if (const std::optional<std::string> error =
            FindProblem(circuit,
                        CheckSParameterSettings(circuit, settings, GetBackend().GetCapabilities().SParameters),
                        AnalysisKind::S_PARAMETERS)) {
        return {std::unexpected(*error), {}};
    }
    return AttachStructuralDiagnostics(GetBackend().RunSParameters(circuit, settings), circuit);
}

/**
 * @brief   Runs every combination of some logic inputs and reads what the output nodes give.
 * @param[in] circuit   Circuit to simulate; it needs a ground component, unless it holds only clocks, logic inputs,
 *                      logic parts and supply rails.
 * @param[in] settings  The logic inputs to vary, the first as the most significant bit, and the nodes to read.
 * @param[in,out] control  Where to report the share of combinations done and to look for a request to stop between
 *                      them, or null to run them all without reporting.
 * @return  One row per combination in binary counting order, with the voltage of each output node, or an error, plus
 *          the lines ngspice printed for the first combination that failed, or else for the first one. Invalid
 *          settings are rejected before reaching the backend; a run that was stopped fails with "Stopped".
 * @note    Each row is an operating point of a copy of the circuit with the inputs set, so a row is independent of the
 *          others. A combination without an operating point, as a latch left to its history has, stays in the table
 *          without voltages and a warning says how many; the call fails only when no combination has one. The other
 *          logic inputs keep the state they have in the circuit. Not thread-safe: ngspice is a single global library
 *          instance.
 */
TruthTableRun RunTruthTable(const Circuit &circuit, const TruthTableSettings &settings, RunControl *control) {
    if (const std::optional<std::string> error =
            FindProblem(circuit, CheckTruthTableSettings(circuit, settings), AnalysisKind::TRUTH_TABLE)) {
        return {std::unexpected(*error), {}};
    }

    const InputCopies prototype = CopyInputs(circuit, settings.Inputs);
    TruthTable table{.InputNames = settings.Inputs, .InputLevels = {}, .OutputNodes = settings.OutputNodes};
    for (const LogicInput &input : prototype.Inputs) {
        table.InputLevels.push_back(input.GetParameters().LogicLevel);
    }

    const std::size_t row_count = std::size_t{1} << prototype.Inputs.size();
    std::vector<std::optional<CombinationOutcome>> outcomes =
        RunCombinations(circuit, settings.Inputs, row_count, control);
    if (control != nullptr && control->IsCancelled()) {
        return {std::unexpected("Stopped"), {}};
    }

    TruthTableRun run;
    FirstFailure failure;
    table.Rows.reserve(row_count);
    for (std::size_t combination = 0; combination < row_count; ++combination) {
        std::optional<CombinationOutcome> &slot = outcomes[combination];
        if (!slot) {
            return {std::unexpected("Stopped"), {}};
        }
        CombinationOutcome &outcome = *slot;
        ReadRow(outcome.Row, outcome.Point, settings.OutputNodes, failure);
        if (combination == 0) {
            run.Messages = std::move(outcome.Point.Messages);
        }
        table.Rows.push_back(std::move(outcome.Row));
    }
    return AttachStructuralDiagnostics(ConcludeTable(std::move(table), std::move(run), std::move(failure)), circuit);
}

/**
 * @brief   Finds periodic steady-state node voltages and component currents at a fundamental and its harmonics.
 * @param[in]     circuit   Circuit to simulate; it needs a ground component, unless it holds only logic parts, logic
 *                          inputs, clocks and supply rails.
 * @param[in]     settings  Fundamental frequency, harmonic count, and optional sample count per period.
 * @param[in,out] control   Where the run looks for a request to stop between its iterations, or null.
 * @return  The harmonic spectra, one-cycle reconstructed waveforms, and solver diagnostics, or an error, plus any
 *          messages from the backend. Invalid settings and backends that do not support harmonic balance are rejected
 *          before calling the backend.
 */
HarmonicBalanceRun
RunHarmonicBalance(const Circuit &circuit, const HarmonicBalanceSettings &settings, RunControl *control) {
    if (const std::optional<std::string> error =
            FindProblem(circuit, CheckHarmonicBalanceSettings(circuit, settings), AnalysisKind::HARMONIC_BALANCE)) {
        return {std::unexpected(*error), {}};
    }
    return AttachStructuralDiagnostics(GetBackend().RunHarmonicBalance(circuit, settings, control), circuit);
}

/**
 * @brief   Sweeps the available power into port 1 of a two-port and solves a harmonic balance at each power.
 * @param[in] circuit   Circuit to sweep; it needs a ground component and two S-parameter ports, port 1 at the input
 *                      and port 2 at the output.
 * @param[in] settings  Fundamental frequency, harmonic count, sample count and the range of input powers.
 * @param[in] monitor   Where the sweep looks for a stop request and who receives each point as it converges.
 * @return  The response at each power and the 1 dB compression point, or an error, plus any messages from the backend.
 *          Invalid settings, too few ports and backends that do not run harmonic balance are rejected before calling
 *          the backend.
 */
PowerSweepRun RunHarmonicBalancePowerSweep(const Circuit &circuit,
                                           const HarmonicBalanceSettings &settings,
                                           const PowerSweepMonitor &monitor) {
    if (const std::optional<std::string> error =
            FindProblem(circuit, CheckPowerSweepSettings(circuit, settings), AnalysisKind::HARMONIC_BALANCE)) {
        return {std::unexpected(*error), {}};
    }
    return AttachStructuralDiagnostics(GetBackend().RunHarmonicBalancePowerSweep(circuit, settings, monitor), circuit);
}

/**
 * @brief   Pulls the load of port 2 of a two-port over the Smith chart and solves a harmonic balance at each load.
 * @param[in] circuit   Circuit to load-pull; it needs a ground component and two S-parameter ports, port 1 at the
 *                      input and port 2 at the output.
 * @param[in] settings  Fundamental frequency, harmonic count, sample count, input power and grid of loads.
 * @param[in] monitor   Where the load-pull looks for a stop request and who receives each point as it converges.
 * @return  The response at each load that converged, or an error, plus any messages from the backend. Invalid
 *          settings, too few ports and backends that do not run harmonic balance are rejected before calling the
 *          backend.
 */
LoadPullRun RunHarmonicBalanceLoadPull(const Circuit &circuit,
                                       const HarmonicBalanceSettings &settings,
                                       const LoadPullMonitor &monitor) {
    if (const std::optional<std::string> error =
            FindProblem(circuit, CheckLoadPullSettings(circuit, settings), AnalysisKind::HARMONIC_BALANCE)) {
        return {std::unexpected(*error), {}};
    }
    return AttachStructuralDiagnostics(GetBackend().RunHarmonicBalanceLoadPull(circuit, settings, monitor), circuit);
}

/**
 * @brief   Computes bilateral small-signal loop gain and stability margins across a 0 V loop probe.
 * @param[in] circuit   Circuit to simulate; it needs a ground component and a LoopProbe placed in series with the loop.
 * @param[in] settings  Loop probe name and logarithmic frequency sweep settings.
 * @return  Complex loop gain, unwrapped phase, unity-gain and phase crossovers, and margins, or an error, plus any
 *          messages from the backend. Invalid settings and backends without `.stb` are rejected before running.
 */
LoopStabilityRun RunLoopStability(const Circuit &circuit, const LoopStabilitySettings &settings) {
    if (const std::optional<std::string> error =
            FindProblem(circuit, CheckLoopStabilitySettings(circuit, settings), AnalysisKind::LOOP_STABILITY)) {
        return {std::unexpected(*error), {}};
    }
    return AttachStructuralDiagnostics(GetBackend().RunLoopStability(circuit, settings), circuit);
}

} // namespace Core
