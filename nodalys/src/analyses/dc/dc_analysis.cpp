/**
 * @file    dc_analysis.cpp
 * @brief   DC operating point and DC sweep analysis solvers.
 */

#include "analyses/analyses.h"

#include "analyses/common/analysis_preamble.h"
#include "analyses/common/solution_readout.h"
#include "analyses/common/sweep_stream.h"
#include "devices/sources/independent_sources.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>

namespace Nodalys {

namespace {

/**
 * @struct  SweepRun
 * @brief   What the sweep carries from one point to the next: the solution it continues from, the context of the
 *          solve and the outcome of the last one.
 */
struct SweepRun {
    CompiledCircuit &Compiled;
    const ConvergenceOptions &Options;
    Device *Swept;
    const std::string &SweptName;
    const std::vector<double> &SweptValues;
    std::vector<double> Solution;
    /// Only the first point starts from the nodesets; the others continue from the point before them.
    TimeContext Context;
    NewtonOutcome LastOutcome;
};

/**
 * @struct  SweepPublication
 * @brief   The streaming side of a DC sweep: the result the curves grow in, the monitor watching, and how far the
 *          sweep has got. A stopped sweep keeps the curves made, the last one possibly partial.
 */
struct SweepPublication {
    DcSweepResult &Sweep;
    const RunMonitor &Monitor;
    SweepStream Stream;
    std::size_t TotalPoints = 0;
    std::size_t DonePoints = 0;
    bool IsStopped = false;
};

/**
 * @struct  SweepSources
 * @brief   The devices a DC sweep moves: the swept source, and the stepped one when there is one.
 */
struct SweepSources {
    Device *Swept;
    Device *Stepped; ///< Null when no source is stepped.
};

bool SetSourceValue(Device *device, const double value) {
    if (auto *source = device->AsIndependentSource()) {
        source->SetDcValue(value);
        return true;
    }
    return false;
}

std::string SourceUnit(Device *device) {
    if (const auto *source = device->AsIndependentSource()) {
        return source->IsVoltageSource() ? "V" : "A";
    }
    return "V";
}

std::vector<double> GenerateSweepValues(const double start, const double stop, const double step) {
    std::vector<double> values;
    if (step <= 0.0) {
        values.push_back(start);
        return values;
    }
    const double span = stop - start;
    const double direction = span >= 0.0 ? 1.0 : -1.0;
    const double signed_step = direction * std::abs(step);
    const int count = static_cast<int>(std::floor(std::abs(span) / std::abs(step) + 0.5));
    for (int i = 0; i <= count; ++i) {
        values.push_back(start + i * signed_step);
    }
    return values;
}

void AppendPoint(DcSweepCurve &curve,
                 const std::vector<double> &voltages,
                 const std::vector<ComponentCurrent> &currents) {
    for (std::size_t node = 0; node < voltages.size(); ++node) {
        curve.NodeVoltages[node].push_back(voltages[node]);
    }
    if (curve.Currents.empty()) {
        for (const ComponentCurrent &current : currents) {
            curve.Currents.push_back({current.Name, {}});
        }
    }
    for (std::size_t index = 0; index < currents.size(); ++index) {
        curve.Currents[index].Values.push_back(currents[index].Current);
    }
}

/**
 * @brief   Reports the point just made and streams the sweep made so far.
 * @param[in,out] publication  Streaming state; its done count advances.
 */
void PublishPoint(SweepPublication &publication) {
    ++publication.DonePoints;
    const RunMonitor &monitor = publication.Monitor;
    if (monitor.OnProgress) {
        monitor.OnProgress(static_cast<double>(publication.DonePoints) / static_cast<double>(publication.TotalPoints));
    }
    if (monitor.PostDcChunk && publication.Stream.IsDue(publication.DonePoints)) {
        monitor.PostDcChunk(publication.Sweep);
        publication.Stream.Sent = publication.DonePoints;
        publication.Stream.LastSend = std::chrono::steady_clock::now();
    }
}

/**
 * @brief   Sweeps the swept source across its values, from the point the run is at, and records each solution.
 * @details The curve grows in the result as its points are made, so a streamed partial result carries it; a stop
 *          leaves the curve partial and marks the publication stopped.
 * @param[in,out] run          The sweep; its solution, context and last outcome move on.
 * @param[in,out] publication  Streaming state receiving each point.
 * @param[in]     step_value   Value of the stepped source for this curve, or 0 when none is stepped.
 * @return  The point where no operating point was found, or nothing when the curve ended or was stopped.
 */
std::optional<std::string> SweepCurve(SweepRun &run, SweepPublication &publication, const double step_value) {
    DcSweepCurve curve;
    curve.StepValue = step_value;
    curve.NodeVoltages.resize(static_cast<std::size_t>(run.Compiled.CircuitNodeCount));
    publication.Sweep.Curves.push_back(std::move(curve));
    for (const double swept_value : run.SweptValues) {
        // The stop is honoured before the next point is solved, so the curve keeps exactly the points made
        if (publication.Monitor.ShouldStop && publication.Monitor.ShouldStop()) {
            publication.IsStopped = true;
            return std::nullopt;
        }
        if (!SetSourceValue(run.Swept, swept_value)) {
            return std::format("Nodalys cannot sweep the source {}", run.SweptName);
        }
        run.LastOutcome = SolveNewton(run.Compiled, run.Solution, run.Context, run.Options);
        run.Context.AppliesNodesets = false;
        if (!run.LastOutcome.Converged) {
            return DescribeFailure(
                std::format("Nodalys found no operating point at {} = {}", run.SweptName, swept_value),
                run.LastOutcome);
        }
        AppendPoint(publication.Sweep.Curves.back(),
                    ReadNodeVoltages(run.Compiled, run.Solution),
                    ReadComponentCurrents(run.Compiled, run.Solution));
        PublishPoint(publication);
    }
    return std::nullopt;
}

std::optional<std::string> RunSteppedCurves(SweepRun &run,
                                            SweepPublication &publication,
                                            Device *stepped_device,
                                            const std::vector<double> &step_values) {
    for (const double step_value : step_values) {
        if (stepped_device != nullptr && !SetSourceValue(stepped_device, step_value)) {
            return std::format("Nodalys cannot step the source {}", publication.Sweep.SteppedSource);
        }
        if (const std::optional<std::string> error = SweepCurve(run, publication, step_value)) {
            return error;
        }
        if (publication.IsStopped) {
            return std::nullopt;
        }
    }
    return std::nullopt;
}

/**
 * @brief   Finds the swept and stepped sources of a DC sweep by name.
 * @param[in,out] compiled  Compiled circuit whose devices the sweep moves.
 * @param[in]     settings  Swept source name, and the stepped source name when there is one.
 * @return  The two devices, or the name that was not found.
 */
std::expected<SweepSources, std::string> FindSweepSources(CompiledCircuit &compiled, const DcSweepConfig &settings) {
    const std::expected<Device *, std::string> swept = FindSourceByName(compiled, settings.SweptSource);
    if (!swept) {
        return std::unexpected(swept.error());
    }
    Device *stepped = nullptr;
    if (!settings.SteppedSource.empty()) {
        const std::expected<Device *, std::string> found = FindSourceByName(compiled, settings.SteppedSource);
        if (!found) {
            return std::unexpected(found.error());
        }
        stepped = *found;
    }
    return SweepSources{.Swept = *swept, .Stepped = stepped};
}

/**
 * @brief   Builds the empty result of a DC sweep: its sources, units and the swept values every curve follows.
 * @param[in] settings        Swept source and range, and the stepped source and range when there is one.
 * @param[in] swept           The swept source device, for its unit.
 * @param[in] stepped_device  The stepped source device, or null when none is stepped.
 * @return  The result with its axis and no curves yet, incomplete until the sweep ends.
 */
DcSweepResult MakeDcSweepResult(const DcSweepConfig &settings, Device &swept, Device *stepped_device) {
    return DcSweepResult{.SweptSource = settings.SweptSource,
                         .SweptUnit = SourceUnit(&swept),
                         .SweptValues =
                             GenerateSweepValues(settings.SweptStart, settings.SweptStop, settings.SweptStep),
                         .SteppedSource = stepped_device != nullptr ? settings.SteppedSource : std::string{},
                         .SteppedUnit = stepped_device != nullptr ? SourceUnit(stepped_device) : std::string{},
                         .IsComplete = false};
}

/**
 * @brief   Ends the sweep: a stop keeps the curves made, the last one possibly partial; otherwise the sweep is whole.
 * @param[in,out] sweep        The curves made so far.
 * @param[in]     publication  Streaming state telling whether the monitor stopped the sweep.
 * @param[in]     run          The sweep run, whose last outcome the diagnostics describe.
 * @param[out]    messages     Diagnostic messages collected during the analysis; may be null.
 * @return  The sweep, incomplete when stopped.
 */
std::expected<DcSweepResult, std::string> FinishDcSweep(DcSweepResult &sweep,
                                                        const SweepPublication &publication,
                                                        const SweepRun &run,
                                                        std::vector<DiagnosticMessage> *messages) {
    if (publication.IsStopped) {
        if (messages) {
            messages->push_back(
                {std::format("nodalys: DC sweep stopped after {} points", publication.DonePoints), false});
        }
        return sweep;
    }
    sweep.IsComplete = true;
    DescribeOutcome(run.LastOutcome, "DC sweep", messages);
    return sweep;
}

} // namespace

/**
 * @brief   Computes the DC operating point (`.op`) on a mutable compiled circuit.
 * @param[in,out] compiled  Compiled circuit workspace for this run.
 * @param[in]     options   Newton-Raphson tolerances and convergence controls.
 * @param[out]    messages  Optional sink for convergence diagnostics.
 * @return  DC operating point result, or an error message if Newton-Raphson fails to converge.
 */
std::expected<OperatingPointResult, std::string> ComputeOperatingPoint(CompiledCircuit &compiled,
                                                                       const ConvergenceOptions &options,
                                                                       std::vector<DiagnosticMessage> *messages) {
    std::vector<double> x(static_cast<std::size_t>(compiled.System->GetSize()), 0.0);
    std::vector<NewtonIteration> trace;
    ConvergenceOptions traced = options;
    traced.Trace = &trace;
    const NewtonOutcome outcome = SolveNewton(compiled, x, TimeContext{}, traced);
    if (!outcome.Converged) {
        RecordFailureDiagnostic(outcome, "operating point", messages);
        return std::unexpected(DescribeFailure("Nodalys found no operating point; the circuit may have no DC path to "
                                               "ground or need initial conditions",
                                               outcome));
    }
    DescribeOutcome(outcome, "operating point", messages);
    OperatingPointResult point;
    point.NodeVoltages = ReadNodeVoltages(compiled, x);
    point.Currents = ReadComponentCurrents(compiled, x);
    point.NewtonTrace = std::move(trace);
    return point;
}

/**
 * @brief   Sweeps a source across a range of values, and optionally steps a second one, solving the operating point at
 *          each.
 * @details The points are solved in order, each continuing from the one before; a monitor receives the sweep made so
 *          far and may stop it between points, keeping the curves made until then, the last one possibly partial.
 * @param[in,out] compiled  Compiled circuit with its matrix and devices.
 * @param[in]     settings  Swept source and range, and the stepped source and range when there is one.
 * @param[in]     options   Numerical limits of the solves.
 * @param[out]    messages  Diagnostic messages collected during the analysis; may be null.
 * @param[in]     monitor   Cancellation, progress and partial-result callbacks, or empty for a plain sweep.
 * @param[in]     initial_solution  Solution to seed the first sweep point from, or null to start cold.
 * @return  One curve of node voltages and currents per value of the stepped source, or an error description. A stopped
 *          sweep returns the curves made until then with IsComplete false.
 */
std::expected<DcSweepResult, std::string> ComputeDCSweep(CompiledCircuit &compiled,
                                                         const DcSweepConfig &settings,
                                                         const ConvergenceOptions &options,
                                                         std::vector<DiagnosticMessage> *messages,
                                                         const RunMonitor &monitor,
                                                         const std::vector<double> *initial_solution) {
    const std::expected<SweepSources, std::string> sources = FindSweepSources(compiled, settings);
    if (!sources) {
        return std::unexpected(sources.error());
    }
    DcSweepResult sweep = MakeDcSweepResult(settings, *sources->Swept, sources->Stepped);
    if (sweep.SweptValues.empty()) {
        return std::unexpected("The DC sweep has no points; check its start, stop and step");
    }
    // Without a stepped source there is one curve, which holds the stepped value at zero
    const std::vector<double> step_values =
        sources->Stepped != nullptr
            ? GenerateSweepValues(settings.SteppedStart, settings.SteppedStop, settings.SteppedStep)
            : std::vector<double>{0.0};

    // A kept solution seeds the first point as a continuation; only a cold start reads the nodesets
    const auto size = static_cast<std::size_t>(compiled.System->GetSize());
    const bool is_warm = initial_solution != nullptr && initial_solution->size() == size;
    std::vector<double> x0 = is_warm ? *initial_solution : std::vector<double>(size, 0.0);
    TimeContext start;
    start.AppliesNodesets = !is_warm;
    SweepRun run{compiled, options, sources->Swept, sweep.SweptSource, sweep.SweptValues, std::move(x0), start, {}};
    SweepPublication publication{.Sweep = sweep,
                                 .Monitor = monitor,
                                 .TotalPoints = step_values.size() * sweep.SweptValues.size()};
    if (const std::optional<std::string> error = RunSteppedCurves(run, publication, sources->Stepped, step_values)) {
        RecordFailureDiagnostic(run.LastOutcome, "DC sweep", messages);
        return std::unexpected(*error);
    }
    return FinishDcSweep(sweep, publication, run, messages);
}

} // namespace Nodalys
