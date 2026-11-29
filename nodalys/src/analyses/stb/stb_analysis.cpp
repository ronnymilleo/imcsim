/**
 * @file    stb_analysis.cpp
 * @brief   Bilateral dual-injection small-signal loop gain and stability analysis (.stb) solver.
 * @details Evaluates the exact return ratio \f$T(j\omega)\f$ across a `0 V` probe voltage source without opening the
 *          feedback loop or disturbing DC bias or impedance loading. At each frequency point, two small-signal
 *          excitations (unit series voltage across the probe and unit shunt current at its terminal) are solved from a
 *          single LU factorization via `MnaSystem::SolveAcMultiple`, recovering all four normalized 2-port admittances
 *          around the probe and accounting for both finite loading and reverse transmission.
 */

#include "analyses/analyses.h"

#include "analyses/common/analysis_preamble.h"
#include "analyses/common/frequency_sweep.h"
#include "devices/sources/independent_sources.h"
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
constexpr double DENOMINATOR_FLOOR = 1e-30;
constexpr double PROBE_DC_TOLERANCE = 1e-12;
constexpr double RAD_TO_DEG = 180.0 / std::numbers::pi;
constexpr double POSITIVE_FEEDBACK_PEAK_DEG = 135.0;
constexpr double FULL_TURN_DEG = 360.0;
constexpr double HALF_TURN_DEG = 180.0;

/**
 * @struct  DualInjectionSample
 * @brief   Probe voltages and branch currents measured from the series-voltage and shunt-current AC solves.
 */
struct DualInjectionSample {
    std::complex<double> VaSeries;
    std::complex<double> VbSeries;
    std::complex<double> ISeries;
    std::complex<double> VShunt;
    std::complex<double> IShunt;
};

/**
 * @brief   Resolves and validates the 0 V voltage source acting as the loop probe.
 */
std::expected<const VoltageSourceDevice *, std::string> FindLoopProbe(const CompiledCircuit &compiled,
                                                                      const std::string &probe_name) {
    if (probe_name.empty()) {
        return std::unexpected("The loop stability analysis needs a 0 V probe voltage source");
    }
    const auto found = compiled.SourcesByName.find(probe_name);
    if (found == compiled.SourcesByName.end()) {
        return std::unexpected(std::format("Loop stability probe '{}' was not found in the circuit", probe_name));
    }
    const IndependentSourceDevice *source = found->second->GetRoles().IndependentSource;
    if (source == nullptr || !source->IsVoltageSource()) {
        return std::unexpected(
            std::format("Loop stability probe '{}' must be a 0 V voltage source, not a current source", probe_name));
    }
    const auto *probe = static_cast<const VoltageSourceDevice *>(source);
    if (std::abs(probe->GetDcValue()) > PROBE_DC_TOLERANCE) {
        return std::unexpected(
            std::format("Loop stability probe '{}' has a non-zero DC voltage ({:g} V); insert a 0 V probe source so "
                        "the loop bias is undisturbed",
                        probe_name,
                        probe->GetDcValue()));
    }
    if (probe->GetNodeA() == probe->GetNodeB()) {
        return std::unexpected(
            std::format("Loop stability probe '{}' has both terminals shorted together", probe_name));
    }
    if (probe->GetNodeA() < 0 || probe->GetNodeB() < 0) {
        return std::unexpected(
            std::format("Loop stability probe '{}' is connected to ground; place the probe in series between two "
                        "non-ground nodes of the feedback loop",
                        probe_name));
    }
    return probe;
}

/**
 * @brief   Divides two complex numbers while avoiding NaN/Inf when an ideal integrator pole sits at the sample point.
 */
std::complex<double> SafeDivide(const std::complex<double> numerator, const std::complex<double> denominator) {
    const double denom_mag = std::abs(denominator);
    if (denom_mag >= DENOMINATOR_FLOOR) {
        return numerator / denominator;
    }
    if (std::abs(numerator) < DENOMINATOR_FLOOR) {
        return {0.0, 0.0};
    }
    const std::complex<double> unit_dir = denom_mag > 0.0 ? (denominator / denom_mag) : std::complex<double>{1.0, 0.0};
    return numerator / (unit_dir * DENOMINATOR_FLOOR);
}

