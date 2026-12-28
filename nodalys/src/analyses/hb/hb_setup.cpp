/**
 * @file    hb_setup.cpp
 * @brief   Checks a circuit for harmonic balance and prepares its linear part and its excitation.
 */

#include "analyses/hb/hb_setup.h"

#include "analyses/hb/hb_mixing.h"
#include "linear/fft.h"
#include <algorithm>
#include <cmath>
#include <format>
#include <span>
#include <string_view>

namespace Nodalys {

namespace {

constexpr std::size_t MIN_AUTO_SAMPLES = 16;
constexpr std::size_t MAX_DENSE_UNKNOWNS_WARNING = 1500;
/// Most unknowns the dense harmonic Jacobian may hold: 4000^2 doubles are 128 MB, and each Newton iteration factors it
/// in seconds; a larger system would take the memory and the time of a run nobody waits for.
constexpr std::size_t MAX_DENSE_UNKNOWNS = 4000;

/**
 * @brief   Checks that a source is periodic and runs at a kept harmonic of one of the tones.
 */
std::expected<void, std::string> CheckSourcePeriodicity(const SourcePeriodicity &periodicity,
                                                        const std::string_view kind_label,
                                                        const HarmonicBalanceConfig &config) {
    if (!periodicity.IsSupportedInHb) {
        return std::unexpected(
            std::format("Harmonic Balance does not support non-periodic or damped {} sources", kind_label));
    }
    if (periodicity.Kind == SourceWaveformKind::DC || periodicity.Frequency <= 0.0) {
        return {};
    }
    if (const std::expected<SourceTone, std::string> assigned = AssignSourceTone(config, periodicity.Frequency);
        !assigned) {
        return std::unexpected(assigned.error());
    }
    return {};
}

/**
 * @brief   Samples the independent sources of one tone over one cycle of that tone and adds their kept harmonics to
 *          their artificial slots in `BaseRhsHarmonics`.
 */
void AddToneExcitation(HbWorkspace &ws,
                       const std::span<IndependentSourceDevice *const> sources,
                       const double period,
                       const int max_harmonic,
                       const int artificial_step) {
    if (sources.empty()) {
        return;
    }
    const std::vector<double> zero_x(static_cast<std::size_t>(ws.UnknownCount), 0.0);
    MnaSystem rhs_probe(ws.IsNodeUnknown);
    std::vector<double> rhs_samples(static_cast<std::size_t>(ws.UnknownCount) * ws.SampleCount, 0.0);
    for (std::size_t m = 0; m < ws.SampleCount; ++m) {
        rhs_probe.Clear();
        const double t_m = static_cast<double>(m) * period / static_cast<double>(ws.SampleCount);
        const TimeContext steady_state{.IsPeriodicSteadyState = true, .Time = t_m};
        for (IndependentSourceDevice *source : sources) {
            source->Stamp(rhs_probe, zero_x, steady_state);
        }
        const std::vector<double> &rhs = rhs_probe.Rhs();
        for (int u = 0; u < ws.UnknownCount; ++u) {
            rhs_samples[static_cast<std::size_t>(u) * ws.SampleCount + m] = rhs[static_cast<std::size_t>(u)];
        }
    }

    std::vector<double> series(ws.SampleCount);
    for (int u = 0; u < ws.UnknownCount; ++u) {
        const std::size_t base = static_cast<std::size_t>(u) * ws.SampleCount;
        std::copy_n(rhs_samples.data() + base, ws.SampleCount, series.data());
        (void)ws.Plan.RealToHarmonics(series, max_harmonic, ws.CoeffsScratch, ws.FftScratch);
        ws.BaseRhsHarmonics[ws.Index(u, 0)] += ws.CoeffsScratch[0];
        for (int h = 1; h <= max_harmonic; ++h) {
            const int k = artificial_step * h;
            ws.BaseRhsHarmonics[ws.Index(u, 2 * k - 1)] += ws.CoeffsScratch[static_cast<std::size_t>(2 * h - 1)];
            ws.BaseRhsHarmonics[ws.Index(u, 2 * k)] += ws.CoeffsScratch[static_cast<std::size_t>(2 * h)];
        }
    }
}

} // namespace

/**
 * @brief   Finds the periodic pulse or clock whose edge is faster than the time grid of its tone.
 * @param[in] compiled      The circuit, whose sources are looked at in device order.
 * @param[in] config        Tone frequencies of the balance.
 * @param[in] sample_count  Samples of the period.
 * @return  The warning for the first such source, or empty when every edge is resolved.
 * @note    The sources must have passed ValidateDevices().
 */
std::optional<std::string> FindSharpEdgeWarning(const CompiledCircuit &compiled,
                                                const HarmonicBalanceConfig &config,
                                                const std::size_t sample_count) {
    for (const std::unique_ptr<Device> &device : compiled.Devices) {
        const IndependentSourceDevice *source = device->AsIndependentSource();
        if (source == nullptr) {
            continue;
        }
        const SourcePeriodicity &periodicity = source->GetPeriodicity();
        if (!periodicity.IsSupportedInHb || periodicity.Frequency <= 0.0) {
            continue;
        }
        const bool is_edged =
            periodicity.Kind == SourceWaveformKind::PULSE || periodicity.Kind == SourceWaveformKind::CLOCK;
        if (!is_edged) {
            continue;
        }
        const std::expected<SourceTone, std::string> assigned = AssignSourceTone(config, periodicity.Frequency);
        const double tone_freq = ToneFrequency(config, assigned ? assigned->Tone : 0);
        const double sample_dt = 1.0 / (tone_freq * static_cast<double>(sample_count));
        if (periodicity.MinEdgeTime < sample_dt) {
            return std::format(
                "A periodic pulse/clock edge ({:.3g} s) is faster than the time grid ({:.3g} s); increase Samples or "
                "Harmonics to reduce Gibbs/aliasing distortion",
                periodicity.MinEdgeTime,
                sample_dt);
        }
    }
    return std::nullopt;
}

/**
 * @brief   Validates the tones and sample count of the configuration, or picks a sample count when automatic.
 * @param[in] config  Tone frequencies, harmonic orders and samples (zero for automatic).
 * @return  The number of samples of the period, a power of two, or the reason the configuration is refused.
 */
std::expected<std::size_t, std::string> ValidateAndResolveSampleCount(const HarmonicBalanceConfig &config) {
    if (!std::isfinite(config.FundamentalFrequency) || config.FundamentalFrequency <= 0.0) {
        return std::unexpected("Harmonic Balance requires a positive finite fundamental frequency");
    }
    if (config.Harmonics < 0) {
        return std::unexpected("Harmonic Balance requires a non-negative number of harmonics");
    }
    if (const std::expected<void, std::string> second = ValidateSecondTone(config); !second) {
        return std::unexpected(second.error());
    }
    const std::size_t harmonics = CountArtificialHarmonics(config);
    if (harmonics > MAX_DENSE_UNKNOWNS) {
        return std::unexpected(std::format(
            "Harmonic balance keeps {} harmonics/products, more than the dense solver can hold; use fewer harmonics",
            harmonics));
    }
    if (config.Samples == 0) {
        const std::size_t min_samples = std::max(MIN_AUTO_SAMPLES, std::size_t{4} * harmonics);
        return NextPowerOfTwo(min_samples);
    }
    if (config.Samples < 0 || !IsPowerOfTwo(static_cast<std::size_t>(config.Samples))) {
        return std::unexpected("Harmonic Balance sample count must be a positive power of two");
    }
    const auto sample_count = static_cast<std::size_t>(config.Samples);
    if (sample_count <= std::size_t{2} * harmonics) {
        return std::unexpected(
            std::format("Harmonic Balance sample count ({}) must exceed twice the {} ({}) to prevent aliasing",
                        sample_count,
                        config.SecondTone.has_value() ? "artificial harmonic count" : "harmonic count",
                        harmonics));
    }
    return sample_count;
}

/**
 * @brief   Checks that every device can take part in a harmonic balance.
 * @param[in] compiled  The circuit, whose devices are looked at in order.
 * @param[in] config    Tone frequencies and harmonic orders that the sources must fit.
 * @return  Nothing, or the first reason a source or a device is refused.
 */
std::expected<void, std::string> ValidateDevices(const CompiledCircuit &compiled, const HarmonicBalanceConfig &config) {
    for (const std::unique_ptr<Device> &device : compiled.Devices) {
        if (const IndependentSourceDevice *source = device->AsIndependentSource()) {
            const std::string_view kind_label = source->IsVoltageSource() ? "voltage" : "current";
            if (auto ok = CheckSourcePeriodicity(source->GetPeriodicity(), kind_label, config); !ok) {
                return std::unexpected(ok.error());
            }
        } else if (const NonlinearDevice *nonlinear = device->AsNonlinear();
                   nonlinear != nullptr && !nonlinear->SupportsHarmonicBalance()) {
            return std::unexpected("Harmonic Balance does not support hysteretic switches, relays, bucket-brigade "
                                   "delay lines, BBD clock drivers, or switched charge pumps, nor a behavioral source "
                                   "that reads time");
        }
    }
    return {};
}

/**
 * @brief   Refuses a system too large for the dense Jacobian, and warns about one that will be slow.
 * @param[in]  unknown_count  MNA unknowns of the circuit.
 * @param[in]  harmonics      Positive harmonics or mixing products of the expansion.
 * @param[out] warnings       Receives the warning for a large system.
 * @return  Nothing, or the reason the system is refused.
 */
std::expected<void, std::string>
ValidateSystemSize(const int unknown_count, const std::size_t harmonics, std::vector<std::string> &warnings) {
    const std::size_t coeffs_per_unknown = std::size_t{2} * harmonics + 1U;
    const std::size_t total_unknowns = static_cast<std::size_t>(unknown_count) * coeffs_per_unknown;
    if (total_unknowns > MAX_DENSE_UNKNOWNS) {
        return std::unexpected(std::format(
            "Harmonic balance would solve {} unknowns ({} per harmonic x {}), more than the {} it can hold; use fewer "
            "harmonics",
            total_unknowns,
            unknown_count,
            coeffs_per_unknown,
            MAX_DENSE_UNKNOWNS));
    }
    if (total_unknowns > MAX_DENSE_UNKNOWNS_WARNING) {
        warnings.push_back(std::format(
            "Harmonic Balance system has {} unknowns ({} MNA x {}); solving dense Jacobian may take noticeable time",
            total_unknowns,
            unknown_count,
            coeffs_per_unknown));
    }
    return {};
}

/**
 * @brief   Sorts the devices into linear, nonlinear and independent sources.
 * @param[in] compiled  The circuit, which must have passed ValidateDevices().
 * @return  The devices of each role, in circuit order.
 */
PartitionedCircuit PartitionDevices(const CompiledCircuit &compiled) {
    PartitionedCircuit partitioned;
    for (const std::unique_ptr<Device> &device : compiled.Devices) {
        if (IndependentSourceDevice *source = device->AsIndependentSource()) {
            partitioned.Sources.push_back(source);
        }

        if (device->AsNonlinear() == nullptr) {
            partitioned.LinearDevices.push_back(device.get());
        } else {
            partitioned.NonlinearDevices.push_back(device.get());
        }
    }
    return partitioned;
}

/**
 * @brief   Stamps the linear devices once and samples each tone's sources over one period of their tone into B.
 * @param[in,out] ws           Workspace receiving GLin, CLin and BaseRhsHarmonics.
 * @param[in]     partitioned  The devices by role.
 * @param[in]     config       Tone frequencies and harmonic orders of the balance.
 */
void AssembleLinearAndExcitation(HbWorkspace &ws,
                                 const PartitionedCircuit &partitioned,
                                 const HarmonicBalanceConfig &config) {
    const std::vector<double> zero_x(static_cast<std::size_t>(ws.UnknownCount), 0.0);
    ws.GLin.Clear();
    ws.CLin.Clear();
    for (Device *device : partitioned.LinearDevices) {
        device->Stamp(ws.GLin, zero_x, TimeContext{});
        device->StampAc(ws.CLin, zero_x);
        if (const FrequencyDevice *frequency_device = device->AsFrequency()) {
            ws.CLin.AddFrequencyStamp(frequency_device->MakeStamp());
        }
    }

    std::ranges::fill(ws.BaseRhsHarmonics, 0.0);
    std::vector<IndependentSourceDevice *> tone1_sources;
    std::vector<IndependentSourceDevice *> tone2_sources;
    for (IndependentSourceDevice *source : partitioned.Sources) {
        const std::expected<SourceTone, std::string> assigned =
            AssignSourceTone(config, source->GetPeriodicity().Frequency);
        if (assigned && assigned->Tone == 1) {
            tone2_sources.push_back(source);
        } else {
            tone1_sources.push_back(source);
        }
    }

    AddToneExcitation(ws,
                      tone1_sources,
                      1.0 / config.FundamentalFrequency,
                      ToneMaxHarmonic(config, 0),
                      ws.Mixing.Tone1Step);
    if (config.SecondTone.has_value()) {
        AddToneExcitation(ws,
                          tone2_sources,
                          1.0 / config.SecondTone->Frequency,
                          ToneMaxHarmonic(config, 1),
                          ws.Mixing.Tone2Step);
    }
}

} // namespace Nodalys
