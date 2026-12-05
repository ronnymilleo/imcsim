/**
 * @file    two_tone_measures.cpp
 * @brief   Derived RF metrics from a single-point two-tone harmonic balance: IM3, IIP3/OIP3 and mixer conversion gain.
 */

#include "simulation/two_tone_measures.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace Core {

namespace {

constexpr double WATTS_PER_MILLIWATT = 1e-3;
constexpr double POWER_FLOOR_DBM = -300.0;
constexpr double DECIBEL_FLOOR = -160.0;
constexpr double INTERCEPT_FLOOR_DBM = -240.0;
constexpr double CARRIER_NOISE_FLOOR = 1e-12;
constexpr double AMPLITUDE_RATIO_FLOOR = 1e-8;

std::optional<std::size_t> FindProductIndex(const std::span<const MixingProduct> products, const MixingProduct target) {
    const MixingProduct flipped{.Tone1Order = -target.Tone1Order, .Tone2Order = -target.Tone2Order};
    for (std::size_t index = 1; index < products.size(); ++index) {
        if (products[index] == target || products[index] == flipped) {
            return index;
        }
    }
    return std::nullopt;
}

double MagnitudeAt(const std::span<const std::complex<double>> phasors, const std::size_t index) {
    return index < phasors.size() ? std::abs(phasors[index]) : 0.0;
}

double RatioDecibels(const double output_mag, const double reference_mag) {
    if (reference_mag <= CARRIER_NOISE_FLOOR) {
        return DECIBEL_FLOOR;
    }
    const double ratio = std::max(output_mag / reference_mag, AMPLITUDE_RATIO_FLOOR);
    return std::max(DECIBEL_FLOOR, 20.0 * std::log10(ratio));
}

double PeakVoltageToWatts(const double peak_volts, const double reference_ohms) {
    return (peak_volts * peak_volts) / (2.0 * reference_ohms);
}

double WattsToDbm(const double power_watts) {
    if (power_watts <= 0.0) {
        return POWER_FLOOR_DBM;
    }
    return 10.0 * std::log10(power_watts / WATTS_PER_MILLIWATT);
}

double ComputePerTonePowerDbm(const std::span<const std::complex<double>> phasors,
                              const std::size_t tone1_idx,
                              const std::size_t tone2_idx,
                              const double reference_ohms) {
    const double p1 = PeakVoltageToWatts(MagnitudeAt(phasors, tone1_idx), reference_ohms);
    const double p2 = PeakVoltageToWatts(MagnitudeAt(phasors, tone2_idx), reference_ohms);
    return WattsToDbm(0.5 * (p1 + p2));
}

std::optional<double> CombineWorst(const std::optional<double> a, const std::optional<double> b) {
    if (a && b) {
        return std::max(*a, *b);
    }
    return a ? a : b;
}

} // namespace

/**
 * @brief   Computes lower `(2, -1)` and upper `(-1, 2)` IM3 suppression in dBc for a single two-tone spectrum.
 * @param[in] phasors   Spectral phasors aligned with `products`.
 * @param[in] products  Mixing orders `(m1, m2)` from a two-tone harmonic balance.
 * @return  Present IM3 sidebands and worst-case dBc relative to the strongest fundamental tone `(1, 0)` or `(0, 1)`.
 */
TraceIm3 ComputeTraceIm3(const std::span<const std::complex<double>> phasors,
                         const std::span<const MixingProduct> products) {
    TraceIm3 im3;
    if (products.empty()) {
        return im3;
    }
    const std::optional<std::size_t> t1 = FindProductIndex(products, {.Tone1Order = 1, .Tone2Order = 0});
    const std::optional<std::size_t> t2 = FindProductIndex(products, {.Tone1Order = 0, .Tone2Order = 1});
    const double carrier = std::max(t1 ? MagnitudeAt(phasors, *t1) : 0.0, t2 ? MagnitudeAt(phasors, *t2) : 0.0);
    if (carrier <= CARRIER_NOISE_FLOOR) {
        return im3;
    }
    if (const std::optional<std::size_t> low = FindProductIndex(products, {.Tone1Order = 2, .Tone2Order = -1})) {
        im3.Im3LowDbc = RatioDecibels(MagnitudeAt(phasors, *low), carrier);
    }
    if (const std::optional<std::size_t> high = FindProductIndex(products, {.Tone1Order = -1, .Tone2Order = 2})) {
        im3.Im3HighDbc = RatioDecibels(MagnitudeAt(phasors, *high), carrier);
    }
    im3.WorstIm3Dbc = CombineWorst(im3.Im3LowDbc, im3.Im3HighDbc);
    return im3;
}

/**
 * @brief   Computes single-point IM3, gain, IIP3 and OIP3 from input and output phasor spectra.
 * @param[in] input_phasors          Input node or source phasors aligned with `products`.
 * @param[in] output_phasors         Output node phasors aligned with `products`.
 * @param[in] products               Two-tone mixing product orders.
 * @param[in] input_reference_ohms   Input reference impedance in ohms (positive).
 * @param[in] output_reference_ohms  Output reference impedance in ohms (positive).
 * @return  Single-point metrics, or none when fundamentals or IM3 products are missing or impedances are invalid.
 */
