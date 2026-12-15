/**
 * @file    simulation_backend.h
 * @brief   The seam between the simulator and the program that solves a circuit, and what each backend can run.
 * @details A backend runs a circuit that has already been checked and returns the results of one analysis. What does
 *          not depend on the solver, such as the checks of the settings, the stepped parameter and the truth table,
 *          stays in simulator.h and calls the backend in use.
 */

#ifndef IMCSIM_SIMULATION_BACKEND_H
#define IMCSIM_SIMULATION_BACKEND_H

#include "circuit/circuit.h"
#include "simulation/analysis_settings.h"
#include "simulation/run_control.h"
#include "simulation/simulation_results.h"
#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace Core {

/**
 * @enum    AnalysisKind
 * @brief   The analyses imcsim runs.
 */
enum class AnalysisKind {
    OPERATING_POINT,
    TRANSIENT,
    AC_SWEEP,
    DC_SWEEP,
    NOISE,
    TRANSFER_FUNCTION,
    SENSITIVITY,
    AC_SENSITIVITY,
    POLE_ZERO,
    S_PARAMETERS,
    TRUTH_TABLE,
    HARMONIC_BALANCE,
    LOOP_STABILITY
};

/**
 * @struct  SParameterLimits
 * @brief   What a backend asks of an S-parameter analysis, beyond what every backend asks.
 * @details Each limit comes with the reason shown to the user when a circuit or a setting runs into it, so the checks
 *          that run before the backend name no engine. The defaults are no limit at all.
 */
struct SParameterLimits {
    std::size_t MinPorts = 1; ///< Fewest ports the backend runs with.
    /// Why it needs that many, as a sentence without a period, such as "ngspice needs at least two S-parameter ports".
    std::string MinPortsReason;
    int MinLinearPoints = 2;           ///< Fewest points of a linear sweep the backend gives all of.
    std::string MinLinearPointsReason; ///< Why it needs that many, as a sentence without a period.
};

/**
 * @struct  BackendCapabilities
 * @brief   What a backend can simulate.
 * @details The truth table is not listed: it runs an operating point for each combination, so it needs only that.
 */
struct BackendCapabilities {
    std::set<AnalysisKind> Analyses;
    bool SupportsConcurrentRuns = false; ///< Whether the backend can run independent simulations concurrently.
    /// Parts the backend cannot simulate, each with the reason shown to the user.
    std::map<ComponentType, std::string> UnsupportedParts;
    /// Parts the backend cannot simulate in one analysis only, each with the reason shown to the user.
    std::map<AnalysisKind, std::map<ComponentType, std::string>> UnsupportedPartsByAnalysis;
    /// Analyses the backend cannot run on a circuit that has nodesets, each with the reason shown to the user.
    std::map<AnalysisKind, std::string> UnsupportedWithNodesets;
    /// Why the backend cannot simulate at a temperature other than the default one, or none when it can.
    std::optional<std::string> TemperatureUnsupported;
    SParameterLimits SParameters; ///< What the backend asks of the ports and of the sweep of an S-parameter analysis.
    /// Finds why the backend cannot simulate one part in one analysis when that depends on what the part holds, such
    /// as the expression of a behavioral source, which names functions the backend may not have, or the text of a
    /// block kept as SPICE text, which the circuit holds the definition of; empty when the backend has no such limit.
    /// It returns the reason, written for the user, or no value when the part is fine.
    std::function<std::optional<std::string>(const Circuit &circuit, const Component &part, AnalysisKind kind)>
        FindPartProblem;
};

/**
 * @struct  RunMonitor
 * @brief   What the caller of a transient or a sweep watches while it goes on, and how it can stop it.
 * @details A backend that runs the analysis in stretches reads the stop request and reports the progress between
 *          stretches, and hands over what it has made as it goes: the new points of a transient, or the sweep made so
 *          far of an AC or DC run, which replaces the previous partial result. With neither set, the run goes from
 *          start to end in one piece. A live run is paced against the clock, LivePace simulated seconds to
 * the second, holds while the RunControl pauses it, and applies the changes the caller sends through the RunControl
 * between stretches. A backend that cannot split the run ignores the monitor.
 */
struct RunMonitor {
    /// Where to look for a stop request and to report the share of the stop time reached, or null.
    RunControl *Control = nullptr;
    /// Receives the points made since the last call, from the worker thread, or empty.
    std::function<void(Transient)> OnChunk;
    /// Receives the AC sweep made so far, from the worker thread; each call replaces the previous partial result.
    std::function<void(ACSweep)> OnAcChunk;
    /// Receives the DC sweep made so far, from the worker thread; each call replaces the previous partial result.
    std::function<void(DCSweep)> OnDcChunk;
    /// Simulated seconds a live run covers per second of the clock, or 0 to run as fast as the backend goes.
    double LivePace = 0.0;
    /// Simulated seconds of every chunk of a run that is not live, or 0 to size them by the wall time they take. A test
    /// sets it to cut a run at known instants, which the wall time would otherwise decide.
    double FixedChunkSeconds = 0.0;
};