/**
 * @brief   Chooses the forward probe orientation across the sweep by comparing peak normalized transadmittances
 *          \f$|\hat{y}_{12}|\f$ and \f$|\hat{y}_{21}|\f$, making the loop gain invariant to 180-degree probe reversal
 *          while preserving negative real values on positive-feedback loops.
 */
bool PreferForwardOrientation(const std::vector<DualInjectionSample> &samples) {
    double max_y12 = 0.0;
    double max_y21 = 0.0;
    for (const DualInjectionSample &sample : samples) {
        const std::complex<double> y11_hat = sample.VbSeries * sample.IShunt - sample.ISeries * sample.VShunt;
        const std::complex<double> y12_hat = -sample.IShunt - y11_hat;
        const std::complex<double> y21_hat = -sample.VbSeries - y11_hat;
        max_y12 = std::max(max_y12, std::abs(y12_hat));
        max_y21 = std::max(max_y21, std::abs(y21_hat));
    }
    return max_y12 >= max_y21;
}

/**
 * @brief   Evaluates the bilateral return ratio \f$T(j\omega)\f$ from one dual-injection sample.
 */
std::complex<double> EvaluateReturnRatio(const DualInjectionSample &sample, const bool forward_orientation) {
    if (forward_orientation) {
        return SafeDivide(sample.VbSeries - sample.IShunt, 1.0 + sample.IShunt - sample.VbSeries);
    }
    return SafeDivide(sample.IShunt - sample.VbSeries, sample.VaSeries - sample.IShunt);
}

/**
 * @brief   Unwraps the phase of `loop_gain` in degrees and aligns lagging positive-feedback loops to \f$-180^\circ\f$.
 */
std::vector<double> UnwrapLoopPhaseDegrees(const std::vector<std::complex<double>> &loop_gain) {
    std::vector<double> phases(loop_gain.size(), 0.0);
    bool has_reference = false;
    double previous_wrapped = 0.0;
    double unwrapped = 0.0;
    std::size_t peak_index = 0;
    double peak_magnitude = -1.0;

    for (std::size_t index = 0; index < loop_gain.size(); ++index) {
        const double magnitude = std::abs(loop_gain[index]);
        if (magnitude > peak_magnitude) {
            peak_magnitude = magnitude;
            peak_index = index;
        }
        if (magnitude < MIN_MAGNITUDE) {
            phases[index] = unwrapped;
            continue;
        }
        const double wrapped = std::arg(loop_gain[index]) * RAD_TO_DEG;
        if (!has_reference) {
            previous_wrapped = wrapped;
            unwrapped = wrapped;
            has_reference = true;
        } else {
            unwrapped += std::remainder(wrapped - previous_wrapped, FULL_TURN_DEG);
            previous_wrapped = wrapped;
        }
        phases[index] = unwrapped;
    }

    if (has_reference && phases[peak_index] > POSITIVE_FEEDBACK_PEAK_DEG) {
        for (double &phase : phases) {
            phase -= FULL_TURN_DEG;
        }
    }
    return phases;
}

/**
 * @brief   Interpolates a frequency logarithmically between adjacent sweep points.
 */
double InterpolateLogFrequency(const double f0, const double f1, const double fraction) {
    const double clamped = std::clamp(fraction, 0.0, 1.0);
    if (f0 > 0.0 && f1 > 0.0) {
        return std::pow(10.0, std::lerp(std::log10(f0), std::log10(f1), clamped));
    }
    return std::lerp(f0, f1, clamped);
}

/**
 * @brief   Finds the unity-gain (0 dB) crossover with the smallest phase margin.
 */
