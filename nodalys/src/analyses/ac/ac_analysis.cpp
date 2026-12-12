/**
 * @file    ac_analysis.cpp
 * @brief   Small-signal AC frequency response analysis solver.
 */

#include "analyses/analyses.h"

#include "analyses/common/analysis_preamble.h"
#include "analyses/common/frequency_sweep.h"
#include "devices/device.h"
#include "mna/batched_solve.h"
#include <algorithm>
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
 * @brief   Solves every frequency of the sweep through the batched solve API, writing the responses by frequency index.
 * @details The DC and reactive systems are shared read-only and the symbolic ordering is computed once for the whole
 *          sweep (see MnaSystem::SolveAcBatch); each frequency factors and solves in its own worker workspace, so no
 *          worker deep-copies the MNA system. A singular matrix is recorded per frequency and the lowest failing index
 *          is returned, which is the one a serial sweep hits first.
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
    std::vector<double> omegas(point_count);
    for (std::size_t point = 0; point < point_count; ++point) {
        omegas[point] = 2.0 * std::numbers::pi * result.Frequencies[point];
    }
    std::vector<std::vector<std::complex<double>>> solutions;
    BatchedSolveReport report;
    SolveAcBatch(*compiled.System, reactive, omegas, max_threads, solutions, report);
    for (std::size_t point = 0; point < point_count; ++point) {
        if (!report.Succeeded[point]) {
            continue;
        }
        WriteNodeResponses(result, compiled, solutions[point], point);
        WriteCurrentResponses(result, compiled, x_dc, solutions[point], omegas[point], point);
    }
    return report.FirstFailure;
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
