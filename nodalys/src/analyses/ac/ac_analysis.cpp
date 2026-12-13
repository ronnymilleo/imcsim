/**
 * @file    ac_analysis.cpp
 * @brief   Small-signal AC frequency response analysis solver.
 */

#include "analyses/analyses.h"

#include "analyses/common/analysis_preamble.h"
#include "analyses/common/frequency_sweep.h"
#include "devices/device.h"
#include "parallel/parallel_batch.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstddef>
#include <format>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

namespace Nodalys {

namespace {

constexpr double MIN_MAGNITUDE = 1e-15;
constexpr double RAD_TO_DEG = 180.0 / std::numbers::pi;

/**
 * @struct  AcWorkspace
 * @brief   Per-worker factorization state: each frequency solve refactorizes the complex LU, so workers share no cache.
 */
struct AcWorkspace {
    MnaSystem Dc;
    MnaSystem Reactive;
    std::vector<std::complex<double>> Solution;
};

AcSweepResult MakeSweepResult(const CompiledCircuit &compiled, std::vector<double> frequencies) {
    AcSweepResult result;
    result.Frequencies = std::move(frequencies);

    const std::size_t point_count = result.Frequencies.size();
    result.NodeMagnitudesDecibels.resize(static_cast<std::size_t>(compiled.CircuitNodeCount));
    result.NodePhasesDegrees.resize(static_cast<std::size_t>(compiled.CircuitNodeCount));
    for (int node = 1; node < compiled.CircuitNodeCount; ++node) {
        result.NodeMagnitudesDecibels[static_cast<std::size_t>(node)].resize(point_count);
        result.NodePhasesDegrees[static_cast<std::size_t>(node)].resize(point_count);
    }
    result.CurrentMagnitudesDecibels.resize(compiled.Currents.size());
    result.CurrentPhasesDegrees.resize(compiled.Currents.size());
    for (std::size_t index = 0; index < compiled.Currents.size(); ++index) {
        result.CurrentMagnitudesDecibels[index].Name = compiled.Currents[index].Name;
        result.CurrentMagnitudesDecibels[index].Values.resize(point_count);
        result.CurrentPhasesDegrees[index].Name = compiled.Currents[index].Name;
        result.CurrentPhasesDegrees[index].Values.resize(point_count);
    }
    return result;
}

void WriteNodeResponses(AcSweepResult &result,
                        const CompiledCircuit &compiled,
                        const std::vector<std::complex<double>> &x_ac,
                        const std::size_t point) {
    for (int node = 1; node < compiled.CircuitNodeCount; ++node) {
        const int unknown = compiled.System->NodeIndex(node);
        const std::complex<double> v =
            unknown < 0 ? std::complex<double>{0.0, 0.0} : x_ac[static_cast<std::size_t>(unknown)];
        const double mag_db = 20.0 * std::log10(std::max(std::abs(v), MIN_MAGNITUDE));
        const double phase_deg = std::arg(v) * RAD_TO_DEG;
        result.NodeMagnitudesDecibels[static_cast<std::size_t>(node)][point] = mag_db;
        result.NodePhasesDegrees[static_cast<std::size_t>(node)][point] = phase_deg;
    }
}

void WriteCurrentResponses(AcSweepResult &result,
                           const CompiledCircuit &compiled,
                           const std::vector<double> &x_dc,
                           const std::vector<std::complex<double>> &x_ac,
                           const double omega,
                           const std::size_t point) {
    for (std::size_t index = 0; index < compiled.Currents.size(); ++index) {
        std::complex<double> current{0.0, 0.0};
        for (const CurrentContribution &contribution : compiled.Currents[index].Contributions) {
            current += contribution.Element->AcTerminalCurrent(contribution.Terminal, x_dc, x_ac, omega);
        }
        const double mag_db = 20.0 * std::log10(std::max(std::abs(current), MIN_MAGNITUDE));
        const double phase_deg = std::arg(current) * RAD_TO_DEG;
        result.CurrentMagnitudesDecibels[index].Values[point] = mag_db;
        result.CurrentPhasesDegrees[index].Values[point] = phase_deg;
    }
}

/**
 * @brief   Maps each frequency index to the worker that owns it under the runner's static partition.
 * @details Every worker then touches only its own workspace, so the workspaces need no locking.
 * @param[in] count  Number of frequency points.
 * @param[in] team   Number of workers in the team.
 * @return  A vector of size `count` whose entry `i` is the index of the worker that owns frequency `i`.
 */
std::vector<std::size_t> MakeWorkerOf(const std::size_t count, const std::size_t team) {
    std::vector<std::size_t> worker_of(count);
    for (std::size_t worker = 0; worker < team; ++worker) {
        const BatchRange range = GetBatchRange(count, team, worker);
        for (std::size_t index = range.Begin; index < range.End; ++index) {
            worker_of[index] = worker;
        }
    }
    return worker_of;
}

/**
 * @brief   Solves every frequency of the sweep on a worker team, writing the responses by frequency index.
 * @details Each worker owns a deep copy of the DC and reactive systems, so the complex LU cache is never shared; the
 *          devices are read-only during the sweep and stay shared. A singular matrix is recorded per frequency and the
 *          lowest failing index is returned, which is the one a serial sweep hits first. The remaining frequencies
 *          still run so that lowest index is found even when a later worker fails first.
 * @param[in]     compiled     Compiled circuit whose devices and node layout the readout uses.
 * @param[in]     reactive     Reactive system linearized at the operating point.
 * @param[in]     x_dc         Operating point the sweep is linearized around.
 * @param[in,out] result       Pre-sized sweep result whose value vectors are filled by frequency index.
 * @param[in]     max_threads  Upper bound on the worker team, or 0 for the hardware concurrency.
 * @return  The lowest frequency index whose matrix was singular, or nothing when every frequency solved.
 */
std::optional<std::size_t> SweepFrequencies(const CompiledCircuit &compiled,
                                            const MnaSystem &reactive,
                                            const std::vector<double> &x_dc,
                                            AcSweepResult &result,
                                            const std::size_t max_threads) {
    const std::size_t point_count = result.Frequencies.size();
    const std::size_t team = GetBatchThreadCount(point_count, max_threads);
    const std::size_t system_size = static_cast<std::size_t>(compiled.System->GetSize());
    std::vector<AcWorkspace> workspaces;
    workspaces.reserve(team);
    for (std::size_t worker = 0; worker < team; ++worker) {
        workspaces.push_back(
            {.Dc = *compiled.System, .Reactive = reactive, .Solution = std::vector<std::complex<double>>(system_size)});
    }
    const std::vector<std::size_t> worker_of = MakeWorkerOf(point_count, team);
    std::atomic<std::size_t> first_failure = point_count;
    RunBatch(point_count, max_threads, BatchMonitor{}, [&](const std::size_t point) {
        AcWorkspace &workspace = workspaces[worker_of[point]];
        const double omega = 2.0 * std::numbers::pi * result.Frequencies[point];
        if (!workspace.Dc.SolveAc(workspace.Reactive, omega, workspace.Solution)) {
            std::size_t expected = first_failure.load(std::memory_order_relaxed);
            while (point < expected
                   && !first_failure.compare_exchange_weak(expected, point, std::memory_order_relaxed)) {
            }
            return true;
        }
        WriteNodeResponses(result, compiled, workspace.Solution, point);
        WriteCurrentResponses(result, compiled, x_dc, workspace.Solution, omega, point);
        return true;
    });
    const std::size_t failed = first_failure.load(std::memory_order_relaxed);
    return failed < point_count ? std::optional<std::size_t>{failed} : std::nullopt;
}

} // namespace

/**
 * @brief   Computes the small-signal response of every node and current over a range of frequencies.
 * @details The operating point and the reactive system are built serially; the frequency loop then runs on a worker
 *          team (see SweepFrequencies), or serially on the calling thread when `max_threads` is 1.
 * @param[in,out] compiled     Compiled circuit with its matrix and devices.
 * @param[in]     settings     Sweep type and frequency range.
 * @param[in]     options      Numerical limits of the operating point.
 * @param[out]    messages     Diagnostic messages collected during the analysis; may be null.
 * @param[in]     max_threads  Upper bound on the worker team, or 0 for the hardware concurrency; 1 forces a serial
 *                             sweep on the calling thread.
 * @return  The magnitudes in decibels and the phases in degrees at each frequency, or an error description.
 */
std::expected<AcSweepResult, std::string> ComputeACSweep(CompiledCircuit &compiled,
                                                         const AcSweepConfig &settings,
                                                         const ConvergenceOptions &options,
                                                         std::vector<DiagnosticMessage> *messages,
                                                         const std::size_t max_threads) {
    if (!IsValidSweepRange(settings.StartFrequency, settings.StopFrequency, settings.PointsPerDecade)) {
        return std::unexpected("The AC sweep has invalid frequency settings; check start, stop and points per decade");
    }
    const std::expected<std::vector<double>, std::string> x_dc =
        SolveOperatingPoint(compiled,
                            options,
                            "Nodalys found no operating point to linearize the AC sweep around",
                            messages);
    if (!x_dc) {
        return std::unexpected(x_dc.error());
    }
    const MnaSystem reactive = BuildReactiveSystem(compiled, *x_dc);
    const std::vector<double> frequencies = MakeFrequencySweep(settings.SweepType,
                                                               settings.StartFrequency,
                                                               settings.StopFrequency,
                                                               settings.PointsPerDecade);
    AcSweepResult result = MakeSweepResult(compiled, frequencies);
    const std::optional<std::size_t> failed = SweepFrequencies(compiled, reactive, *x_dc, result, max_threads);
    if (failed) {
        return std::unexpected(std::format("The Nodalys AC solver encountered a singular matrix at f = {} Hz",
                                           result.Frequencies[*failed]));
    }

    if (messages) {
        messages->push_back(
            {std::format("nodalys: AC sweep computed {} frequency points", result.Frequencies.size()), false});
    }
    return result;
}

} // namespace Nodalys
