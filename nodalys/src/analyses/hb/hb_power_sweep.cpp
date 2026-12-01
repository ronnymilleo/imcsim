/**
 * @file    hb_power_sweep.cpp
 * @brief   Harmonic balance power sweep: steps the available power into port 1 and solves each step from the last.
 * @details Port 1 is driven by a Norton source behind its reference impedance, whose current at the fundamental is
 *          \f$2 a_1 / \sqrt{Z_{01}}\f$ for an incident peak power wave \f$a_1\f$; every port is terminated by its
 *          reference impedance. Only that current changes from one power to the next, so each balance starts Newton
 *          from the solution of the power before it (continuation), and a step Newton cannot take at once is split
 *          into smaller ones. That is what lets the points far past compression converge, where Newton from the DC
 *          bias would not.
 */

#include "analyses/analyses.h"

#include "analyses/common/circuit_ports.h"
#include "analyses/hb/hb_power_measures.h"
#include "analyses/hb/hb_setup.h"
#include "analyses/hb/hb_solve.h"
#include "analyses/hb/hb_workspace.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <expected>
#include <format>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Nodalys {

namespace {

/// Halvings a step between two powers may take before the sweep gives up at the power it was going to.
constexpr int MAX_STEP_HALVINGS = 8;
/// Share of the step between two powers within which the incident wave counts as having reached the next power.
constexpr double STEP_END_SHARE = 1e-12;

/**
 * @struct  PortTap
 * @brief   Where the voltage of a port is read, and the square root of its reference conductance.
 */
struct PortTap {
    int PosUnknown = -1; ///< Unknown of the positive terminal, or -1 on ground.
    int NegUnknown = -1; ///< Unknown of the negative terminal, or -1 on ground.
    double SqrtConductance = 0.0;
};

/**
 * @struct  SweepDrive
 * @brief   The excitation the sweep scales and the ports it reads.
 */
struct SweepDrive {
    std::vector<double> CircuitRhs; ///< The excitation of the sources of the circuit, which stays.
    std::vector<double> UnitRhs;    ///< The excitation of the source of port 1 for an incident wave of 1.
    PortTap Input;
    PortTap Output;
};

/**
 * @struct  SweepPlan
 * @brief   What a checked sweep runs with: the samples of the period, the powers and the ports sorted by number.
 */
struct SweepPlan {
    std::size_t SampleCount = 0;
    std::vector<double> Powers;
    std::vector<CircuitPort> Ports;
};

/**
 * @struct  SweepContext
 * @brief   What every stage of the sweep reads: the balance, the devices by role, the drive and the settings.
 */
struct SweepContext {
    HbWorkspace &Ws;
    const PartitionedCircuit &Partitioned;
    const SweepDrive &Drive;
    const PowerSweepConfig &Config;
    const ConvergenceOptions &Options;
};

PortTap MakePortTap(const CompiledCircuit &compiled, const CircuitPort &port) {
    return {.PosUnknown = compiled.System->NodeIndex(port.Node),
            .NegUnknown = compiled.System->NodeIndex(port.NegativeNode),
            .SqrtConductance = std::sqrt(1.0 / port.ReferenceOhms)};
}

/**
 * @brief   Splits the excitation into that of the circuit, which stays, and that of port 1, which the sweep scales.
 * @param[in] ws        Workspace whose excitation holds the sources of the circuit only.
 * @param[in] compiled  The circuit, for the unknowns of the ports.
 * @param[in] ports     The ports sorted by number; the first is the input and the second the output.
 */
SweepDrive
MakeSweepDrive(const HbWorkspace &ws, const CompiledCircuit &compiled, const std::vector<CircuitPort> &ports) {
    SweepDrive drive{.CircuitRhs = ws.BaseRhsHarmonics,
                     .UnitRhs = std::vector<double>(ws.BaseRhsHarmonics.size(), 0.0),
                     .Input = MakePortTap(compiled, ports[0]),
                     .Output = MakePortTap(compiled, ports[1])};
    // The Norton current of a unit wave, on the cosine of the fundamental, so a1 is real and sets the zero of phase
    const double norton_current = 2.0 * drive.Input.SqrtConductance;
    constexpr int FUNDAMENTAL_COSINE_SLOT = 1;
    if (drive.Input.PosUnknown >= 0) {
        drive.UnitRhs[ws.Index(drive.Input.PosUnknown, FUNDAMENTAL_COSINE_SLOT)] += norton_current;
    }
    if (drive.Input.NegUnknown >= 0) {
        drive.UnitRhs[ws.Index(drive.Input.NegUnknown, FUNDAMENTAL_COSINE_SLOT)] -= norton_current;
    }
    return drive;
}

/**
 * @brief   Sets the excitation of the balance to the sources of the circuit plus port 1 at an incident wave.
 */
void SetIncidentWave(HbWorkspace &ws, const SweepDrive &drive, const double incident) {
    for (std::size_t index = 0; index < ws.BaseRhsHarmonics.size(); ++index) {
        ws.BaseRhsHarmonics[index] = drive.CircuitRhs[index] + incident * drive.UnitRhs[index];
    }
}

/**
 * @brief   The peak phasor of a port voltage at the fundamental, \f$X_1 = a_1 - j b_1\f$.
 */
std::complex<double> ReadFundamental(const HbWorkspace &ws, const std::vector<double> &x_hb, const PortTap &tap) {
    const auto read = [&](const int unknown, const int slot) {
        return unknown < 0 ? 0.0 : x_hb[ws.Index(unknown, slot)];
    };
    const double cosine = read(tap.PosUnknown, 1) - read(tap.NegUnknown, 1);
    const double sine = read(tap.PosUnknown, 2) - read(tap.NegUnknown, 2);
    return {cosine, -sine};
}

/**
 * @brief   The DC current that enters the first terminal of a source.
 * @details A voltage source reads its branch unknown; a current source is its own waveform, whose mean over the
 *          period is its DC part.
 */
double FindDcCurrent(const HbWorkspace &ws, const IndependentSourceDevice &source, const std::vector<double> &x_dc) {
    if (source.IsVoltageSource()) {
        return source.TerminalCurrent(0, x_dc);
    }
    const auto &current_source = static_cast<const CurrentSourceDevice &>(source);
    const double period = 2.0 * std::numbers::pi / ws.Omega0;
    double sum = 0.0;
    for (std::size_t m = 0; m < ws.SampleCount; ++m) {
        sum +=
            current_source.SamplePeriodicCurrent(0,
                                                 static_cast<double>(m) * period / static_cast<double>(ws.SampleCount));
    }
    return sum / static_cast<double>(ws.SampleCount);
}

/**
 * @brief   The DC power the independent sources of the circuit deliver, \f$-\sum V_{\text{dc}} I_{\text{dc}}\f$.
 * @details Only the DC parts count, which is the whole power of a DC supply; the source of port 1 is not a device of
 *          the circuit, so it is not counted.
 */
double MeasureSupplyPowerWatts(const SweepContext &context, const std::vector<double> &x_hb) {
    const HbWorkspace &ws = context.Ws;
    std::vector<double> x_dc(static_cast<std::size_t>(ws.UnknownCount));
    for (int u = 0; u < ws.UnknownCount; ++u) {
        x_dc[static_cast<std::size_t>(u)] = x_hb[ws.Index(u, 0)];
    }
    const auto node_dc = [&x_dc](const int unknown) {
        return unknown < 0 ? 0.0 : x_dc[static_cast<std::size_t>(unknown)];
    };
    double delivered = 0.0;
    for (const IndependentSourceDevice *source : context.Partitioned.Sources) {
        const double voltage = node_dc(source->GetNodeA()) - node_dc(source->GetNodeB());
        delivered -= voltage * FindDcCurrent(ws, *source, x_dc);
    }
    return delivered;
}

/**
 * @brief   Measures one point from the solved balance: the waves at the ports, the DC power and the figures from them.
 */
PowerSweepPoint MeasurePoint(const SweepContext &context,
                             const std::vector<double> &x_hb,
                             const double incident,
                             const std::optional<double> previous_phase_degrees) {
    const PortTap &output = context.Drive.Output;
    // With only its termination outside, port 2 has I = -V / Z0 into the circuit, so b2 = V2 / sqrt(Z0)
    const std::complex<double> transmitted = ReadFundamental(context.Ws, x_hb, output) * output.SqrtConductance;
    return MeasurePowerSweepPoint({.Incident = incident,
                                   .Transmitted = transmitted,
                                   .SupplyPowerWatts = MeasureSupplyPowerWatts(context, x_hb),
                                   .PreviousPhaseDegrees = previous_phase_degrees});
}

/**
 * @brief   Solves the first power from the DC bias, with every fallback of a plain harmonic balance.
 */
std::expected<HbSolveOutcome, std::string>
SolveFirstPoint(const SweepContext &context, const double incident, std::vector<double> &x_hb) {
    SetIncidentWave(context.Ws, context.Drive, incident);
    return SolveHarmonicBalance(context.Ws, context.Partitioned, context.Config.Balance, context.Options, x_hb);
}

/**
 * @brief   Solves the balance at the excitation set from the state in `x_hb`: directly for a linear circuit, by
 *          Newton from the state otherwise.
 */
HbSolveOutcome SolveFromState(const SweepContext &context, std::vector<double> &x_hb) {
    if (context.Partitioned.NonlinearDevices.empty()) {
        return {.Converged = SolveLinearCircuit(context.Ws, x_hb), .Iterations = 1, .Strategy = "linear"};
    }
    return ContinueHarmonicBalance(context.Ws, context.Options, x_hb);
}

/**
 * @brief   Takes the incident wave from the power solved to the next one, from the solution in `x_hb`.
 * @details The whole step is tried first; when Newton does not converge, the step is halved and the state restored,
 *          and each step that converges is kept, until the next power is reached or the step is 2^-8 of the whole.
 * @return  The iterations of all the steps, or why the next power was not reached.
 */
std::expected<HbSolveOutcome, std::string>
RampIncidentWave(const SweepContext &context, const double from, const double to, std::vector<double> &x_hb) {
    const double min_step = (to - from) / static_cast<double>(1 << MAX_STEP_HALVINGS);
    double reached = from;
    double step = to - from;
    int iterations = 0;
    std::vector<double> backup;
    while (to - reached > STEP_END_SHARE * (to - from)) {
        const double next = std::min(to, reached + step);
        SetIncidentWave(context.Ws, context.Drive, next);
        backup = x_hb;
        const HbSolveOutcome stage = SolveFromState(context, x_hb);
        if (context.Ws.IsStopped) {
            return std::unexpected("The harmonic balance was stopped before it converged");
        }
        if (stage.Converged) {
            iterations += stage.Iterations;
            reached = next;
            continue;
        }
        x_hb = std::move(backup);
        step /= 2.0;
        if (step < min_step) {
            return std::unexpected("Harmonic balance did not converge, even in smaller steps from the power before");
        }
    }
    return HbSolveOutcome{.Converged = true, .Iterations = iterations, .Strategy = "continuation"};
}

/**
 * @brief   Asks the stop callback once, between two powers, so a sweep of a linear circuit, which never runs Newton,
 *          stops as well.
 */
bool IsStopRequested(HbWorkspace &ws) {
    if (!ws.IsStopped && ws.ShouldStop && ws.ShouldStop()) {
        ws.IsStopped = true;
    }
    return ws.IsStopped;
}

/**
 * @brief   Measures the point of a solved power, adds it to the sweep and hands it to the callback of each point.
 */
void AddPoint(const SweepContext &context,
              const std::vector<double> &x_hb,
              const double incident,
              const int iterations,
              PowerSweepResult &result) {
    const std::optional<double> previous_phase =
        result.Points.empty() ? std::nullopt : std::optional(result.Points.back().PhaseDegrees);
    PowerSweepPoint point = MeasurePoint(context, x_hb, incident, previous_phase);
    point.Iterations = iterations;
    result.Points.push_back(point);
    if (context.Config.OnPoint) {
        context.Config.OnPoint(point);
    }
}

/**
 * @brief   Marks a sweep that was stopped as not complete, with a warning that says where.
 * @return  Nothing, or the reason a sweep stopped before its first point has none.
 */
std::expected<void, std::string> MarkStop(const HbWorkspace &ws, PowerSweepResult &result) {
    if (!ws.IsStopped) {
        return {};
    }
    if (result.Points.empty()) {
        return std::unexpected("The power sweep was stopped before its first point converged");
    }
    result.IsComplete = false;
    result.Warnings.push_back(
        std::format("The power sweep was stopped after {:.2f} dBm", result.Points.back().InputPowerDbm));
    return {};
}

/**
 * @brief   Solves the balance at each power, each from the last, and adds a point for each one that converges.
 * @details A power that does not converge, or a stop, ends the sweep with the points made until then and a warning.
 * @return  Nothing, or the reason the first power has no point, which leaves the sweep with none.
 */
std::expected<void, std::string>
RunSweep(const SweepContext &context, const std::vector<double> &powers, PowerSweepResult &result) {
    std::vector<double> x_hb;
    double solved_incident = 0.0;
    for (const double power_dbm : powers) {
        if (IsStopRequested(context.Ws)) {
            break;
        }
        const double incident = FindIncidentWave(DbmToWatts(power_dbm));
        const std::expected<HbSolveOutcome, std::string> outcome =
            result.Points.empty() ? SolveFirstPoint(context, incident, x_hb)
                                  : RampIncidentWave(context, solved_incident, incident, x_hb);
        if (!outcome) {
            if (result.Points.empty()) {
                return std::unexpected(outcome.error());
            }
            result.IsComplete = false;
            if (!context.Ws.IsStopped) {
                result.Warnings.push_back(
                    std::format("{} at {:.2f} dBm; the sweep ends at the power before", outcome.error(), power_dbm));
            }
            break;
        }
        solved_incident = incident;
        AddPoint(context, x_hb, incident, outcome->Iterations, result);
    }
    return MarkStop(context.Ws, result);
}

/**
 * @brief   Checks the ports and the devices of the circuit for a sweep.
 * @return  The ports sorted by number, at least two, or why the circuit cannot be swept.
 */
std::expected<std::vector<CircuitPort>, std::string> ValidateSweepCircuit(const CompiledCircuit &compiled,
                                                                          const PowerSweepConfig &config) {
    std::expected<std::vector<CircuitPort>, std::string> ports =
        ValidatePorts(config.Ports.empty() ? compiled.Ports : config.Ports, compiled.CircuitNodeCount);
    if (!ports) {
        return ports;
    }
    if (ports->size() < 2) {
        return std::unexpected("The power sweep needs two ports: port 1 at the input, which it drives, and port 2 at "
                               "the output, which it loads");
    }
    if (const std::expected<void, std::string> devices = ValidateDevices(compiled, config.Balance); !devices) {
        return std::unexpected(devices.error());
    }
    return ports;
}

/**
 * @brief   Checks the sample count, the range of powers and the circuit, and keeps what the sweep runs with.
 * @return  The plan of the sweep, or the first reason it cannot run.
 */
std::expected<SweepPlan, std::string> PlanSweep(const CompiledCircuit &compiled, const PowerSweepConfig &config) {
    std::expected<std::size_t, std::string> sample_count = ValidateAndResolveSampleCount(config.Balance);
    if (!sample_count) {
        return std::unexpected(sample_count.error());
    }
    std::expected<std::vector<double>, std::string> powers =
        ListSweepPowers(config.StartPowerDbm, config.StopPowerDbm, config.StepPowerDbm);
    if (!powers) {
        return std::unexpected(powers.error());
    }
    std::expected<std::vector<CircuitPort>, std::string> ports = ValidateSweepCircuit(compiled, config);
    if (!ports) {
        return std::unexpected(ports.error());
    }
    return SweepPlan{.SampleCount = *sample_count, .Powers = std::move(*powers), .Ports = std::move(*ports)};
}

/**
 * @brief   Refuses a balance too large for the dense Jacobian, and warns about sharp edges and a slow system.
 */
std::expected<void, std::string> CheckBalance(const CompiledCircuit &compiled,
                                              const PowerSweepConfig &config,
                                              const std::size_t sample_count,
                                              std::vector<std::string> &warnings) {
    if (std::optional<std::string> warning = FindSharpEdgeWarning(compiled, config.Balance, sample_count)) {
        warnings.push_back(std::move(*warning));
    }
    return ValidateSystemSize(compiled.System->GetSize(), config.Balance.Harmonics, warnings);
}

/**
 * @brief   A sweep with no point yet, at the fundamental and between the reference impedances of ports 1 and 2.
 */
PowerSweepResult MakeSweepResult(const PowerSweepConfig &config, const std::vector<CircuitPort> &ports) {
    return {.FundamentalFrequency = config.Balance.FundamentalFrequency,
            .InputReferenceOhms = ports[0].ReferenceOhms,
            .OutputReferenceOhms = ports[1].ReferenceOhms,
            .Points = {},
            .OneDecibelCompression = std::nullopt,
            .Warnings = {},
            .IsComplete = true};
}

/**
 * @brief   Finds the 1 dB compression point of the sweep and adds what makes it doubtful or missing to the warnings.
 */
void AddCompression(PowerSweepResult &result) {
    result.OneDecibelCompression = FindOneDecibelCompression(result.Points);
    for (std::string &warning :
         ListCompressionWarnings(result.Points, result.OneDecibelCompression.has_value(), result.IsComplete)) {
        result.Warnings.push_back(std::move(warning));
    }
}

/**
 * @brief   Reports the size and the outcome of the sweep, and its warnings, to the diagnostic log.
 */
void ReportSweep(const PowerSweepResult &result, const HbWorkspace &ws, std::vector<DiagnosticMessage> &messages) {
    int iterations = 0;
    for (const PowerSweepPoint &point : result.Points) {
        iterations += point.Iterations;
    }
    messages.push_back({std::format("nodalys: harmonic balance power sweep ({} harmonics, {} samples) solved {} powers "
                                    "in {} iterations",
                                    ws.Harmonics,
                                    ws.SampleCount,
                                    result.Points.size(),
                                    iterations),
                        false});
    for (const std::string &warning : result.Warnings) {
        messages.push_back({warning, true});
    }
}

} // namespace

