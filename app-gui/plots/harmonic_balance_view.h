/**
 * @file    harmonic_balance_view.h
 * @brief   Derived views of a harmonic balance result: scaled spectra, tiled waveforms, harmonic tables and CSV/figure
 *          exports.
 */

#ifndef IMCSIM_HARMONIC_BALANCE_VIEW_H
#define IMCSIM_HARMONIC_BALANCE_VIEW_H

#include "plots/plot_export.h"
#include "schematic/preferences.h"
#include "schematic/schematic.h"
#include "simulation/simulation_results.h"
#include <complex>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace GUI {

/// Floor used when converting near-zero harmonic magnitudes to decibels.
inline constexpr double HARMONIC_DECIBEL_FLOOR = -160.0;
/// Maximum number of fundamental periods shown in the reconstructed waveform plot.
inline constexpr int MAX_HARMONIC_WAVEFORM_CYCLES = 3;

/**
 * @enum    HarmonicScale
 * @brief   Vertical scale of the harmonic spectrum plot.
 */
enum class HarmonicScale {
    LINEAR,
    DECIBEL,
    DBC
};

/**
 * @struct  HarmonicTableRow
 * @brief   One spectral entry of a signal's spectrum, with magnitude in linear units, dB, dBc and phase in degrees.
 */
struct HarmonicTableRow {
    std::size_t Order = 0; ///< Harmonic index in one-tone mode, or total mixing order |m1| + |m2| in two-tone mode.
    std::optional<Core::MixingProduct> Product; ///< Mixing orders (m1, m2) in two-tone mode, or none in one-tone mode.
    double FrequencyHertz = 0.0;
    /// Peak or RMS magnitude for AC bins (by preference), or absolute DC level for bin 0.
    double MagnitudeLinear = 0.0;
    double MagnitudeDecibels = HARMONIC_DECIBEL_FLOOR;
    double MagnitudeDbc = HARMONIC_DECIBEL_FLOOR;
    double PhaseDegrees = 0.0;
};

/**
 * @struct  HarmonicTraceSummary
 * @brief   Summary and full spectral table of one measured voltage or current.
 */
struct HarmonicTraceSummary {
    std::string Label;
    std::string Unit;
    bool IsCurrent = false;
    double DcValue = 0.0; ///< Signed DC component X_0.
    /// Total harmonic distortion in percent across harmonics >= 2 relative to the fundamental (one-tone mode).
    double ThdPercent = 0.0;
    double Tone1Magnitude = 0.0;       ///< Scaled magnitude of the (1, 0) fundamental carrier in two-tone mode.
    double Tone2Magnitude = 0.0;       ///< Scaled magnitude of the (0, 1) second-tone carrier in two-tone mode.
    std::optional<double> Im3LowDbc;   ///< Lower (2, -1) IM3 in dBc relative to the stronger carrier, or none.
    std::optional<double> Im3HighDbc;  ///< Upper (-1, 2) IM3 in dBc relative to the stronger carrier, or none.
    std::optional<double> WorstIm3Dbc; ///< Larger (less negative) of the two IM3 sidebands, or none.
    std::vector<HarmonicTableRow> Rows;
};

/**
 * @struct  HarmonicWaveformTrace
 * @brief   One tiled periodic waveform trace prepared for plotting or figure export.
 */
struct HarmonicWaveformTrace {
    std::string Label;
    bool IsCurrent = false;
    /// Node index for voltages, or index into HarmonicBalance::CurrentWaveforms for currents (preserves color order).
    std::size_t SourceIndex = 0;
    std::vector<double> Values;
};

/**
 * @struct  HarmonicWaveformSet
 * @brief   Shared periodic time axis and all measured voltage and current waveform traces.
 */
struct HarmonicWaveformSet {
    std::vector<double> Times;
    std::vector<HarmonicWaveformTrace> Traces;
};

// Spectrum conversions
std::string FormatMixingProduct(Core::MixingProduct product);
double ScaleHarmonicMagnitude(std::complex<double> phasor, std::size_t order, HarmonicAmplitudeUnit unit);
double ToHarmonicDecibels(double scaled_magnitude);
double ToHarmonicDbc(std::complex<double> phasor, double fundamental_magnitude);
std::vector<double> ListSpectrumValues(std::span<const std::complex<double>> phasors,
                                       HarmonicAmplitudeUnit unit,
                                       HarmonicScale scale,
                                       std::span<const Core::MixingProduct> products = {});

// Waveform tiling and window evaluation
std::vector<double> TilePeriodicTimes(std::span<const double> times, double fundamental_frequency, int cycles);
std::vector<double> TilePeriodicValues(std::span<const double> values, int cycles);
HarmonicWaveformSet BuildHarmonicWaveforms(const Core::HarmonicBalance &result, Schematic &schematic, int cycles);
double DefaultTwoToneWindowSeconds(const Core::HarmonicBalance &result);
HarmonicWaveformSet
BuildTwoToneWaveforms(const Core::HarmonicBalance &result, Schematic &schematic, double window_seconds);

// Summaries and exports
HarmonicTraceSummary BuildHarmonicTraceSummary(std::string label,
                                               std::string unit,
                                               bool is_current,
                                               std::span<const std::complex<double>> phasors,
                                               std::span<const double> frequencies,
                                               HarmonicAmplitudeUnit unit_kind,
                                               std::span<const Core::MixingProduct> products = {});
std::vector<HarmonicTraceSummary>
BuildHarmonicSummaries(const Core::HarmonicBalance &result, Schematic &schematic, HarmonicAmplitudeUnit unit_kind);
std::string BuildHarmonicBalanceCsv(const Core::HarmonicBalance &result,
                                    Schematic &schematic,
                                    HarmonicAmplitudeUnit unit_kind,
                                    const std::optional<double> &window_seconds = std::nullopt);
ExportFigure BuildHarmonicBalanceFigure(const Core::HarmonicBalance &result,
                                        Schematic &schematic,
                                        int cycles,
                                        const std::optional<ExportRange> &view);
ExportFigure BuildTwoToneHarmonicBalanceFigure(const Core::HarmonicBalance &result,
                                               Schematic &schematic,
                                               double window_seconds,
                                               const std::optional<ExportRange> &view);

} // namespace GUI

#endif // IMCSIM_HARMONIC_BALANCE_VIEW_H