std::optional<SinglePointIntercept>
ComputeSinglePointIntercept(const std::span<const std::complex<double>> input_phasors,
                            const std::span<const std::complex<double>> output_phasors,
                            const std::span<const MixingProduct> products,
                            const double input_reference_ohms,
                            const double output_reference_ohms) {
    if (!std::isfinite(input_reference_ohms) || input_reference_ohms <= 0.0 || !std::isfinite(output_reference_ohms)
        || output_reference_ohms <= 0.0) {
        return std::nullopt;
    }
    const std::optional<std::size_t> t1 = FindProductIndex(products, {.Tone1Order = 1, .Tone2Order = 0});
    const std::optional<std::size_t> t2 = FindProductIndex(products, {.Tone1Order = 0, .Tone2Order = 1});
    const std::optional<std::size_t> low = FindProductIndex(products, {.Tone1Order = 2, .Tone2Order = -1});
    const std::optional<std::size_t> high = FindProductIndex(products, {.Tone1Order = -1, .Tone2Order = 2});
    if (!t1 || !t2 || (!low && !high)) {
        return std::nullopt;
    }

    const double input_dbm = ComputePerTonePowerDbm(input_phasors, *t1, *t2, input_reference_ohms);
    const double output_dbm = ComputePerTonePowerDbm(output_phasors, *t1, *t2, output_reference_ohms);
    if (output_dbm <= INTERCEPT_FLOOR_DBM) {
        return std::nullopt;
    }

    const auto sideband_dbc = [&](const std::optional<std::size_t> idx) -> std::optional<double> {
        if (!idx) {
            return std::nullopt;
        }
        const double im3_dbm = WattsToDbm(PeakVoltageToWatts(MagnitudeAt(output_phasors, *idx), output_reference_ohms));
        return im3_dbm - output_dbm;
    };
    const std::optional<double> low_dbc = sideband_dbc(low);
    const std::optional<double> high_dbc = sideband_dbc(high);
    const std::optional<double> worst_dbc = CombineWorst(low_dbc, high_dbc);
    if (!worst_dbc) {
        return std::nullopt;
    }

    SinglePointIntercept result{.InputPowerDbm = input_dbm,
                                .OutputPowerDbm = output_dbm,
                                .GainDecibels = output_dbm - input_dbm,
                                .Im3LowDbc = low_dbc,
                                .Im3HighDbc = high_dbc,
                                .WorstIm3Dbc = *worst_dbc};
    if (output_dbm + *worst_dbc > INTERCEPT_FLOOR_DBM) {
        result.OutputInterceptDbm = output_dbm - *worst_dbc / 2.0;
        if (input_dbm > INTERCEPT_FLOOR_DBM) {
            result.InputInterceptDbm = input_dbm - *worst_dbc / 2.0;
        }
    }
    return result;
}

/**
 * @brief   Computes mixer voltage conversion gain (and optional power conversion gain) from RF input to IF output.
 * @param[in] rf_phasors             Phasor spectrum of the RF input node or trace.
 * @param[in] if_phasors             Phasor spectrum of the IF output node or trace.
 * @param[in] frequencies            Frequencies in Hz aligned with `products`.
 * @param[in] products               Two-tone mixing product orders.
 * @param[in] rf_tone                Zero-based index of the RF tone (`0` for Tone 1, `1` for Tone 2).
 * @param[in] sideband               Difference (`|f1 - f2|`) or sum (`f1 + f2`) IF output product.
 * @param[in] input_reference_ohms   Optional RF reference impedance in ohms for power gain.
 * @param[in] output_reference_ohms  Optional IF load impedance in ohms for power gain.
 * @return  Conversion gain metrics, or none when the RF/IF spectral bins are absent or the RF magnitude is zero.
 */
std::optional<MixerConversionGain> ComputeMixerConversionGain(const std::span<const std::complex<double>> rf_phasors,
                                                              const std::span<const std::complex<double>> if_phasors,
                                                              const std::span<const double> frequencies,
                                                              const std::span<const MixingProduct> products,
                                                              const int rf_tone,
                                                              const ConversionSideband sideband,
                                                              const std::optional<double> input_reference_ohms,
                                                              const std::optional<double> output_reference_ohms) {
    const MixingProduct rf_product = rf_tone == 1 ? MixingProduct{.Tone1Order = 0, .Tone2Order = 1}
                                                  : MixingProduct{.Tone1Order = 1, .Tone2Order = 0};
    const MixingProduct if_product = sideband == ConversionSideband::SUM
                                       ? MixingProduct{.Tone1Order = 1, .Tone2Order = 1}
                                       : MixingProduct{.Tone1Order = 1, .Tone2Order = -1};
    const std::optional<std::size_t> rf_idx = FindProductIndex(products, rf_product);
    const std::optional<std::size_t> if_idx = FindProductIndex(products, if_product);
    if (!rf_idx || !if_idx || *rf_idx >= frequencies.size() || *if_idx >= frequencies.size()) {
        return std::nullopt;
    }

    const double rf_mag = MagnitudeAt(rf_phasors, *rf_idx);
    if (rf_mag <= CARRIER_NOISE_FLOOR) {
        return std::nullopt;
    }
    const double if_mag = MagnitudeAt(if_phasors, *if_idx);
    const double voltage_gain_db = RatioDecibels(if_mag, rf_mag);

    std::optional<double> power_gain_db;
    if (input_reference_ohms && output_reference_ohms && std::isfinite(*input_reference_ohms)
        && *input_reference_ohms > 0.0 && std::isfinite(*output_reference_ohms) && *output_reference_ohms > 0.0) {
        power_gain_db = voltage_gain_db + 10.0 * std::log10(*input_reference_ohms / *output_reference_ohms);
    }

    return MixerConversionGain{.InputFrequencyHertz = frequencies[*rf_idx],
                               .OutputFrequencyHertz = frequencies[*if_idx],
                               .InputMagnitude = rf_mag,
                               .OutputMagnitude = if_mag,
                               .VoltageGainDecibels = voltage_gain_db,
                               .PowerGainDecibels = power_gain_db};
}

} // namespace Core