/**
 * @struct  PointMonitor
 * @brief   What the caller of a harmonic balance power sweep or load-pull watches while it goes on, and how it can stop
 *          it.
 * @details The run looks for a stop request between its Newton iterations and its points, and hands over each point as
 *          soon as it converges, from the worker thread.
 */
template <typename Point>
struct PointMonitor {
    RunControl *Control = nullptr; ///< Where to look for a stop request, or null.
    /// Receives each point of the run as it converges, from the worker thread, or empty.
    std::function<void(Point)> OnPoint;
};

/// Watches a power sweep, which hands over a point per input power.
using PowerSweepMonitor = PointMonitor<PowerSweepPoint>;
/// Watches a load-pull, which hands over a point per load.
using LoadPullMonitor = PointMonitor<LoadPullPoint>;

/**
 * @class   SimulationBackend
 * @brief   A program that solves circuits, such as ngspice.
 * @details Every Run method takes a circuit and settings the simulator has checked, and a circuit whose parts the
 *          backend supports (see FindUnsupported()). A run reports its failures in its result and never throws.
 */
class SimulationBackend {
public:
    virtual ~SimulationBackend() = default;

    /**
     * @brief   Names the backend in the messages that say what it cannot run.
     * @return  A short name, such as "ngspice".
     */
    virtual std::string_view GetName() const = 0;
    /**
     * @brief   Tells which analyses the backend runs and which parts it cannot simulate.
     * @return  The capabilities, each unsupported part with the reason shown to the user.
     * @note    The editor asks every frame while a run goes on in the worker, so it must be safe to call from any
     *          thread.
     */
    virtual const BackendCapabilities &GetCapabilities() const = 0;

