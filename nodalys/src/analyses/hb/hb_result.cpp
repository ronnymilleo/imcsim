/**
 * @file    hb_result.cpp
 * @brief   Turns the harmonics a balance found into spectra, waveforms and the currents of the circuit.
 */

#include "analyses/hb/hb_result.h"

#include "analyses/hb/hb_mixing.h"
#include "analyses/hb/hb_spectrum.h"
#include "devices/sources/independent_sources.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdlib>
#include <format>
#include <numbers>
#include <optional>
#include <span>
#include <utility>

namespace Nodalys {

namespace {

/// Smallest fundamental or carrier, in volts, that the truncation check compares the boundary with.
constexpr double MIN_FUNDAMENTAL_FOR_TRUNCATION = 1e-6;
/// Share of the fundamental above which the highest harmonic or boundary product is taken to be cut off.
constexpr double TRUNCATION_SHARE = 0.01;
constexpr double PERCENT = 100.0;
/// Target points per cycle of the highest kept mixing frequency when reconstructing a two-tone waveform window.
constexpr std::size_t SAMPLES_PER_HIGHEST_CYCLE = 16;
/// Upper bound on automatic two-tone waveform points over one beat period.
constexpr std::size_t MAX_TWO_TONE_WAVEFORM_SAMPLES = 2048;

/// Maps one output frequency bin back to its artificial harmonic slot and orientation.
struct SpectralSlot {
    std::size_t ArtificialIndex = 0;
    double FrequencyHz = 0.0;
    MixingProduct Product;
    bool IsConjugated = false;
};

/// The state of all unknowns as the DC values and the complex phasor of each artificial harmonic, for linear devices.
struct UnknownHarmonics {
    std::vector<double> Dc;
    /// `[harmonic][unknown]`, with the DC value at harmonic zero.
    std::vector<std::vector<std::complex<double>>> Phasors;
    /// Conjugated phasors at harmonics whose real angular frequency is negative, empty at non-negative ones.
    std::vector<std::vector<std::complex<double>>> ConjugatedPhasors;
};

/// What the extraction of the current of a device reads and reuses between contributions.
struct CurrentContext {
    HbWorkspace &Ws;
    const HarmonicBalanceConfig &Config;
    const UnknownHarmonics &Unknowns;
    std::vector<double> CurrentSamples;
    std::vector<double> ChargeSamples;
    std::vector<double> ChargeCoeffs;
};

SpectralSlot OrientMixingSlot(const std::size_t index, const MixingProduct raw, const double f1, const double f2) {
    const double signed_freq = static_cast<double>(raw.Tone1Order) * f1 + static_cast<double>(raw.Tone2Order) * f2;
    const bool is_flipped = (signed_freq < 0.0)
                         || (signed_freq == 0.0 && (raw.Tone1Order < 0 || (raw.Tone1Order == 0 && raw.Tone2Order < 0)));
    return {.ArtificialIndex = index,
            .FrequencyHz = std::abs(signed_freq),
            .Product = is_flipped ? MixingProduct{-raw.Tone1Order, -raw.Tone2Order} : raw,
            .IsConjugated = is_flipped};
}

std::vector<SpectralSlot> MakeSpectralOrder(const HbWorkspace &ws, const HarmonicBalanceConfig &config) {
    const auto h_count = static_cast<std::size_t>(ws.Harmonics) + 1U;
    std::vector<SpectralSlot> slots(h_count);
    slots[0] = {.ArtificialIndex = 0, .FrequencyHz = 0.0, .Product = {0, 0}, .IsConjugated = false};
    if (!config.SecondTone.has_value()) {
        for (int k = 1; k <= ws.Harmonics; ++k) {
            const auto idx = static_cast<std::size_t>(k);
            slots[idx] = {.ArtificialIndex = idx,
                          .FrequencyHz = static_cast<double>(k) * config.FundamentalFrequency,
                          .Product = {k, 0},
                          .IsConjugated = false};
        }
        return slots;
    }

    for (int k = 1; k <= ws.Harmonics; ++k) {
        const auto idx = static_cast<std::size_t>(k);
        slots[idx] =
            OrientMixingSlot(idx, ws.Mixing.Products[idx], config.FundamentalFrequency, config.SecondTone->Frequency);
    }
    std::ranges::sort(slots.begin() + 1, slots.end(), [](const SpectralSlot &a, const SpectralSlot &b) {
        if (a.FrequencyHz != b.FrequencyHz) {
            return a.FrequencyHz < b.FrequencyHz;
        }
        if (a.Product.Tone1Order != b.Product.Tone1Order) {
            return a.Product.Tone1Order < b.Product.Tone1Order;
        }
        return a.Product.Tone2Order < b.Product.Tone2Order;
    });
    return slots;
}

std::vector<std::complex<double>> OrderPhasors(const std::span<const std::complex<double>> artificial,
                                               const std::span<const SpectralSlot> slots) {
    std::vector<std::complex<double>> ordered(slots.size());
    for (std::size_t i = 0; i < slots.size(); ++i) {
        const std::complex<double> phasor = artificial[slots[i].ArtificialIndex];
        ordered[i] = slots[i].IsConjugated ? std::conj(phasor) : phasor;
    }
    return ordered;
}

std::vector<double> EvaluatePhasorSumWaveform(const std::span<const std::complex<double>> phasors,
                                              const std::span<const double> frequencies,
                                              const std::span<const double> times) {
    std::vector<double> values(times.size(), phasors.empty() ? 0.0 : phasors[0].real());
    for (std::size_t i = 1; i < phasors.size(); ++i) {
        const std::complex<double> p = phasors[i];
        if (p.real() == 0.0 && p.imag() == 0.0) {
            continue;
        }
        const double omega = 2.0 * std::numbers::pi * frequencies[i];
        for (std::size_t m = 0; m < times.size(); ++m) {
            const double angle = omega * times[m];
            values[m] += p.real() * std::cos(angle) - p.imag() * std::sin(angle);
        }
    }
    return values;
}

void FillAxes(const HbWorkspace &ws,
              const HarmonicBalanceConfig &config,
              const std::span<const SpectralSlot> slots,
              HarmonicBalanceResult &result) {
    result.Frequencies.resize(slots.size());
    for (std::size_t i = 0; i < slots.size(); ++i) {
        result.Frequencies[i] = slots[i].FrequencyHz;
    }

    if (!config.SecondTone.has_value()) {
        const double period = 1.0 / config.FundamentalFrequency;
        result.Times.resize(ws.SampleCount);
        for (std::size_t m = 0; m < ws.SampleCount; ++m) {
            result.Times[m] = static_cast<double>(m) * period / static_cast<double>(ws.SampleCount);
        }
        return;
    }

    result.Products.resize(slots.size());
    for (std::size_t i = 0; i < slots.size(); ++i) {
        result.Products[i] = slots[i].Product;
    }

    const double beat_period = 1.0 / std::abs(config.FundamentalFrequency - config.SecondTone->Frequency);
    const double max_freq = slots.back().FrequencyHz;
    const double desired = std::ceil(static_cast<double>(SAMPLES_PER_HIGHEST_CYCLE) * max_freq * beat_period);
    const std::size_t max_samples = std::max(ws.SampleCount, MAX_TWO_TONE_WAVEFORM_SAMPLES);
    const std::size_t waveform_samples = (std::isfinite(desired) && desired > 0.0)
                                           ? std::clamp(static_cast<std::size_t>(desired), ws.SampleCount, max_samples)
                                           : max_samples;

    result.Times.resize(waveform_samples);
    for (std::size_t m = 0; m < waveform_samples; ++m) {
        result.Times[m] = static_cast<double>(m) * beat_period / static_cast<double>(waveform_samples);
    }
}

void FillNodeSpectra(HbWorkspace &ws,
                     const CompiledCircuit &compiled,
                     const HarmonicBalanceConfig &config,
                     const std::span<const SpectralSlot> slots,
                     const std::vector<double> &x_hb,
                     HarmonicBalanceResult &result) {
    const auto h_count = slots.size();
    const auto node_count = static_cast<std::size_t>(compiled.CircuitNodeCount);
    result.NodePhasors.assign(node_count, std::vector<std::complex<double>>(h_count, {0.0, 0.0}));
    result.NodeWaveforms.assign(node_count, std::vector<double>(result.Times.size(), 0.0));

    for (int node = 1; node < compiled.CircuitNodeCount; ++node) {
        const int u = compiled.System->NodeIndex(node);
        if (u < 0) {
            continue;
        }
        const auto node_idx = static_cast<std::size_t>(node);
        const std::span<const double> coeffs =
            std::span(x_hb).subspan(ws.Index(u, 0), static_cast<std::size_t>(ws.CoeffsPerUnknown));
        const std::vector<std::complex<double>> artificial = CoefficientsToPhasors(coeffs);
        result.NodePhasors[node_idx] = OrderPhasors(artificial, slots);
        if (!config.SecondTone.has_value()) {
            ws.CoeffsScratch.assign(coeffs.begin(), coeffs.end());
            (void)ws.Plan.HarmonicsToReal(ws.CoeffsScratch, result.NodeWaveforms[node_idx], ws.FftScratch);
        } else {
            result.NodeWaveforms[node_idx] =
                EvaluatePhasorSumWaveform(result.NodePhasors[node_idx], result.Frequencies, result.Times);
        }
    }
}

UnknownHarmonics FindUnknownHarmonics(const HbWorkspace &ws, const std::vector<double> &x_hb) {
    const auto h_count = static_cast<std::size_t>(ws.Harmonics) + 1U;
    const auto u_count = static_cast<std::size_t>(ws.UnknownCount);
    UnknownHarmonics unknowns;
    unknowns.Dc.assign(u_count, 0.0);
    unknowns.Phasors.assign(h_count, std::vector<std::complex<double>>(u_count, {0.0, 0.0}));
    unknowns.ConjugatedPhasors.resize(h_count);
    for (std::size_t k = 1; k < h_count; ++k) {
        if (ws.Mixing.AngularFrequencies[k] < 0.0) {
            unknowns.ConjugatedPhasors[k].assign(u_count, {0.0, 0.0});
        }
    }
    for (int u = 0; u < ws.UnknownCount; ++u) {
        const auto u_idx = static_cast<std::size_t>(u);
        unknowns.Dc[u_idx] = x_hb[ws.Index(u, 0)];
        const std::span<const double> coeffs =
            std::span(x_hb).subspan(ws.Index(u, 0), static_cast<std::size_t>(ws.CoeffsPerUnknown));
        const std::vector<std::complex<double>> phasors = CoefficientsToPhasors(coeffs);
        for (std::size_t k = 0; k < h_count; ++k) {
            unknowns.Phasors[k][u_idx] = phasors[k];
            if (!unknowns.ConjugatedPhasors[k].empty()) {
                unknowns.ConjugatedPhasors[k][u_idx] = std::conj(phasors[k]);
            }
        }
    }
    return unknowns;
}

/**
 * @brief   Puts the nonlinear devices at the state, so the current and charge they report are those of the solution.
 */
void PrepareDeviceStates(HbWorkspace &ws, const std::vector<double> &x_hb, const std::vector<double> &x_dc) {
    UnpackCoefficientsToSamples(ws, x_hb, ws.StateSamples);
    // Ensure nonlinear devices carry zero residual transient companion state before calling TerminalCurrent
    if (!ws.NonlinearDevices.empty()) {
        ws.SampleG.Clear();
        for (Device *device : ws.NonlinearDevices) {
            device->Stamp(ws.SampleG, x_dc, TimeContext{});
        }
    }
}

/**
 * @brief   The artificial-harmonic phasors of the current an independent source drives, sampled over its own tone.
 */
std::vector<std::complex<double>>
FindSourcePhasors(CurrentContext &context, const CurrentSourceDevice &source, const int terminal) {
    HbWorkspace &ws = context.Ws;
    const std::expected<SourceTone, std::string> assigned =
        AssignSourceTone(context.Config, source.GetPeriodicity().Frequency);
    const int tone = assigned ? assigned->Tone : 0;
    const double period = 1.0 / ToneFrequency(context.Config, tone);
    const int max_harmonic = ToneMaxHarmonic(context.Config, tone);
    const int step = (tone == 1) ? ws.Mixing.Tone2Step : ws.Mixing.Tone1Step;

    for (std::size_t m = 0; m < ws.SampleCount; ++m) {
        const double t_m = static_cast<double>(m) * period / static_cast<double>(ws.SampleCount);
        context.CurrentSamples[m] = source.SamplePeriodicCurrent(terminal, t_m);
    }
    (void)ws.Plan.RealToHarmonics(context.CurrentSamples, max_harmonic, ws.CoeffsScratch, ws.FftScratch);
    const std::vector<std::complex<double>> tone_phasors = CoefficientsToPhasors(ws.CoeffsScratch);

    std::vector<std::complex<double>> phasors(static_cast<std::size_t>(ws.Harmonics) + 1U, {0.0, 0.0});
    phasors[0] = tone_phasors[0];
    for (int h = 1; h <= max_harmonic; ++h) {
        phasors[static_cast<std::size_t>(step * h)] = tone_phasors[static_cast<std::size_t>(h)];
    }
    return phasors;
}

/**
 * @brief   The artificial-harmonic phasors of the current of a linear device, from its small-signal relation.
 */
std::vector<std::complex<double>>
FindLinearDevicePhasors(const CurrentContext &context, const Device &element, const int terminal) {
    const HbWorkspace &ws = context.Ws;
    std::vector<std::complex<double>> phasors(static_cast<std::size_t>(ws.Harmonics) + 1U);
    phasors[0] = std::complex<double>(element.TerminalCurrent(terminal, context.Unknowns.Dc), 0.0);
    for (int k = 1; k <= ws.Harmonics; ++k) {
        const auto index = static_cast<std::size_t>(k);
        const double kw = ws.Mixing.AngularFrequencies[index];
        if (kw >= 0.0) {
            phasors[index] =
                element.AcTerminalCurrent(terminal, context.Unknowns.Dc, context.Unknowns.Phasors[index], kw);
        } else {
            phasors[index] = std::conj(element.AcTerminalCurrent(terminal,
                                                                 context.Unknowns.Dc,
                                                                 context.Unknowns.ConjugatedPhasors[index],
                                                                 -kw));
        }
    }
    return phasors;
}

/**
 * @brief   The artificial-harmonic phasors of the current of a nonlinear device: its conduction current plus the
 *          displacement current of its charge.
 */
std::vector<std::complex<double>> FindNonlinearDevicePhasors(CurrentContext &context,
                                                             const Device &element,
                                                             const NonlinearDevice &nonlinear,
                                                             const int terminal) {
    HbWorkspace &ws = context.Ws;
    for (std::size_t m = 0; m < ws.SampleCount; ++m) {
        context.CurrentSamples[m] = element.TerminalCurrent(terminal, ws.StateSamples[m]);
        context.ChargeSamples[m] = nonlinear.TerminalCharge(terminal, ws.StateSamples[m]);
    }
    (void)ws.Plan.RealToHarmonics(context.CurrentSamples, ws.Harmonics, ws.CoeffsScratch, ws.FftScratch);
    (void)ws.Plan.RealToHarmonics(context.ChargeSamples, ws.Harmonics, context.ChargeCoeffs, ws.FftScratch);
    const std::vector<std::complex<double>> conduction = CoefficientsToPhasors(ws.CoeffsScratch);
    const std::vector<std::complex<double>> charge = CoefficientsToPhasors(context.ChargeCoeffs);

    std::vector<std::complex<double>> phasors(conduction.size());
    phasors[0] = conduction[0];
    for (int k = 1; k <= ws.Harmonics; ++k) {
        const auto index = static_cast<std::size_t>(k);
        const double kw = ws.Mixing.AngularFrequencies[index];
        phasors[index] = conduction[index] + std::complex<double>(0.0, kw) * charge[index];
    }
    return phasors;
}

std::vector<std::complex<double>> FindContributionPhasors(CurrentContext &context,
                                                          const CurrentContribution &contribution) {
    if (const NonlinearDevice *nonlinear = contribution.Element->AsNonlinear()) {
        return FindNonlinearDevicePhasors(context, *contribution.Element, *nonlinear, contribution.Terminal);
    }
    if (const IndependentSourceDevice *source = contribution.Element->AsIndependentSource();
        source != nullptr && !source->IsVoltageSource()) {
        return FindSourcePhasors(context, *static_cast<const CurrentSourceDevice *>(source), contribution.Terminal);
    }
    return FindLinearDevicePhasors(context, *contribution.Element, contribution.Terminal);
}

void FillCurrents(HbWorkspace &ws,
                  const CompiledCircuit &compiled,
                  const HarmonicBalanceConfig &config,
                  const std::span<const SpectralSlot> slots,
                  const UnknownHarmonics &unknowns,
                  HarmonicBalanceResult &result) {
    const auto h_count = slots.size();
    CurrentContext context{.Ws = ws,
                           .Config = config,
                           .Unknowns = unknowns,
                           .CurrentSamples = std::vector<double>(ws.SampleCount),
                           .ChargeSamples = std::vector<double>(ws.SampleCount),
                           .ChargeCoeffs = {}};
    result.CurrentPhasors.resize(compiled.Currents.size());
    result.CurrentWaveforms.resize(compiled.Currents.size());

    for (std::size_t idx = 0; idx < compiled.Currents.size(); ++idx) {
        const CurrentRef &ref = compiled.Currents[idx];
        result.CurrentPhasors[idx].Name = ref.Name;
        result.CurrentWaveforms[idx].Name = ref.Name;

        std::vector<std::complex<double>> total_artificial(h_count, {0.0, 0.0});
        for (const CurrentContribution &contribution : ref.Contributions) {
            const std::vector<std::complex<double>> phasors = FindContributionPhasors(context, contribution);
            for (std::size_t k = 0; k < h_count; ++k) {
                total_artificial[k] += phasors[k];
            }
        }

        result.CurrentPhasors[idx].Phasors = OrderPhasors(total_artificial, slots);
        if (!config.SecondTone.has_value()) {
            const std::vector<double> coeffs = PhasorsToCoefficients(result.CurrentPhasors[idx].Phasors);
            (void)ws.Plan.HarmonicsToReal(coeffs, result.CurrentWaveforms[idx].Values, ws.FftScratch);
        } else {
            result.CurrentWaveforms[idx].Values =
                EvaluatePhasorSumWaveform(result.CurrentPhasors[idx].Phasors, result.Frequencies, result.Times);
        }
    }
}

bool IsBoundaryProduct(const MixingProduct product, const int first_harmonics, const HarmonicBalanceTone &second) {
    const int abs1 = std::abs(product.Tone1Order);
    const int abs2 = std::abs(product.Tone2Order);
    if (second.Truncation == MixingTruncation::DIAMOND) {
        return first_harmonics >= 2 && (abs1 + abs2) == first_harmonics;
    }
    return (first_harmonics >= 2 && abs1 == first_harmonics) || (second.Harmonics >= 2 && abs2 == second.Harmonics);
}

std::optional<std::string> FindTwoToneTruncationWarning(const HarmonicBalanceResult &result,
                                                        const int first_harmonics,
                                                        const HarmonicBalanceTone &second,
                                                        const int node_count) {
    for (int node = 1; node < node_count; ++node) {
        const auto &phasors = result.NodePhasors[static_cast<std::size_t>(node)];
        double v_carrier = 0.0;
        double v_boundary = 0.0;
        MixingProduct worst_product;
        for (std::size_t i = 1; i < result.Products.size(); ++i) {
            const MixingProduct p = result.Products[i];
            const double mag = std::abs(phasors[i]);
            if ((std::abs(p.Tone1Order) == 1 && p.Tone2Order == 0)
                || (p.Tone1Order == 0 && std::abs(p.Tone2Order) == 1)) {
                v_carrier = std::max(v_carrier, mag);
            }
            if (IsBoundaryProduct(p, first_harmonics, second) && mag > v_boundary) {
                v_boundary = mag;
                worst_product = p;
            }
        }
        if (v_carrier > MIN_FUNDAMENTAL_FOR_TRUNCATION && v_boundary > TRUNCATION_SHARE * v_carrier) {
            return std::format(
                "Mixing product ({}, {}) still carries {:.2f}% of the carrier at node {}; consider increasing "
                "Harmonics",
                worst_product.Tone1Order,
                worst_product.Tone2Order,
                PERCENT * v_boundary / v_carrier,
                node);
        }
    }
    return std::nullopt;
}

/**
 * @brief   Finds the first node whose highest harmonic or boundary mixing product still carries a share of the carrier.
 */
std::optional<std::string>
FindTruncationWarning(const HarmonicBalanceResult &result, const HarmonicBalanceConfig &config, const int node_count) {
    if (config.SecondTone.has_value()) {
        return FindTwoToneTruncationWarning(result, config.Harmonics, *config.SecondTone, node_count);
    }
    if (config.Harmonics < 2) {
        return std::nullopt;
    }
    for (int node = 1; node < node_count; ++node) {
        const auto &phasors = result.NodePhasors[static_cast<std::size_t>(node)];
        const double v1 = std::abs(phasors[1]);
        const double vh = std::abs(phasors[static_cast<std::size_t>(config.Harmonics)]);
        if (v1 > MIN_FUNDAMENTAL_FOR_TRUNCATION && vh > TRUNCATION_SHARE * v1) {
            return std::format(
                "Harmonic {} still carries {:.2f}% of the fundamental at node {}; consider increasing Harmonics",
                config.Harmonics,
                PERCENT * vh / v1,
                node);
        }
    }
    return std::nullopt;
}

} // namespace

/**
 * @brief   Assembles the result of a balance from the harmonics of the unknowns.
 * @param[in,out] ws        Workspace whose scratch buffers are used, and whose nonlinear devices are stamped.
 * @param[in]     compiled  The circuit, for its nodes and the currents to report.
 * @param[in]     config    Tone frequencies and harmonic orders of the balance.
 * @param[in]     x_hb      The harmonics of all unknowns.
 * @param[in]     outcome   How the balance converged.
 * @param[in]     warnings  The warnings found before the solve, which the result carries on.
 * @return  The frequencies, node spectra and waveforms, and the spectra and waveforms of the currents.
 */
HarmonicBalanceResult BuildHarmonicBalanceResult(HbWorkspace &ws,
                                                 const CompiledCircuit &compiled,
                                                 const HarmonicBalanceConfig &config,
                                                 const std::vector<double> &x_hb,
                                                 const HbSolveOutcome &outcome,
                                                 std::vector<std::string> warnings) {
    const std::vector<SpectralSlot> slots = MakeSpectralOrder(ws, config);
    HarmonicBalanceResult result;
    FillAxes(ws, config, slots, result);
    FillNodeSpectra(ws, compiled, config, slots, x_hb, result);

    // The linear devices read the harmonics of every unknown, the nonlinear ones its time samples
    const UnknownHarmonics unknowns = FindUnknownHarmonics(ws, x_hb);
    PrepareDeviceStates(ws, x_hb, unknowns.Dc);
    FillCurrents(ws, compiled, config, slots, unknowns, result);

    if (std::optional<std::string> warning = FindTruncationWarning(result, config, compiled.CircuitNodeCount)) {
        warnings.push_back(std::move(*warning));
    }

    result.Warnings = std::move(warnings);
    result.Iterations = outcome.Iterations;
    result.Strategy = outcome.Strategy;
    return result;
}

} // namespace Nodalys
