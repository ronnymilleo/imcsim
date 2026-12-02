/**
 * @file    hb_load_pull.cpp
 * @brief   Harmonic balance load-pull: steps the load of port 2 over a grid of the Smith chart and solves each load
 * from a neighbour.
 * @details Port 1 is driven at a fixed available power, as in the power sweep. Port 2 keeps the resistor of its
 *          reference impedance, and a frequency stamp adds the difference to the load at the fundamental, so only the
 *          linear part of the balance changes from one load to the next. Each load starts Newton from the solution of a
 *          neighbour of the grid and moves the load from there in smaller steps when Newton cannot take it at once,
 *          which is what lets the loads far from the center converge.
 */

#include "analyses/analyses.h"

#include "analyses/common/circuit_ports.h"
#include "analyses/hb/hb_continuation.h"
#include "analyses/hb/hb_load_pull_grid.h"
#include "analyses/hb/hb_load_pull_measures.h"
#include "analyses/hb/hb_load_termination.h"
#include "analyses/hb/hb_power_measures.h"
#include "analyses/hb/hb_setup.h"
#include "analyses/hb/hb_solve.h"
#include "analyses/hb/hb_two_port.h"
#include "analyses/hb/hb_workspace.h"
#include <cmath>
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
 * @struct  LoadPullPlan
 * @brief   What a checked load-pull runs with: the samples of the period, the loads in the order of the run and the
 *          ports sorted by number.
 */
struct LoadPullPlan {
    std::size_t SampleCount = 0;
    std::vector<LoadPullGridPoint> Grid;
    std::vector<CircuitPort> Ports;
};

/**
 * @struct  LoadPullContext
 * @brief   What every stage of the load-pull reads and the load it moves: the balance, the devices by role, the drive,
 *          the termination of port 2 and the settings.
 */
struct LoadPullContext {
    HbWorkspace &Ws;
    const PartitionedCircuit &Partitioned;
    const PortDrive &Drive;
    LoadTermination &Termination;
    const LoadPullConfig &Config;
    const ConvergenceOptions &Options;
    double Incident = 0.0; ///< \f$a_1\f$ of the input power, which stays for the whole run.
};

/**
 * @struct  LoadPullRun
 * @brief   The state of a run: the solution of each load of the grid, or none for the loads not solved.
 */
struct LoadPullRun {
    std::vector<std::optional<std::vector<double>>> Solutions;
    int FailedCount = 0; ///< Loads that did not converge, or had no neighbour that did.
};

/**
 * @brief   Measures one load from the solved balance: the voltage across it, the DC power and the figures from them.
 */
LoadPullPoint MeasureLoad(const LoadPullContext &context, const std::vector<double> &x_hb) {
    return MeasureLoadPullPoint({.Incident = context.Incident,
                                 .LoadVoltage = ReadFundamental(context.Ws, x_hb, context.Drive.Output),
                                 .LoadReflection = context.Termination.Reflection,
                                 .ReferenceOhms = context.Termination.ReferenceOhms,
                                 .SupplyPowerWatts = MeasureSupplyPowerWatts(context.Ws, context.Partitioned, x_hb)});
}

/**
 * @brief   Solves the first load from the DC bias, with every fallback of a plain harmonic balance.
 */
std::expected<HbSolveOutcome, std::string>
SolveFirstLoad(const LoadPullContext &context, const LoadPullGridPoint &load, std::vector<double> &x_hb) {
    SetLoadReflection(context.Termination, load.Reflection);
    return SolveHarmonicBalance(context.Ws, context.Partitioned, context.Config.Balance, context.Options, x_hb);
}

/**
 * @brief   Moves the load from a solved neighbour to the next load, from the solution of the neighbour in `x_hb`, in
 *          smaller steps when Newton cannot take it at once.
 * @return  The iterations of all the steps, or why the next load was not reached.
 */
