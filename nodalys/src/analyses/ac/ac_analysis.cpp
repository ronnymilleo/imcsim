/**
 * @file    ac_analysis.cpp
 * @brief   Small-signal AC frequency response analysis solver.
 */

#include "analyses/analyses.h"

#include "analyses/common/analysis_preamble.h"
#include "analyses/common/frequency_sweep.h"
#include "analyses/common/sweep_stream.h"
#include "devices/device.h"
#include "mna/batched_solve.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <format>
#include <mutex>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

namespace Nodalys {

namespace {

constexpr double MIN_MAGNITUDE = 1e-15;
constexpr double RAD_TO_DEG = 180.0 / std::numbers::pi;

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

void WritePointResponses(AcSweepResult &result,
                         const CompiledCircuit &compiled,
                         const std::vector<double> &x_dc,
                         const std::vector<std::complex<double>> &x_ac,
                         const double omega,
                         const std::size_t point) {
    WriteNodeResponses(result, compiled, x_ac, point);
    WriteCurrentResponses(result, compiled, x_dc, x_ac, omega, point);
}

/**
 * @brief   Copies the first `points` frequencies of a sweep result, the partial result a streamed chunk carries.
 */
AcSweepResult SliceSweep(const AcSweepResult &result, const std::size_t points) {
    AcSweepResult chunk;
    const auto first = result.Frequencies.begin();
    const auto last = first + static_cast<std::ptrdiff_t>(points);
    chunk.Frequencies.assign(first, last);
    chunk.NodeMagnitudesDecibels.resize(result.NodeMagnitudesDecibels.size());
    chunk.NodePhasesDegrees.resize(result.NodePhasesDegrees.size());
    for (std::size_t node = 0; node < result.NodeMagnitudesDecibels.size(); ++node) {
        chunk.NodeMagnitudesDecibels[node].assign(result.NodeMagnitudesDecibels[node].begin(),
                                                  result.NodeMagnitudesDecibels[node].begin()
                                                      + static_cast<std::ptrdiff_t>(points));
        chunk.NodePhasesDegrees[node].assign(result.NodePhasesDegrees[node].begin(),
                                             result.NodePhasesDegrees[node].begin()
                                                 + static_cast<std::ptrdiff_t>(points));
    }
    chunk.CurrentMagnitudesDecibels.resize(result.CurrentMagnitudesDecibels.size());
    chunk.CurrentPhasesDegrees.resize(result.CurrentPhasesDegrees.size());
    for (std::size_t index = 0; index < result.CurrentMagnitudesDecibels.size(); ++index) {
        chunk.CurrentMagnitudesDecibels[index].Name = result.CurrentMagnitudesDecibels[index].Name;
        chunk.CurrentMagnitudesDecibels[index].Values.assign(result.CurrentMagnitudesDecibels[index].Values.begin(),
                                                             result.CurrentMagnitudesDecibels[index].Values.begin()
                                                                 + static_cast<std::ptrdiff_t>(points));
        chunk.CurrentPhasesDegrees[index].Name = result.CurrentPhasesDegrees[index].Name;
        chunk.CurrentPhasesDegrees[index].Values.assign(result.CurrentPhasesDegrees[index].Values.begin(),
                                                        result.CurrentPhasesDegrees[index].Values.begin()
                                                            + static_cast<std::ptrdiff_t>(points));
    }
    chunk.IsComplete = points == result.Frequencies.size();
    return chunk;
}

/**
 * @brief   Keeps only the first `points` frequencies of a stopped sweep, which is incomplete by definition.
 */
void TruncateSweep(AcSweepResult &result, const std::size_t points) {
    result.Frequencies.resize(points);
    for (std::vector<double> &node : result.NodeMagnitudesDecibels) {
        node.resize(points);
    }
    for (std::vector<double> &node : result.NodePhasesDegrees) {
        node.resize(points);
    }
    for (ComponentTrace &current : result.CurrentMagnitudesDecibels) {
        current.Values.resize(points);
    }
    for (ComponentTrace &current : result.CurrentPhasesDegrees) {
        current.Values.resize(points);
    }
    result.IsComplete = false;
}

/**
 * @struct  AcStream
 * @brief   Ordered publication of the frequencies solved so far: workers complete out of order, but a plot grows in
 *          sweep order, so only the contiguous completed prefix goes out, under one mutex that serializes the readout
 *          and the chunks.
 */
struct AcStream {
    const RunMonitor &Monitor;
    std::mutex Mutex;
    std::vector<std::uint8_t> IsDone; ///< Per frequency, solved and read out; touched only under the mutex.
    std::size_t Prefix = 0;           ///< Contiguous completed frequencies, the ones a chunk may carry.
    SweepStream Stream;