/**
 * @brief   Sweeps the available power into port 1 of a two-port and solves a harmonic balance at each power.
 * @details Port 1 is the input and port 2 the output; every port is terminated by its reference impedance for the
 *          sweep and the terminations are taken out again at the end. The input power is the power available from
 *          the source of port 1, the output power the one the fundamental delivers into port 2, and the supply power
 *          the DC power of the independent sources of the circuit.
 * @param[in,out] compiled  Compiled circuit, which receives the terminations of the ports while the sweep runs.
 * @param[in]     config    The balance, the ports, the range of powers and the callback of each point.
 * @param[in]     options   Newton-Raphson tolerances and homotopy parameters.
 * @param[out]    messages  Optional diagnostic log receiving the convergence summary and the warnings.
 * @return  The points and the 1 dB compression point, or why the sweep could not start or its first power has no
 *          solution. A sweep stopped or failing later keeps its points, with IsComplete false and a warning.
 */
std::expected<PowerSweepResult, std::string>
ComputeHarmonicBalancePowerSweep(CompiledCircuit &compiled,
                                 const PowerSweepConfig &config,
                                 const ConvergenceOptions &options,
                                 std::vector<DiagnosticMessage> *messages) {
    const std::expected<SweepPlan, std::string> plan = PlanSweep(compiled, config);
    if (!plan) {
        return std::unexpected(plan.error());
    }

    // The terminations stay in the circuit until the end of the sweep
    const DeviceRestoreGuard restore_guard = AddPortTerminations(compiled, plan->Ports);
    const PartitionedCircuit partitioned = PartitionDevices(compiled);
    PowerSweepResult result = MakeSweepResult(config, plan->Ports);
    if (const std::expected<void, std::string> size =
            CheckBalance(compiled, config, plan->SampleCount, result.Warnings);
        !size) {
        return std::unexpected(size.error());
    }

    HbWorkspace ws = MakeHbWorkspace(compiled, config.Balance, plan->SampleCount);
    AssembleLinearAndExcitation(ws, partitioned, 1.0 / config.Balance.FundamentalFrequency);
    const SweepDrive drive = MakeSweepDrive(ws, compiled, plan->Ports);
    const SweepContext context{.Ws = ws,
                               .Partitioned = partitioned,
                               .Drive = drive,
                               .Config = config,
                               .Options = options};
    if (const std::expected<void, std::string> sweep = RunSweep(context, plan->Powers, result); !sweep) {
        return std::unexpected(sweep.error());
    }
    AddCompression(result);
    if (messages != nullptr) {
        ReportSweep(result, ws, *messages);
    }
    return result;
}

} // namespace Nodalys