std::expected<HbSolveOutcome, std::string> MoveLoad(const LoadPullContext &context,
                                                    const std::complex<double> from,
                                                    const std::complex<double> to,
                                                    std::vector<double> &x_hb) {
    const HbContinuation continuation{.Ws = context.Ws, .Partitioned = context.Partitioned, .Options = context.Options};
    return RampExcitation(
        continuation,
        [&context, from, to](const double share) {
            SetLoadReflection(context.Termination, from + share * (to - from));
        },
        x_hb);
}

/**
 * @brief   Solves one load after the first, from the nearest neighbour solved before it.
 * @return  The solution and the iterations it took, or why it has none.
 */
std::expected<HbSolveOutcome, std::string> SolveNextLoad(const LoadPullContext &context,
                                                         const std::vector<LoadPullGridPoint> &grid,
                                                         const std::size_t index,
                                                         const LoadPullRun &run,
                                                         std::vector<double> &x_hb) {
    for (const std::size_t neighbour : grid[index].EarlierNeighbours) {
        if (const std::optional<std::vector<double>> &solution = run.Solutions[neighbour]) {
            x_hb = *solution;
            return MoveLoad(context, grid[neighbour].Reflection, grid[index].Reflection, x_hb);
        }
    }
    return std::unexpected("No neighbour of the load converged");
}

/**
 * @brief   Measures the point of a solved load, adds it to the result and hands it to the callback of each point.
 */
void AddPoint(const LoadPullContext &context,
              const LoadPullGridPoint &load,
              const std::vector<double> &x_hb,
              const int iterations,
              LoadPullResult &result) {
    LoadPullPoint point = MeasureLoad(context, x_hb);
    point.Row = load.Row;
    point.Column = load.Column;
    point.Iterations = iterations;
    result.Points.push_back(point);
    if (context.Config.OnPoint) {
        context.Config.OnPoint(point);
    }
}

/**
 * @brief   Solves the balance at each load of the grid, each from a solved neighbour, and adds a point for each one
 *          that converges.
 * @details A load that does not converge is left out and the run goes on with the others, which may start from
 *          another neighbour; a stop ends the run with the points made until then.
 * @return  The state of the run, or the reason the first load has no solution, which leaves the load-pull with none.
 */
std::expected<LoadPullRun, std::string>
RunGrid(const LoadPullContext &context, const std::vector<LoadPullGridPoint> &grid, LoadPullResult &result) {
    LoadPullRun run{.Solutions = std::vector<std::optional<std::vector<double>>>(grid.size()), .FailedCount = 0};
    std::vector<double> x_hb;
    for (std::size_t index = 0; index < grid.size(); ++index) {
        if (IsStopRequested(context.Ws)) {
            break;
        }
        const std::expected<HbSolveOutcome, std::string> outcome =
            index == 0 ? SolveFirstLoad(context, grid.front(), x_hb) : SolveNextLoad(context, grid, index, run, x_hb);
        if (context.Ws.IsStopped) {
            break;
        }
        if (!outcome) {
            if (index == 0) {
                return std::unexpected(std::format("{} at the center of the load-pull grid", outcome.error()));
            }
            ++run.FailedCount;
            continue;
        }
        AddPoint(context, grid[index], x_hb, outcome->Iterations, result);
        run.Solutions[index] = x_hb;
    }
    return run;
}

/**
 * @brief   Marks a load-pull that was stopped or left loads out as not complete, with a warning that says how many.
 * @return  Nothing, or the reason a load-pull stopped before its first load has none.
 */
std::expected<void, std::string> MarkIncomplete(const HbWorkspace &ws, const LoadPullRun &run, LoadPullResult &result) {
    if (ws.IsStopped) {
        if (result.Points.empty()) {
            return std::unexpected("The load-pull was stopped before its first load converged");
        }
        result.IsComplete = false;
        result.Warnings.push_back(
            std::format("The load-pull was stopped after {} of its {} loads", result.Points.size(), result.LoadCount));
    }
    if (run.FailedCount > 0) {
        result.IsComplete = false;
        result.Warnings.push_back(std::format("{} of the {} loads did not converge and are left out; the contours "
                                              "leave a gap there",
                                              run.FailedCount,
                                              result.LoadCount));
    }
    return {};
}