void ExtractPhaseMargin(LoopStabilityResult &result) {
    const std::size_t count = result.Frequencies.size();
    for (std::size_t i = 0; i + 1 < count; ++i) {
        const double m0 = result.MagnitudesDecibels[i];
        const double m1 = result.MagnitudesDecibels[i + 1];
        if (m0 >= 0.0 && m1 <= 0.0 && m0 > m1) {
            const double fraction = (0.0 - m0) / (m1 - m0);
            const double frequency =
                InterpolateLogFrequency(result.Frequencies[i], result.Frequencies[i + 1], fraction);
            const double phase = std::lerp(result.PhasesDegrees[i], result.PhasesDegrees[i + 1], fraction);
            const double phase_margin = HALF_TURN_DEG + phase;
            if (!result.PhaseMarginDegrees || phase_margin < *result.PhaseMarginDegrees) {
                result.UnityGainFrequency = frequency;
                result.PhaseMarginDegrees = phase_margin;
            }
        }
    }
}

/**
 * @brief   Finds the -180 degree phase crossover, either way, with the smallest gain margin.
 */
void ExtractGainMargin(LoopStabilityResult &result) {
    const std::size_t count = result.Frequencies.size();
    for (std::size_t i = 0; i + 1 < count; ++i) {
        const double p0 = result.PhasesDegrees[i];
        const double p1 = result.PhasesDegrees[i + 1];
        const bool crosses_down = p0 >= -HALF_TURN_DEG && p1 <= -HALF_TURN_DEG && p0 > p1;
        const bool crosses_up = p0 <= -HALF_TURN_DEG && p1 >= -HALF_TURN_DEG && p1 > p0;
        if (crosses_down || crosses_up) {
            const double fraction = (-HALF_TURN_DEG - p0) / (p1 - p0);
            const double frequency =
                InterpolateLogFrequency(result.Frequencies[i], result.Frequencies[i + 1], fraction);
            const double gain_margin =
                -std::lerp(result.MagnitudesDecibels[i], result.MagnitudesDecibels[i + 1], fraction);
            if (!result.GainMarginDecibels || gain_margin < *result.GainMarginDecibels) {
                result.PhaseCrossoverFrequency = frequency;
                result.GainMarginDecibels = gain_margin;
            }
        }
    }
}

/**
 * @brief   Finds the unity-gain (0 dB) crossover with the smallest phase margin and the -180 degree phase crossover
 *          with the smallest gain margin.
 */
void ExtractStabilityMargins(LoopStabilityResult &result) {
    if (result.Frequencies.size() < 2) {
        return;
    }
    ExtractPhaseMargin(result);
    ExtractGainMargin(result);
}

/**
 * @brief   Solves the series-voltage and shunt-current AC injections at every swept frequency.
 */
std::expected<std::vector<DualInjectionSample>, std::string>
SweepDualInjections(const CompiledCircuit &compiled,
                    const MnaSystem &reactive,
                    const VoltageSourceDevice &probe,
                    const std::vector<double> &frequencies) {
    const auto system_size = static_cast<std::size_t>(compiled.System->GetSize());
    const auto node_a = static_cast<std::size_t>(probe.GetNodeA());
    const auto node_b = static_cast<std::size_t>(probe.GetNodeB());
    const auto branch = static_cast<std::size_t>(probe.GetBranch());

    std::vector<std::vector<std::complex<double>>> rhs_list(2,
                                                            std::vector<std::complex<double>>(system_size, {0.0, 0.0}));
    rhs_list[0][branch] = {1.0, 0.0};
    rhs_list[1][node_b] = {1.0, 0.0};

    std::vector<std::vector<std::complex<double>>> solutions;
    std::vector<DualInjectionSample> samples;
    samples.reserve(frequencies.size());

    for (const double frequency : frequencies) {
        const double omega = 2.0 * std::numbers::pi * frequency;
        if (!compiled.System->SolveAcMultiple(reactive, omega, rhs_list, solutions)) {
            return std::unexpected(
                std::format("The Nodalys loop stability solver encountered a singular matrix at f = {} Hz", frequency));
        }
        samples.push_back({.VaSeries = solutions[0][node_a],
                           .VbSeries = solutions[0][node_b],
                           .ISeries = solutions[0][branch],
                           .VShunt = solutions[1][node_b],
                           .IShunt = solutions[1][branch]});
    }
    return samples;
}

