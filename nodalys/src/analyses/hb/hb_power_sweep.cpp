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
#include "analyses/hb/hb_continuation.h"
#include "analyses/hb/hb_power_measures.h"
#include "analyses/hb/hb_setup.h"
#include "analyses/hb/hb_solve.h"
#include "analyses/hb/hb_two_port.h"
#include "analyses/hb/hb_workspace.h"
#include <complex>
#include <cstddef>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Nodalys {

namespace {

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
    const PortDrive &Drive;
    const PowerSweepConfig &Config;
    const ConvergenceOptions &Options;
};

/**
 * @brief   Measures one point from the solved balance: the waves at the ports, the DC power and the figures from them.
 */
PowerSweepPoint MeasurePoint(const SweepContext &context,
                             const std::vector<double> &x_hb,
                             const double incident,
                             const std::optional<double> previous_phase_degrees) {
    const PortTap &output = context.Drive.Output;
    const double supply_watts = MeasureSupplyPowerWatts(context.Ws, context.Partitioned, x_hb);
    // With only its termination outside, port 2 has I = -V / Z0 into the circuit, so b2 = V2 / sqrt(Z0)
    if (context.Config.Balance.SecondTone.has_value()) {
        const auto read_wave = [&](const int m1, const int m2) {
            return ReadMixingProduct(context.Ws, x_hb, output, {.Tone1Order = m1, .Tone2Order = m2})
                 * output.SqrtConductance;
        };
        return MeasureTwoTonePowerSweepPoint({.Incident = incident,
                                              .Tone1Transmitted = read_wave(1, 0),
                                              .Tone2Transmitted = read_wave(0, 1),
                                              .Im3LowTransmitted = read_wave(2, -1),
                                              .Im3HighTransmitted = read_wave(-1, 2),
                                              .SupplyPowerWatts = supply_watts,
                                              .PreviousPhaseDegrees = previous_phase_degrees});
    }
    const std::complex<double> transmitted = ReadFundamental(context.Ws, x_hb, output) * output.SqrtConductance;
    return MeasurePowerSweepPoint({.Incident = incident,
                                   .Transmitted = transmitted,
                                   .SupplyPowerWatts = supply_watts,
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
 * @brief   Takes the incident wave from the power solved to the next one, from the solution in `x_hb`, in smaller steps
 *          when Newton cannot take it at once.
 * @return  The iterations of all the steps, or why the next power was not reached.
 */
std::expected<HbSolveOutcome, std::string>
RampIncidentWave(const SweepContext &context, const double from, const double to, std::vector<double> &x_hb) {
    const HbContinuation continuation{.Ws = context.Ws, .Partitioned = context.Partitioned, .Options = context.Options};
    return RampExcitation(
        continuation,
        [&context, from, to](const double share) {
            SetIncidentWave(context.Ws, context.Drive, from + share * (to - from));
        },
        x_hb);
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
 * @brief   Checks the sample count, the range of powers and the circuit, and keeps what the sweep runs with.
 * @return  The plan of the sweep, or the first reason it cannot run.
 */
std::expected<SweepPlan, std::string> PlanSweep(const CompiledCircuit &compiled, const PowerSweepConfig &config) {
    std::expected<std::size_t, std::string> sample_count = ValidateSweepBalance(config.Balance, "power sweep", true);
    if (!sample_count) {
        return std::unexpected(sample_count.error());
    }
    std::expected<std::vector<double>, std::string> powers =
        ListSweepPowers(config.StartPowerDbm, config.StopPowerDbm, config.StepPowerDbm);
    if (!powers) {
        return std::unexpected(powers.error());
    }
    std::expected<std::vector<CircuitPort>, std::string> ports =
        ValidateTwoPortCircuit(compiled, config.Ports, config.Balance, "power sweep");
    if (!ports) {
        return std::unexpected(ports.error());
    }
    return SweepPlan{.SampleCount = *sample_count, .Powers = std::move(*powers), .Ports = std::move(*ports)};
}

/**
 * @brief   A sweep with no point yet, at the fundamental and between the reference impedances of ports 1 and 2.
 */
PowerSweepResult MakeSweepResult(const PowerSweepConfig &config, const std::vector<CircuitPort> &ports) {
    return {.FundamentalFrequency = config.Balance.FundamentalFrequency,
            .SecondToneFrequency =
                config.Balance.SecondTone ? std::optional<double>(config.Balance.SecondTone->Frequency) : std::nullopt,
            .InputReferenceOhms = ports[0].ReferenceOhms,
            .OutputReferenceOhms = ports[1].ReferenceOhms,
            .Points = {},
            .OneDecibelCompression = std::nullopt,
            .ThirdOrderIntercept = std::nullopt,
            .Warnings = {},
            .IsComplete = true};
}

/**
 * @brief   Finds the 1 dB compression and (for two tones) IP3 points, adding any diagnostic warnings.
 */
void AddCompression(PowerSweepResult &result) {
    result.OneDecibelCompression = FindOneDecibelCompression(result.Points);
    for (std::string &warning :
         ListCompressionWarnings(result.Points, result.OneDecibelCompression.has_value(), result.IsComplete)) {
        result.Warnings.push_back(std::move(warning));
    }
    if (!result.SecondToneFrequency.has_value()) {
        return;
    }
    result.ThirdOrderIntercept = FindThirdOrderIntercept(result.Points);
    for (std::string &warning :
         ListInterceptWarnings(result.Points, result.ThirdOrderIntercept.has_value(), result.IsComplete)) {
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
    const char *basis_kind = result.SecondToneFrequency.has_value() ? "two-tone products" : "harmonics";
    messages.push_back({std::format("nodalys: harmonic balance power sweep ({} {}, {} samples) solved {} powers "
                                    "in {} iterations",
                                    ws.Harmonics,
                                    basis_kind,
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
            CheckBalance(compiled, config.Balance, plan->SampleCount, result.Warnings);
        !size) {
        return std::unexpected(size.error());
    }

    HbWorkspace ws = MakeHbWorkspace(compiled, config.Balance, plan->SampleCount);
    AssembleLinearAndExcitation(ws, partitioned, config.Balance);
    const PortDrive drive = MakePortDrive(ws, compiled, plan->Ports);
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