/**
 * @brief   Drives port 1 at the input power, solves every load of the grid and marks the load-pull as not complete when
 *          it stopped or left loads out.
 * @return  Nothing, or the reason the load-pull has no point at all.
 */
std::expected<void, std::string>
SolveGrid(const LoadPullContext &context, const std::vector<LoadPullGridPoint> &grid, LoadPullResult &result) {
    SetIncidentWave(context.Ws, context.Drive, context.Incident);
    const std::expected<LoadPullRun, std::string> run = RunGrid(context, grid, result);
    if (!run) {
        return std::unexpected(run.error());
    }
    return MarkIncomplete(context.Ws, *run, result);
}

/**
 * @brief   Checks the sample count, the input power, the grid and the circuit, and keeps what the load-pull runs with.
 * @return  The plan of the load-pull, or the first reason it cannot run.
 */
std::expected<LoadPullPlan, std::string> PlanLoadPull(const CompiledCircuit &compiled, const LoadPullConfig &config) {
    std::expected<std::size_t, std::string> sample_count = ValidateAndResolveSampleCount(config.Balance);
    if (!sample_count) {
        return std::unexpected(sample_count.error());
    }
    if (!std::isfinite(config.InputPowerDbm)) {
        return std::unexpected("The load-pull needs a finite input power");
    }
    std::expected<std::vector<LoadPullGridPoint>, std::string> grid =
        PlanLoadPullGrid(config.GridCenter, config.GridRadius, config.PointsPerSide);
    if (!grid) {
        return std::unexpected(grid.error());
    }
    std::expected<std::vector<CircuitPort>, std::string> ports =
        ValidateTwoPortCircuit(compiled, config.Ports, config.Balance, "load-pull");
    if (!ports) {
        return std::unexpected(ports.error());
    }
    return LoadPullPlan{.SampleCount = *sample_count, .Grid = std::move(*grid), .Ports = std::move(*ports)};
}

/**
 * @brief   A load-pull with no point yet, at the fundamental and the input power, over its grid.
 */
LoadPullResult MakeLoadPullResult(const LoadPullConfig &config, const LoadPullPlan &plan) {
    return {.FundamentalFrequency = config.Balance.FundamentalFrequency,
            .InputPowerDbm = config.InputPowerDbm,
            .InputReferenceOhms = plan.Ports[0].ReferenceOhms,
            .OutputReferenceOhms = plan.Ports[1].ReferenceOhms,
            .GridCenter = config.GridCenter,
            .GridRadius = config.GridRadius,
            .PointsPerSide = config.PointsPerSide,
            .LoadCount = static_cast<int>(plan.Grid.size()),
            .Points = {},
            .Warnings = {},
            .IsComplete = true};
}

/**
 * @brief   The workspace of the balance, with the linear part and the excitation of the circuit, before the load and
 *          the drive of port 1 are added.
 */
HbWorkspace MakeLoadPullWorkspace(const CompiledCircuit &compiled,
                                  const PartitionedCircuit &partitioned,
                                  const LoadPullConfig &config,
                                  const std::size_t sample_count) {
    HbWorkspace ws = MakeHbWorkspace(compiled, config.Balance, sample_count);
    AssembleLinearAndExcitation(ws, partitioned, 1.0 / config.Balance.FundamentalFrequency);
    return ws;
}

/**
 * @brief   The termination of port 2 at the first load of the grid, which the stamp of the load reads.
 */
LoadTermination MakeLoadTermination(const HbWorkspace &ws, const PortDrive &drive, const LoadPullPlan &plan) {
    LoadTermination termination{.Port = drive.Output,
                                .FundamentalOmega = ws.Omega0,
                                .ReferenceOhms = plan.Ports[1].ReferenceOhms,
                                .Reflection = {},
                                .ExtraAdmittance = {}};
    SetLoadReflection(termination, plan.Grid.front().Reflection);
    return termination;
}

