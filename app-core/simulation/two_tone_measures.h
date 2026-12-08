/**
 * @file    two_tone_measures.h
 * @brief   Derived RF metrics from a single-point two-tone harmonic balance: IM3, IIP3/OIP3 and mixer conversion gain.
 */

#ifndef IMCSIM_TWO_TONE_MEASURES_H
#define IMCSIM_TWO_TONE_MEASURES_H

#include "simulation/simulation_results.h"
#include <complex>
#include <optional>
#include <span>

namespace Core {

/// Default reference impedance in ohms used when referring node voltages to dBm powers.
inline constexpr double DEFAULT_TWO_TONE_REFERENCE_OHMS = 50.0;

/**
 * @enum    ConversionSideband
 * @brief   Which first-order mixing product is treated as the IF output of a mixer.
 */
enum class ConversionSideband {
    DIFFERENCE, ///< Downconversion product \f$|f_1 - f_2|\f$ at `(1, -1)` or `(-1, 1)`.
    SUM         ///< Upconversion product \f$f_1 + f_2\f$ at `(1, 1)`.
};

/**
 * @struct  TraceIm3
 * @brief   Third-order intermodulation levels in dBc of a single two-tone spectral trace.
 */
struct TraceIm3 {
    std::optional<double> Im3LowDbc;  ///< `(2, -1)` relative to the trace carrier, or none if absent.
    std::optional<double> Im3HighDbc; ///< `(-1, 2)` relative to the trace carrier, or none if absent.
    std::optional<double> WorstIm3Dbc;
};

/**
 * @struct  SinglePointIntercept
 * @brief   Single-point IM3, gain and extrapolated IIP3/OIP3 referred to chosen input and output impedances.
 */
struct SinglePointIntercept {
    double InputPowerDbm = 0.0;
    double OutputPowerDbm = 0.0;
    double GainDecibels = 0.0;
    std::optional<double> Im3LowDbc;
    std::optional<double> Im3HighDbc;
    double WorstIm3Dbc = 0.0;
    std::optional<double> InputInterceptDbm;
    std::optional<double> OutputInterceptDbm;
};

/**
 * @struct  MixerConversionGain
 * @brief   Mixer voltage conversion gain (and optional power conversion gain) from an RF tone to an IF sideband.
 */
struct MixerConversionGain {
    double InputFrequencyHertz = 0.0;
    double OutputFrequencyHertz = 0.0;
    double InputMagnitude = 0.0;
    double OutputMagnitude = 0.0;
    double VoltageGainDecibels = 0.0;
    std::optional<double> PowerGainDecibels;
};

// Intermodulation and single-point IP3
[[nodiscard]] TraceIm3 ComputeTraceIm3(std::span<const std::complex<double>> phasors,
                                       std::span<const MixingProduct> products);
[[nodiscard]] std::optional<SinglePointIntercept>
ComputeSinglePointIntercept(std::span<const std::complex<double>> input_phasors,
                            std::span<const std::complex<double>> output_phasors,
                            std::span<const MixingProduct> products,
                            double input_reference_ohms = DEFAULT_TWO_TONE_REFERENCE_OHMS,
                            double output_reference_ohms = DEFAULT_TWO_TONE_REFERENCE_OHMS);

// Mixer conversion gain
[[nodiscard]] std::optional<MixerConversionGain>
ComputeMixerConversionGain(std::span<const std::complex<double>> rf_phasors,
                           std::span<const std::complex<double>> if_phasors,
                           std::span<const double> frequencies,
                           std::span<const MixingProduct> products,
                           int rf_tone,
                           ConversionSideband sideband,
                           std::optional<double> input_reference_ohms = std::nullopt,
                           std::optional<double> output_reference_ohms = std::nullopt);

} // namespace Core

#endif // IMCSIM_TWO_TONE_MEASURES_H