    /**
     * @brief   Computes the DC operating point of a circuit.
     * @param[in] circuit              Circuit to simulate, already checked.
     * @param[in] temperature_celsius  Temperature of the run in degrees Celsius, or none for the default one.
     * @param[in] allow_warm_restart   True lets a backend with a kept model reuse it and warm-start from the previous
     *                                 solution; only a single interactive run asks, never a batch draw. A backend
     *                                 without a kept model ignores it.
     * @return  The node voltages and currents or an error, plus the messages of the backend.
     */
    virtual OperatingPointRun RunOperatingPoint(const Circuit &circuit,
                                                const std::optional<double> &temperature_celsius,
                                                bool allow_warm_restart) = 0;
    /**
     * @brief   Simulates how the node voltages and currents of a circuit change over time.
     * @param[in] circuit              Circuit to simulate, already checked.
     * @param[in] settings             Stop time and time step, already checked.
     * @param[in] temperature_celsius  Temperature of the run in degrees Celsius, or none for the default one.
     * @param[in] monitor              Where to look for a stop request and report progress, and who receives the points
     *                                 as they are made; a backend that cannot split the run ignores it.
     * @param[in] allow_warm_restart   True lets a backend with a kept model reuse it and seed from the previous
     *                                 solution; only a single interactive run asks, never a batch draw. A backend
     *                                 without a kept model ignores it.
     * @return  The values at every time point or an error, plus the messages of the backend. A run that was stopped
     *          returns the points made until then, with IsComplete false.
     */
    virtual TransientRun RunTransient(const Circuit &circuit,
                                      const TransientSettings &settings,
                                      const std::optional<double> &temperature_celsius,
                                      const RunMonitor &monitor,
                                      bool allow_warm_restart = false) = 0;
    /**
     * @brief   Sweeps the small-signal response of a circuit across frequency.
     * @param[in] circuit              Circuit to simulate, already checked.
     * @param[in] settings             Frequency range and points per decade, already checked.
     * @param[in] temperature_celsius  Temperature of the run in degrees Celsius, or none for the default one.
     * @param[in] monitor              Where to look for a stop request and report progress, and who receives the sweep
     *                                 made so far; a backend that cannot split the run ignores it.
     * @param[in] allow_warm_restart   True lets a backend with a kept model reuse it and seed from the previous
     *                                 solution; only a single interactive run asks, never a batch draw. A backend
     *                                 without a kept model ignores it.
     * @return  The magnitude and phase of every node and current at every frequency or an error, plus the messages of
     *          the backend. A run that was stopped returns the points made until then, with IsComplete false.
     */
    virtual ACSweepRun RunACSweep(const Circuit &circuit,
                                  const ACSweepSettings &settings,
                                  const std::optional<double> &temperature_celsius,
                                  const RunMonitor &monitor,
                                  bool allow_warm_restart) = 0;
    /**
     * @brief   Sweeps a source through a range of DC values and finds the operating point at each one.
     * @param[in] circuit              Circuit to simulate, already checked.
     * @param[in] settings             Swept source and range, and optionally a second source stepped once per curve.
     * @param[in] temperature_celsius  Temperature of the run in degrees Celsius, or none for the default one.
     * @param[in] monitor              Where to look for a stop request and report progress, and who receives the sweep
     *                                 made so far; a backend that cannot split the run ignores it.
     * @param[in] allow_warm_restart   True lets a backend with a kept model reuse it and seed from the previous
     *                                 solution; only a single interactive run asks, never a batch draw. A backend
     *                                 without a kept model ignores it.
     * @return  The node voltages and currents along the sweep, one curve per stepped value, or an error, plus the
     *          messages of the backend. A run that was stopped returns the curves made until then, with IsComplete
     *          false and the last curve possibly partial.
     */
    virtual DCSweepRun RunDCSweep(const Circuit &circuit,
                                  const DCSweepSettings &settings,
                                  const std::optional<double> &temperature_celsius,
                                  const RunMonitor &monitor,
                                  bool allow_warm_restart) = 0;
    /**
     * @brief   Computes the noise of a circuit at a node across frequency, and refers it to an input source.
     * @param[in] circuit   Circuit to simulate, already checked.
     * @param[in] settings  Output node, input source and frequency range, already checked.
     * @return  The output and input-referred noise densities, their totals and the share of every part, or an error,
     *          plus the messages of the backend.
     */
    virtual NoiseRun RunNoise(const Circuit &circuit, const NoiseSettings &settings) = 0;
    /**
     * @brief   Finds the small-signal DC transfer function from an input source to an output, with both impedances.
     * @param[in] circuit   Circuit to simulate, already checked.
     * @param[in] settings  Output node and input source, already checked.
     * @return  The DC gain, the input impedance and the output impedance, or an error, plus the messages of the
     *          backend.
     */
    virtual TransferFunctionRun RunTransferFunction(const Circuit &circuit,
                                                    const TransferFunctionSettings &settings) = 0;
    /**
     * @brief   Finds how much the DC voltage of a node changes with the value of each part of the circuit.
     * @param[in] circuit   Circuit to simulate, already checked.
     * @param[in] settings  Output node, already checked.
     * @return  The sensitivity of every part with a value, or an error, plus the messages of the backend.
     */
    virtual SensitivityRun RunSensitivity(const Circuit &circuit, const SensitivitySettings &settings) = 0;
    /**
     * @brief   Finds the poles and zeros of the transfer function from an input source to the voltage of a node.
     * @param[in] circuit   Circuit to simulate, already checked.
     * @param[in] settings  Output node and input source, already checked.
     * @return  The poles and zeros, or an error, plus the messages of the backend.
     */
    virtual PoleZeroRun RunPoleZero(const Circuit &circuit, const PoleZeroSettings &settings) = 0;
    /**
     * @brief   Measures the scattering matrix of the ports of a circuit across frequency.
     * @param[in] circuit   Circuit to simulate, already checked: its ports are numbered 1 to N and
     *                      are as many as the backend asks for (see SParameterLimits).
     * @param[in] settings  Frequency range and points, already checked.
     * @return  The matrix at every frequency or an error, plus the messages of the backend.
     */
    virtual SParametersRun RunSParameters(const Circuit &circuit, const SParameterSettings &settings) = 0;

    virtual ACSensitivityRun RunACSensitivity(const Circuit &circuit, const ACSensitivitySettings &settings);

    virtual HarmonicBalanceRun
    RunHarmonicBalance(const Circuit &circuit, const HarmonicBalanceSettings &settings, RunControl *control);

    virtual PowerSweepRun RunHarmonicBalancePowerSweep(const Circuit &circuit,
                                                       const HarmonicBalanceSettings &settings,
                                                       const PowerSweepMonitor &monitor);

    virtual LoadPullRun RunHarmonicBalanceLoadPull(const Circuit &circuit,
                                                   const HarmonicBalanceSettings &settings,
                                                   const LoadPullMonitor &monitor);

    virtual LoopStabilityRun RunLoopStability(const Circuit &circuit, const LoopStabilitySettings &settings);
};

/// Makes the default backend, the one in use when none was set.
using BackendFactory = std::unique_ptr<SimulationBackend> (*)();

// Backend in use
SimulationBackend &GetBackend();
void SetBackend(std::unique_ptr<SimulationBackend> backend);
void SetDefaultBackendFactory(BackendFactory factory);

// Capabilities
std::string_view GetAnalysisKindName(AnalysisKind kind);
std::optional<std::string>
FindUnsupported(const SimulationBackend &backend, const std::set<ComponentType> &parts, AnalysisKind kind);
std::optional<std::string> FindUnsupported(const SimulationBackend &backend, const Circuit &circuit, AnalysisKind kind);

} // namespace Core

#endif // IMCSIM_SIMULATION_BACKEND_H