/**
 * @brief   Reports the size and the outcome of the load-pull, and its warnings, to the diagnostic log.
 */
void ReportLoadPull(const LoadPullResult &result, const HbWorkspace &ws, std::vector<DiagnosticMessage> &messages) {
    int iterations = 0;
    for (const LoadPullPoint &point : result.Points) {
        iterations += point.Iterations;
    }
    messages.push_back({std::format("nodalys: harmonic balance load-pull ({} harmonics, {} samples) solved {} of {} "
                                    "loads in {} iterations",
                                    ws.Harmonics,
                                    ws.SampleCount,
                                    result.Points.size(),
                                    result.LoadCount,
                                    iterations),
                        false});
    for (const std::string &warning : result.Warnings) {
        messages.push_back({warning, true});
    }
}

} // namespace

/**
 * @brief   Steps the load of port 2 of a two-port over a grid of reflection coefficients and solves a harmonic balance
 *          at each load, with port 1 driven at a fixed available power.
 * @details Every port is terminated by its reference impedance for the load-pull and the terminations are taken out
 *          again at the end; at the fundamental, port 2 sees the load of the grid instead. The output power is the one
 *          the fundamental delivers into the load and the supply power the DC power of the independent sources.
 * @param[in,out] compiled  Compiled circuit, which receives the terminations of the ports while the load-pull runs.
 * @param[in]     config    The balance, the ports, the input power, the grid and the callback of each point.
 * @param[in]     options   Newton-Raphson tolerances and homotopy parameters.
 * @param[out]    messages  Optional diagnostic log receiving the convergence summary and the warnings.
 * @return  The loads that converged, or why the load-pull could not start or its first load has no solution. A
 *          load-pull stopped, or with loads that did not converge, keeps its points, with IsComplete false and a
 *          warning.
 */
std::expected<LoadPullResult, std::string> ComputeHarmonicBalanceLoadPull(CompiledCircuit &compiled,
                                                                          const LoadPullConfig &config,
                                                                          const ConvergenceOptions &options,
                                                                          std::vector<DiagnosticMessage> *messages) {
    const std::expected<LoadPullPlan, std::string> plan = PlanLoadPull(compiled, config);
    if (!plan) {
        return std::unexpected(plan.error());
    }

    // The terminations stay in the circuit until the end of the load-pull
    const DeviceRestoreGuard restore_guard = AddPortTerminations(compiled, plan->Ports);
    const PartitionedCircuit partitioned = PartitionDevices(compiled);
    LoadPullResult result = MakeLoadPullResult(config, *plan);
    if (const std::expected<void, std::string> size =
            CheckBalance(compiled, config.Balance, plan->SampleCount, result.Warnings);
        !size) {
        return std::unexpected(size.error());
    }

    HbWorkspace ws = MakeLoadPullWorkspace(compiled, partitioned, config, plan->SampleCount);
    const PortDrive drive = MakePortDrive(ws, compiled, plan->Ports);
    // The stamp reads the termination at each call, so it moves with the load without being registered again
    LoadTermination termination = MakeLoadTermination(ws, drive, *plan);
    ws.CLin.AddFrequencyStamp(MakeLoadStamp(termination));
    const LoadPullContext context{.Ws = ws,
                                  .Partitioned = partitioned,
                                  .Drive = drive,
                                  .Termination = termination,
                                  .Config = config,
                                  .Options = options,
                                  .Incident = FindIncidentWave(DbmToWatts(config.InputPowerDbm))};

    if (const std::expected<void, std::string> run = SolveGrid(context, plan->Grid, result); !run) {
        return std::unexpected(run.error());
    }
    if (messages != nullptr) {
        ReportLoadPull(result, ws, *messages);
    }
    return result;
}

} // namespace Nodalys