    explicit AcStream(const RunMonitor &monitor, const std::size_t count) : Monitor(monitor), IsDone(count, 0) {}
};

/**
 * @struct  SweepOutcome
 * @brief   What the frequency sweep ended with: the lowest singular frequency, or a stop that keeps the prefix.
 */
struct SweepOutcome {
    std::optional<std::size_t> FirstFailure;
    bool IsStopped = false; ///< True when the monitor stopped the sweep before every frequency was made.
};

/**
 * @brief   Solves every frequency of the sweep through the batched solve API, writing the responses by frequency index.
 * @details The DC and reactive systems are shared read-only and the symbolic ordering is computed once for the whole
 *          sweep (see SolveAcBatch); each frequency factors and solves in its own worker workspace. With a monitor,
 *          each solved frequency advances the contiguous completed prefix under a mutex, which also reads the point
 *          out and streams the prefix as a partial result at the stream's pace; a stop keeps the prefix and truncates
 *          the result to it. Without a monitor the readout is a serial post-pass. A singular matrix is recorded per
 *          frequency and the lowest failing index is returned, which is the one a serial sweep hits first.
 * @param[in]     compiled     Compiled circuit whose devices and node layout the readout uses.
 * @param[in]     reactive     Reactive system linearized at the operating point.
 * @param[in]     x_dc         Operating point the sweep is linearized around.
 * @param[in,out] result       Pre-sized sweep result whose value vectors are filled by frequency index; truncated to
 *                             the completed prefix when the monitor stops the sweep.
 * @param[in]     max_threads  Upper bound on the worker team, or 0 for the hardware concurrency.
 * @param[in]     monitor      Cancellation, progress and partial-result callbacks, or empty for a plain sweep.
 * @return  The lowest failing frequency and whether the monitor stopped the sweep.
 */
SweepOutcome SweepFrequencies(const CompiledCircuit &compiled,
                              const MnaSystem &reactive,
                              const std::vector<double> &x_dc,
                              AcSweepResult &result,
                              const std::size_t max_threads,
                              const RunMonitor &monitor) {
    const std::size_t point_count = result.Frequencies.size();
    std::vector<double> omegas(point_count);
    for (std::size_t point = 0; point < point_count; ++point) {
        omegas[point] = 2.0 * std::numbers::pi * result.Frequencies[point];
    }
    std::vector<std::vector<std::complex<double>>> solutions;

    BatchedSolveControl control;
    control.MaxThreads = max_threads;
    control.Monitor.ShouldStop = monitor.ShouldStop;
    if (monitor.OnProgress) {
        control.Monitor.OnProgress = [&monitor, point_count](const std::size_t done) {
            monitor.OnProgress(static_cast<double>(done) / static_cast<double>(point_count));
        };
    }
    std::optional<AcStream> stream;
    if (monitor.PostAcChunk || monitor.ShouldStop) {
        stream.emplace(monitor, point_count);
        control.OnSolved = [&](const std::size_t point) {
            AcStream &ac_stream = *stream;
            const std::lock_guard<std::mutex> lock(ac_stream.Mutex);
            ac_stream.IsDone[point] = 1;
            while (ac_stream.Prefix < point_count && ac_stream.IsDone[ac_stream.Prefix] != 0) {
                const std::size_t ready = ac_stream.Prefix;
                WritePointResponses(result, compiled, x_dc, solutions[ready], omegas[ready], ready);
                ++ac_stream.Prefix;
            }
            if (ac_stream.Monitor.PostAcChunk && ac_stream.Stream.IsDue(ac_stream.Prefix)) {
                ac_stream.Monitor.PostAcChunk(SliceSweep(result, ac_stream.Prefix));
                ac_stream.Stream.Sent = ac_stream.Prefix;
                ac_stream.Stream.LastSend = std::chrono::steady_clock::now();
            }
        };
    }

    BatchedSolveReport report;
    SolveAcBatch(*compiled.System, reactive, omegas, control, solutions, report);

    const bool is_cancelled = monitor.ShouldStop && monitor.ShouldStop();
    if (stream) {
        // The team has joined, so the prefix and the solutions are stable without the mutex here.
        if (is_cancelled && stream->Prefix < point_count) {
            TruncateSweep(result, stream->Prefix);
            return SweepOutcome{.FirstFailure = std::nullopt, .IsStopped = true};
        }
        for (std::size_t point = stream->Prefix; point < point_count; ++point) {
            if (report.Succeeded[point]) {
                WritePointResponses(result, compiled, x_dc, solutions[point], omegas[point], point);
            }
        }
    } else {
        for (std::size_t point = 0; point < point_count; ++point) {
            if (report.Succeeded[point]) {
                WritePointResponses(result, compiled, x_dc, solutions[point], omegas[point], point);
            }
        }
    }
    return SweepOutcome{.FirstFailure = report.FirstFailure, .IsStopped = false};
}

} // namespace

/**
 * @brief   Computes the small-signal response of every node and current over a range of frequencies.
 * @details The operating point and the reactive system are built serially; the frequency loop then runs on a worker
 *          team (see SweepFrequencies), or serially on the calling thread when `max_threads` is 1. A monitor receives
 *          the sweep made so far in frequency order and may stop it, keeping the points made until then.
 * @param[in,out] compiled     Compiled circuit with its matrix and devices.
 * @param[in]     settings     Sweep type and frequency range.
 * @param[in]     options      Numerical limits of the operating point.
 * @param[out]    messages     Diagnostic messages collected during the analysis; may be null.
 * @param[in]     max_threads  Upper bound on the worker team, or 0 for the hardware concurrency; 1 forces a serial
 *                             sweep on the calling thread.
 * @param[in]     monitor      Cancellation, progress and partial-result callbacks, or empty for a plain sweep.
 * @return  The magnitudes in decibels and the phases in degrees at each frequency, or an error description. A stopped
 *          sweep returns the points made until then with IsComplete false.
 */
std::expected<AcSweepResult, std::string> ComputeACSweep(CompiledCircuit &compiled,
                                                         const AcSweepConfig &settings,
                                                         const ConvergenceOptions &options,
                                                         std::vector<DiagnosticMessage> *messages,
                                                         const std::size_t max_threads,
                                                         const RunMonitor &monitor) {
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
    const SweepOutcome outcome = SweepFrequencies(compiled, reactive, *x_dc, result, max_threads, monitor);
    if (outcome.IsStopped) {
        if (messages) {
            messages->push_back(
                {std::format("nodalys: AC sweep stopped after {} frequency points", result.Frequencies.size()), false});
        }
        return result;
    }
    if (outcome.FirstFailure) {
        return std::unexpected(std::format("The Nodalys AC solver encountered a singular matrix at f = {} Hz",
                                           result.Frequencies[*outcome.FirstFailure]));
    }

    if (messages) {
        messages->push_back(
            {std::format("nodalys: AC sweep computed {} frequency points", result.Frequencies.size()), false});
    }
    return result;
}

} // namespace Nodalys