/**
 * @brief   Assembles complex loop gain, dB magnitudes, unwrapped phase, margins, and zero-gain warnings from samples.
 */
LoopStabilityResult AssembleLoopStabilityResult(std::string probe_source,
                                                std::vector<double> frequencies,
                                                const std::vector<DualInjectionSample> &samples) {
    const bool forward_orientation = PreferForwardOrientation(samples);
    LoopStabilityResult result;
    result.ProbeSource = std::move(probe_source);
    result.Frequencies = std::move(frequencies);
    result.LoopGain.reserve(samples.size());
    result.MagnitudesDecibels.reserve(samples.size());

    double max_loop_gain = 0.0;
    for (const DualInjectionSample &sample : samples) {
        const std::complex<double> t_val = EvaluateReturnRatio(sample, forward_orientation);
        const double magnitude = std::abs(t_val);
        max_loop_gain = std::max(max_loop_gain, magnitude);
        result.LoopGain.push_back(t_val);
        result.MagnitudesDecibels.push_back(20.0 * std::log10(std::max(magnitude, MIN_MAGNITUDE)));
    }
    result.PhasesDegrees = UnwrapLoopPhaseDegrees(result.LoopGain);
    ExtractStabilityMargins(result);

    if (max_loop_gain < MIN_MAGNITUDE) {
        result.Warnings.emplace_back(
            std::format("Measured loop gain across '{}' is zero across the swept band; check that the probe sits "
                        "inside an active feedback loop",
                        result.ProbeSource));
    }
    return result;
}

} // namespace

/**
 * @brief   Computes bilateral small-signal loop gain and stability margins across frequency.
 * @param[in,out] compiled  Compiled circuit with its MNA matrix and stamped device models.
 * @param[in]     settings  Loop probe 0 V source name and frequency sweep configuration.
 * @param[in]     options   Newton-Raphson tolerances for the closed-loop DC operating point.
 * @param[out]    messages  Diagnostic message sink; may be null.
 * @return  Populated LoopStabilityResult on success, or a diagnostic error description.
 */
std::expected<LoopStabilityResult, std::string> ComputeLoopStability(CompiledCircuit &compiled,
                                                                     const LoopStabilityConfig &settings,
                                                                     const ConvergenceOptions &options,
                                                                     std::vector<DiagnosticMessage> *messages) {
    if (!IsValidSweepRange(settings.StartFrequency, settings.StopFrequency, settings.PointsPerDecade)) {
        return std::unexpected(
            "The loop stability analysis has invalid frequency settings; check start, stop and points per decade");
    }
    const std::expected<const VoltageSourceDevice *, std::string> probe = FindLoopProbe(compiled, settings.ProbeSource);
    if (!probe) {
        return std::unexpected(probe.error());
    }
    const std::expected<std::vector<double>, std::string> x_dc =
        SolveOperatingPoint(compiled,
                            options,
                            "Nodalys found no operating point to linearize the loop stability analysis around",
                            messages);
    if (!x_dc) {
        return std::unexpected(x_dc.error());
    }

    const MnaSystem reactive = BuildReactiveSystem(compiled, *x_dc);
    std::vector<double> frequencies = MakeFrequencySweep(settings.SweepType,
                                                         settings.StartFrequency,
                                                         settings.StopFrequency,
                                                         settings.PointsPerDecade);
    const auto samples = SweepDualInjections(compiled, reactive, **probe, frequencies);
    if (!samples) {
        return std::unexpected(samples.error());
    }
    LoopStabilityResult result = AssembleLoopStabilityResult(settings.ProbeSource, std::move(frequencies), *samples);
    if (messages != nullptr) {
        messages->push_back(
            {std::format("nodalys: loop stability (.stb) computed {} frequency points", result.Frequencies.size()),
             false});
    }
    return result;
}

} // namespace Nodalys
