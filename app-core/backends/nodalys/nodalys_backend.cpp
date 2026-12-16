/**
 * @file    nodalys_backend.cpp
 * @brief   The Nodalys simulation backend, which solves circuits with the clean-room Nodalys solver of imcsim.
 */

#include "backends/nodalys/nodalys_backend.h"

#include "backends/nodalys/compiler.h"
#include "backends/nodalys/nodalys_configs.h"
#include "backends/nodalys/nodalys_monitors.h"
#include "backends/nodalys/nodalys_results.h"
#include "backends/nodalys/nodalys_unsupported_parts.h"
#include "backends/nodalys/session_cache.h"
#include "circuit/components/source.h"
#include "simulation/sensitivity.h"
#include <format>
#include <nodalys/nodalys.h>
#include <utility>

namespace Core {

namespace {

constexpr auto NODALYS_ANALYSES = {AnalysisKind::OPERATING_POINT,
                                   AnalysisKind::TRANSIENT,
                                   AnalysisKind::DC_SWEEP,
                                   AnalysisKind::AC_SWEEP,
                                   AnalysisKind::NOISE,
                                   AnalysisKind::TRANSFER_FUNCTION,
                                   AnalysisKind::SENSITIVITY,
                                   AnalysisKind::AC_SENSITIVITY,
                                   AnalysisKind::POLE_ZERO,
                                   AnalysisKind::S_PARAMETERS,
                                   AnalysisKind::HARMONIC_BALANCE,
                                   AnalysisKind::LOOP_STABILITY};

/**
 * @brief   The integration method of a transient of the circuit.
 * @details A fuse that cuts an inductor makes the trapezoidal rule ring for ever, so the netlist for ngspice asks for
 *          Gear when the user leaves the method to the program, and Nodalys follows it.
 */
Nodalys::IntegrationMethod ToNodalysMethod(const Circuit &circuit) {
    switch (circuit.GetSolverOptions().Method) {
    case IntegrationMethod::TRAPEZOIDAL:
        return Nodalys::IntegrationMethod::TRAPEZOIDAL;
    case IntegrationMethod::GEAR:
        return Nodalys::IntegrationMethod::GEAR2;
    case IntegrationMethod::DEFAULT:
    default:
        return (circuit.HasFuse() || circuit.HasThyristor()) ? Nodalys::IntegrationMethod::GEAR2
                                                             : Nodalys::IntegrationMethod::TRAPEZOIDAL;
    }
}

/**
 * @brief   The kept model of the calling thread's cold runs, one per thread so concurrent batch draws share nothing.
 * @details A batch draw reuses the model its thread compiled for a previous draw, applying the new values without
 *          recompiling; every draw starts cold, so its answer never depends on which draws ran before it on that
 *          thread. The netlist carries every compile-relevant figure of every part, so a draw that changes only
 *          values reuses the model, while one that changes a parameter rebuilds it and never runs stale. The cache
 *          dies with its thread, which a batch team's workers do when the batch ends.
 */
NodalysSessionCache &ColdSessionCache() {
    thread_local NodalysSessionCache cache;
    return cache;
}

/**
 * @brief   Compiles a circuit, runs one Nodalys analysis on it and turns the result into the one of imcsim.
 * @details Every analysis goes the same way, so a compile failure, the messages of the engine and its failures read
 *          alike whatever the analysis.
 * @param[in] circuit              Circuit to simulate.
 * @param[in] compute              Runs the analysis on the compiled circuit, filling the messages it is handed.
 * @param[in] convert              Turns the result of Nodalys into the result of imcsim, or into the reason it has
 *                                 none.
 * @param[in] temperature_celsius  Simulation temperature in degrees Celsius, or none for the nominal 27 C.
 */
template <typename Run, typename Compute, typename Convert>
Run RunOnNodalys(const Circuit &circuit,
                 Compute compute,
                 Convert convert,
                 const std::optional<double> &temperature_celsius = std::nullopt) {
    Run run;
    std::vector<std::string> compile_warnings;
    std::expected<Nodalys::Circuit, std::string> compiled = CompileCircuit(circuit, &compile_warnings);
    if (!compiled) {
        run.Result = std::unexpected(std::format("Nodalys cannot simulate this circuit: {}", compiled.error()));
        return run;
    }
    for (std::string &warning : compile_warnings) {
        run.Messages.push_back({std::move(warning), false});
    }
    ApplyRunTemperature(*compiled, circuit, temperature_celsius);
    std::vector<Nodalys::DiagnosticMessage> messages;
    auto result = compute(*compiled, &messages);
    for (Nodalys::DiagnosticMessage &message : messages) {
        run.Messages.push_back({std::move(message.Text), message.IsError});
    }
    if (!result) {
        run.Result = std::unexpected(std::move(result.error()));
        return run;
    }
    run.Result = convert(std::move(*result));
    return run;
}

} // namespace

/**
 * @brief   Sets up what Nodalys runs and the parts it cannot simulate, each with the reason shown to the user.
 */
NodalysBackend::NodalysBackend() {
    m_Capabilities.Analyses = NODALYS_ANALYSES;
    m_Capabilities.SupportsConcurrentRuns = true;
    AddNodalysUnsupportedParts(m_Capabilities);
}

/**
 * @brief   Names the backend in the messages that say what it cannot run.
 * @return  "Nodalys".
 */
std::string_view NodalysBackend::GetName() const {
    return "Nodalys";
}

/**
 * @brief   Tells which analyses Nodalys runs and which parts it cannot simulate; set once, so safe from any thread.
 * @return  The capabilities.
 */
const BackendCapabilities &NodalysBackend::GetCapabilities() const {
    return m_Capabilities;
}

/**
 * @brief   How many cold runs of the calling thread reused its kept model instead of recompiling.
 * @return  The reuse count of this thread's cold-run cache; a batch team's workers keep their own, which die with them.
 */
std::size_t NodalysBackend::GetColdReuseCount() const {
    return ColdSessionCache().GetReuseCount();
}

/**
 * @brief   How many cold runs of the calling thread compiled a new model.
 * @return  The rebuild count of this thread's cold-run cache; a serial Monte Carlo analysis of N runs rebuilds once.
 */
std::size_t NodalysBackend::GetColdRebuildCount() const {
    return ColdSessionCache().GetRebuildCount();
}

/**
 * @brief   Computes the DC operating point of a circuit.
 * @param[in] circuit              Circuit to simulate, already checked.
 * @param[in] temperature_celsius  Simulation temperature in degrees Celsius, or none for 27 C.
 * @param[in] allow_warm_restart   True reuses the backend's kept model and warm-starts, which only a single
 *                                 interactive run asks; false reuses the calling thread's kept model cold, so batch
 *                                 draws skip recompiling without depending on the order they run in.
 * @return  The node voltages and currents or an error, plus the messages of Nodalys.
 */
OperatingPointRun NodalysBackend::RunOperatingPoint(const Circuit &circuit,
                                                    const std::optional<double> &temperature_celsius,
                                                    bool allow_warm_restart) {
    return RunOnCachedSession<OperatingPointRun>(
        circuit,
        temperature_celsius,
        allow_warm_restart ? m_SessionCache : ColdSessionCache(),
        [options = ToConvergenceOptions(circuit)](Nodalys::LiveSession &kept,
                                                  std::vector<Nodalys::DiagnosticMessage> *messages) {
            return kept.ComputeOperatingPoint(options, messages);
        },
        [&circuit](Nodalys::OperatingPointResult result) { return ToOperatingPoint(circuit, std::move(result)); },
        allow_warm_restart);
}

/**
 * @brief   Simulates how the node voltages and currents of a circuit change over time.
 * @param[in] circuit              Circuit to simulate, already checked.
 * @param[in] settings             Stop time, time step and optional random seed.
 * @param[in] temperature_celsius  Simulation temperature in degrees Celsius, or none for 27 C.
 * @param[in] monitor              Stop request, progress, chunks, live changes and pace of the run.
 * @param[in] allow_warm_restart   True reuses the backend's kept model and warm-starts, which only a single
 *                                 interactive run asks; false reuses the calling thread's kept model cold, so batch
 *                                 draws skip recompiling without depending on the order they run in.
 * @return  The voltages and currents at every time point or an error, plus the messages of Nodalys.
 */
TransientRun NodalysBackend::RunTransient(const Circuit &circuit,
                                          const TransientSettings &settings,
                                          const std::optional<double> &temperature_celsius,
                                          const RunMonitor &monitor,
                                          bool allow_warm_restart) {
    const Nodalys::TransientConfig config{.StopTime = settings.StopTime,
                                          .TimeStep = settings.TimeStep,
                                          .MaxStep = settings.TimeStep,
                                          .Method = ToNodalysMethod(circuit),
                                          .Seed = settings.Seed};
    const bool has_initial_conditions = circuit.HasInitialConditions();
    LivePacer live_pacer;
    const Nodalys::RunMonitor nodalys_monitor = ToNodalysMonitor(monitor, live_pacer, circuit);
    return RunOnCachedSession<TransientRun>(
        circuit,
        temperature_celsius,
        allow_warm_restart ? m_SessionCache : ColdSessionCache(),
        [&config, has_initial_conditions, &nodalys_monitor, options = ToConvergenceOptions(circuit)](
            Nodalys::LiveSession &kept,
            std::vector<Nodalys::DiagnosticMessage> *messages) {
            return kept.ComputeTransient(config, has_initial_conditions, nodalys_monitor, options, messages);
        },
        [&circuit, has_initial_conditions](Nodalys::TransientResult result) {
            return ToFinishedTransient(circuit, std::move(result), has_initial_conditions);
        },
        allow_warm_restart);
}

/**
 * @brief   Sweeps a source through a range of DC values, once per value of a second stepped source if there is one.
 * @param[in] circuit              Circuit to simulate, already checked.
 * @param[in] settings             Swept source and range, and the stepped one.
 * @param[in] temperature_celsius  Simulation temperature in degrees Celsius, or none for 27 C.
 * @param[in] monitor              Stop request, progress and the sweep made so far, streamed between points.
 * @param[in] allow_warm_restart   True reuses the backend's kept model and warm-starts, which only a single
 *                                 interactive run asks; false reuses the calling thread's kept model cold, so batch
 *                                 draws skip recompiling without depending on the order they run in.
 * @return  One curve per stepped value or an error, plus the messages of Nodalys. A stopped run returns the curves
 *          made until then, with IsComplete false.
 */
DCSweepRun NodalysBackend::RunDCSweep(const Circuit &circuit,
                                      const DCSweepSettings &settings,
                                      const std::optional<double> &temperature_celsius,
                                      const RunMonitor &monitor,
                                      bool allow_warm_restart) {
    const Nodalys::DcSweepConfig config = ToDcSweepConfig(settings);
    const Nodalys::RunMonitor sweep_monitor = ToSweepMonitor(monitor, circuit.GetNodeCount());
    return RunOnCachedSession<DCSweepRun>(
        circuit,
        temperature_celsius,
        allow_warm_restart ? m_SessionCache : ColdSessionCache(),
        [&config, &sweep_monitor, options = ToConvergenceOptions(circuit)](
            Nodalys::LiveSession &kept,
            std::vector<Nodalys::DiagnosticMessage> *messages) {
            return kept.ComputeDCSweep(config, options, messages, sweep_monitor);
        },
        [node_count = circuit.GetNodeCount()](Nodalys::DcSweepResult result) {
            return ToDCSweep(std::move(result), node_count);
        },
        allow_warm_restart);
}

/**
 * @brief   Sweeps the small-signal response of a circuit across frequency.
 * @param[in] circuit              Circuit to simulate, already checked.
 * @param[in] settings             Frequency range and points per decade.
 * @param[in] temperature_celsius  Simulation temperature in degrees Celsius, or none for 27 C.
 * @param[in] monitor              Stop request, progress and the sweep made so far, streamed in frequency order.
 * @param[in] allow_warm_restart   True reuses the backend's kept model and warm-starts, which only a single
 *                                 interactive run asks; false reuses the calling thread's kept model cold, so batch
 *                                 draws skip recompiling without depending on the order they run in.
 * @return  The magnitude and phase of every node and current or an error, plus the messages of Nodalys. A stopped run
 *          returns the points made until then, with IsComplete false.
 */
ACSweepRun NodalysBackend::RunACSweep(const Circuit &circuit,
                                      const ACSweepSettings &settings,
                                      const std::optional<double> &temperature_celsius,
                                      const RunMonitor &monitor,
                                      bool allow_warm_restart) {
    const Nodalys::AcSweepConfig config{.StartFrequency = settings.StartFrequency,
                                        .StopFrequency = settings.StopFrequency,
                                        .PointsPerDecade = settings.PointsPerDecade};
    const Nodalys::RunMonitor sweep_monitor = ToSweepMonitor(monitor, circuit.GetNodeCount());
    return RunOnCachedSession<ACSweepRun>(
        circuit,
        temperature_celsius,
        allow_warm_restart ? m_SessionCache : ColdSessionCache(),
        [&config, &sweep_monitor, options = ToConvergenceOptions(circuit)](
            Nodalys::LiveSession &kept,
            std::vector<Nodalys::DiagnosticMessage> *messages) {
            return kept.ComputeACSweep(config, options, messages, sweep_monitor);
        },
        [node_count = circuit.GetNodeCount()](Nodalys::AcSweepResult result) {
            return ToACSweep(std::move(result), node_count);
        },
        allow_warm_restart);
}

/**
 * @brief   Computes the noise at a node across frequency and refers it to an input source.
 * @param[in] circuit   Circuit to simulate, already checked.
 * @param[in] settings  Output node, input source and frequency range.
 * @return  The densities, totals and the share of each part or an error, plus the messages of Nodalys.
 */
NoiseRun NodalysBackend::RunNoise(const Circuit &circuit, const NoiseSettings &settings) {
    const Nodalys::NoiseConfig config{.OutputPositiveNode = settings.OutputNode,
                                      .OutputNegativeNode = 0,
                                      .InputSource = settings.InputSource,
                                      .StartFrequency = settings.StartFrequency,
                                      .StopFrequency = settings.StopFrequency,
                                      .PointsPerDecade = settings.PointsPerDecade};
    return RunOnNodalys<NoiseRun>(
        circuit,
        [&config, options = ToConvergenceOptions(circuit)](const Nodalys::Circuit &compiled,
                                                           std::vector<Nodalys::DiagnosticMessage> *messages) {
            return Nodalys::ComputeNoise(compiled, config, options, messages);
        },
        [](Nodalys::NoiseResult result) { return ToNoise(std::move(result)); });
}

/**
 * @brief   Computes the small-signal DC gain from a source to a node and the input and output resistances.
 * @param[in] circuit   Circuit to simulate, already checked.
 * @param[in] settings  Input source and output node.
 * @return  The gain and resistances or an error, plus the messages of Nodalys.
 */
TransferFunctionRun NodalysBackend::RunTransferFunction(const Circuit &circuit,
                                                        const TransferFunctionSettings &settings) {
    const Nodalys::TransferFunctionConfig config{.InputSource = settings.InputSource,
                                                 .OutputPositiveNode = settings.OutputNode,
                                                 .OutputNegativeNode = 0};
    return RunOnNodalys<TransferFunctionRun>(
        circuit,
        [&config, options = ToConvergenceOptions(circuit)](const Nodalys::Circuit &compiled,
                                                           std::vector<Nodalys::DiagnosticMessage> *messages) {
            return Nodalys::ComputeTransferFunction(compiled, config, options, messages);
        },
        [](Nodalys::TransferFunctionResult result) { return ToTransferFunction(std::move(result)); });
}

/**
 * @brief   Finds how much the DC voltage of a node changes with the value of each part.
 * @param[in] circuit   Circuit to simulate.
 * @param[in] settings  Output node.
 * @return  The sensitivity of each part, or an error.
 */
SensitivityRun NodalysBackend::RunSensitivity(const Circuit &circuit, const SensitivitySettings &settings) {
    const Nodalys::SensitivityConfig config{.OutputPositiveNode = settings.OutputNode, .OutputNegativeNode = 0};
    return RunOnNodalys<SensitivityRun>(
        circuit,
        [&config, options = ToConvergenceOptions(circuit)](const Nodalys::Circuit &compiled,
                                                           std::vector<Nodalys::DiagnosticMessage> *messages) {
            return Nodalys::ComputeSensitivity(compiled, config, options, messages);
        },
        [&circuit, &settings](Nodalys::SensitivityResult result) {
            return BuildSensitivity(circuit, settings.OutputNode, result.Vectors);
        });
}

/**
 * @brief   Finds how much the response of a node to an AC source changes with the value of each part.
 * @param[in] circuit   Circuit to simulate.
 * @param[in] settings  Output node, AC input source and frequency range.
 * @return  The figures of each part at every frequency, or an error.
 */
ACSensitivityRun NodalysBackend::RunACSensitivity(const Circuit &circuit, const ACSensitivitySettings &settings) {
    const Nodalys::AcSensitivityConfig config{.OutputPositiveNode = settings.OutputNode,
                                              .OutputNegativeNode = 0,
                                              .InputSource = settings.InputSource,
                                              .StartFrequency = settings.StartFrequency,
                                              .StopFrequency = settings.StopFrequency,
                                              .PointsPerDecade = settings.PointsPerDecade};
    return RunOnNodalys<ACSensitivityRun>(
        circuit,
        [&config, options = ToConvergenceOptions(circuit)](const Nodalys::Circuit &compiled,
                                                           std::vector<Nodalys::DiagnosticMessage> *messages) {
            return Nodalys::ComputeAcSensitivity(compiled, config, options, messages);
        },
        [&circuit, &settings](Nodalys::AcSensitivityResult result) {
            return ToACSensitivity(circuit, settings, std::move(result));
        });
}

/**
 * @brief   Finds the poles and zeros of the transfer function from an input source to a node voltage.
 * @param[in] circuit   Circuit to simulate.
 * @param[in] settings  Output node and input source.
 * @return  The poles and zeros, or an error, also when the solver found none at all.
 */
PoleZeroRun NodalysBackend::RunPoleZero(const Circuit &circuit, const PoleZeroSettings &settings) {
    const Nodalys::PoleZeroConfig config{.OutputNode = settings.OutputNode,
                                         .InputSource = settings.InputSource,
                                         .FindPoles = true,
                                         .FindZeros = true};
    return RunOnNodalys<PoleZeroRun>(
        circuit,
        [&config, options = ToConvergenceOptions(circuit)](const Nodalys::Circuit &compiled,
                                                           std::vector<Nodalys::DiagnosticMessage> *messages) {
            return Nodalys::ComputePoleZero(compiled, config, options, messages);
        },
        [&circuit, &settings](const Nodalys::PoleZeroResult &result) { return ToPoleZero(circuit, settings, result); });
}

/**
 * @brief   Measures the scattering matrix of the ports of a circuit across frequency.
 * @param[in] circuit   Circuit to simulate.
 * @param[in] settings  Frequency range and points.
 * @return  The S-parameter matrix at each frequency, or an error.
 */
SParametersRun NodalysBackend::RunSParameters(const Circuit &circuit, const SParameterSettings &settings) {
    const Nodalys::SParameterConfig config{
        .SweepType = settings.IsLogarithmic ? Nodalys::FrequencySweepType::DECADE : Nodalys::FrequencySweepType::LINEAR,
        .StartFrequency = settings.StartFrequency,
        .StopFrequency = settings.StopFrequency,
        .Points = settings.IsLogarithmic ? settings.PointsPerDecade : settings.LinearPoints,
        .Ports = ToNodalysPorts(circuit)};
    return RunOnNodalys<SParametersRun>(
        circuit,
        [&config, options = ToConvergenceOptions(circuit)](const Nodalys::Circuit &compiled,
                                                           std::vector<Nodalys::DiagnosticMessage> *messages) {
            return Nodalys::ComputeSParameters(compiled, config, options, messages);
        },
        [](Nodalys::SParameterResult result) { return ToSParameters(std::move(result)); });
}

/**
 * @brief   Finds the periodic steady state of a circuit at a fundamental and its harmonics.
 * @param[in]     circuit   Circuit to simulate, already checked.
 * @param[in]     settings  Fundamental frequency, harmonic count and sample count.
 * @param[in,out] control   Where the run looks for a stop request between its Newton iterations, or null.
 * @return  The spectra and one-cycle waveforms or an error, plus the messages of Nodalys.
 */
HarmonicBalanceRun NodalysBackend::RunHarmonicBalance(const Circuit &circuit,
                                                      const HarmonicBalanceSettings &settings,
                                                      RunControl *control) {
    const Nodalys::HarmonicBalanceConfig config = ToHarmonicBalanceConfig(settings, control);
    return RunOnNodalys<HarmonicBalanceRun>(
        circuit,
        [&config, options = ToConvergenceOptions(circuit)](const Nodalys::Circuit &compiled,
                                                           std::vector<Nodalys::DiagnosticMessage> *messages) {
            return Nodalys::ComputeHarmonicBalance(compiled, config, options, messages);
        },
        [&settings, node_count = circuit.GetNodeCount()](Nodalys::HarmonicBalanceResult result) {
            return ToHarmonicBalance(settings, std::move(result), node_count);
        });
}

/**
 * @brief   Sweeps the available power into port 1 of a two-port and solves a harmonic balance at each power.
 * @param[in] circuit   Circuit to simulate, already checked: port 1 is its input and port 2 its output.
 * @param[in] settings  Fundamental frequency, harmonic count, sample count and the range of powers.
 * @param[in] monitor   Where the sweep looks for a stop request, between its iterations and its powers, and who
 *                      receives each point as it converges.
 * @return  The response at each power and the 1 dB compression point or an error, plus the messages of Nodalys.
 */
PowerSweepRun NodalysBackend::RunHarmonicBalancePowerSweep(const Circuit &circuit,
                                                           const HarmonicBalanceSettings &settings,
                                                           const PowerSweepMonitor &monitor) {
    const Nodalys::PowerSweepConfig config = ToPowerSweepConfig(circuit, settings, monitor);
    return RunOnNodalys<PowerSweepRun>(
        circuit,
        [&config, options = ToConvergenceOptions(circuit)](const Nodalys::Circuit &compiled,
                                                           std::vector<Nodalys::DiagnosticMessage> *messages) {
            return Nodalys::ComputeHarmonicBalancePowerSweep(compiled, config, options, messages);
        },
        [](const Nodalys::PowerSweepResult &result) { return ToPowerSweep(result); });
}

/**
 * @brief   Pulls the load of port 2 of a two-port over the Smith chart and solves a harmonic balance at each load.
 * @param[in] circuit   Circuit to simulate, already checked: port 1 is its input and port 2 its output.
 * @param[in] settings  Fundamental frequency, harmonic count, sample count, input power and grid of loads.
 * @param[in] monitor   Where the load-pull looks for a stop request, between its iterations and its loads, and who
 *                      receives each point as it converges.
 * @return  The response at each load that converged or an error, plus the messages of Nodalys.
 */
LoadPullRun NodalysBackend::RunHarmonicBalanceLoadPull(const Circuit &circuit,
                                                       const HarmonicBalanceSettings &settings,
                                                       const LoadPullMonitor &monitor) {
    const Nodalys::LoadPullConfig config = ToLoadPullConfig(circuit, settings, monitor);
    return RunOnNodalys<LoadPullRun>(
        circuit,
        [&config, options = ToConvergenceOptions(circuit)](const Nodalys::Circuit &compiled,
                                                           std::vector<Nodalys::DiagnosticMessage> *messages) {
            return Nodalys::ComputeHarmonicBalanceLoadPull(compiled, config, options, messages);
        },
        [](const Nodalys::LoadPullResult &result) { return ToLoadPull(result); });
}

/**
 * @brief   Measures bilateral small-signal loop gain and stability margins across a 0 V loop probe.
 * @param[in] circuit   Circuit to simulate, already checked.
 * @param[in] settings  Loop probe and frequency range.
 * @return  The loop gain, unwrapped phase and margins or an error, plus the messages of Nodalys.
 */
LoopStabilityRun NodalysBackend::RunLoopStability(const Circuit &circuit, const LoopStabilitySettings &settings) {
    const Nodalys::LoopStabilityConfig config{.ProbeSource = settings.Probe,
                                              .StartFrequency = settings.StartFrequency,
                                              .StopFrequency = settings.StopFrequency,
                                              .PointsPerDecade = settings.PointsPerDecade,
                                              .SweepType = Nodalys::FrequencySweepType::DECADE};
    return RunOnNodalys<LoopStabilityRun>(
        circuit,
        [&config, options = ToConvergenceOptions(circuit)](const Nodalys::Circuit &compiled,
                                                           std::vector<Nodalys::DiagnosticMessage> *messages) {
            return Nodalys::ComputeLoopStability(compiled, config, options, messages);
        },
        [](Nodalys::LoopStabilityResult result) { return ToLoopStability(std::move(result)); });
}

} // namespace Core
