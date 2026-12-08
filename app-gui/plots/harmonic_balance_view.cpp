/**
 * @file    harmonic_balance_view.cpp
 * @brief   Derived views of a harmonic balance result: scaled spectra, tiled waveforms, harmonic tables and CSV/figure
 *          exports.
 */

#include "plots/harmonic_balance_view.h"

#include "base/csv_fields.h"
#include "base/node_colors.h"
#include "imgui.h"
#include "implot.h"
#include "schematic/probing.h"
#include "simulation/two_tone_measures.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <numbers>
#include <sstream>
#include <utility>

namespace GUI {

namespace {

/// Floor amplitude matching HARMONIC_DECIBEL_FLOOR (10^(-160/20)).
constexpr double HARMONIC_MAGNITUDE_FLOOR = 1e-8;
/// Magnitude below which phase is solver noise and displays as 0 degrees.
constexpr double PHASE_NOISE_FLOOR = 1e-12;
constexpr std::size_t MIN_TWO_TONE_WAVEFORM_INTERVALS = 256;
constexpr std::size_t MAX_TWO_TONE_WAVEFORM_INTERVALS = 8192;
constexpr double SAMPLES_PER_HIGHEST_CYCLE = 16.0;

struct CsvWaveformColumn {
    std::string Label;
    std::span<const double> Values;
};

int ClampCycles(const int cycles) {
    return std::clamp(cycles, 1, MAX_HARMONIC_WAVEFORM_CYCLES);
}

bool IsFirstToneFundamental(const Core::MixingProduct product) {
    return std::abs(product.Tone1Order) == 1 && product.Tone2Order == 0;
}

bool IsSecondToneFundamental(const Core::MixingProduct product) {
    return product.Tone1Order == 0 && std::abs(product.Tone2Order) == 1;
}

/**
 * @brief   Finds the 0 dBc reference magnitude: |X_1| in one-tone mode, or the stronger carrier in two-tone mode.
 */
double FindCarrierMagnitude(const std::span<const std::complex<double>> phasors,
                            const std::span<const Core::MixingProduct> products) {
    if (products.empty()) {
        return phasors.size() > 1 ? std::abs(phasors[1]) : 0.0;
    }
    const std::size_t count = std::min(phasors.size(), products.size());
    double carrier = 0.0;
    double largest_ac = 0.0;
    for (std::size_t index = 1; index < count; ++index) {
        const double mag = std::abs(phasors[index]);
        largest_ac = std::max(largest_ac, mag);
        if (IsFirstToneFundamental(products[index]) || IsSecondToneFundamental(products[index])) {
            carrier = std::max(carrier, mag);
        }
    }
    return carrier > PHASE_NOISE_FLOOR ? carrier : largest_ac;
}

std::vector<double> EvaluatePhasorSum(const std::span<const std::complex<double>> phasors,
                                      const std::span<const double> frequencies,
                                      const std::span<const double> times) {
    std::vector<double> values(times.size(), phasors.empty() ? 0.0 : phasors[0].real());
    if (times.empty()) {
        return values;
    }
    const double dt = times.size() > 1 ? (times[1] - times[0]) : 0.0;
    const std::size_t count = std::min(phasors.size(), frequencies.size());
    for (std::size_t index = 1; index < count; ++index) {
        const std::complex<double> p = phasors[index];
        if (p.real() == 0.0 && p.imag() == 0.0) {
            continue;
        }
        const double omega = 2.0 * std::numbers::pi * frequencies[index];
        const std::complex<double> step = std::polar(1.0, omega * dt);
        std::complex<double> rot{1.0, 0.0};
        for (std::size_t m = 0; m < times.size(); ++m) {
            if ((m & 255U) == 0U) {
                rot = std::polar(1.0, omega * times[m]);
            }
            values[m] += p.real() * rot.real() - p.imag() * rot.imag();
            rot *= step;
        }
    }
    return values;
}

ExportColor ToExportColor(const ImU32 color) {
    return {static_cast<std::uint8_t>((color >> IM_COL32_R_SHIFT) & 0xFF),
            static_cast<std::uint8_t>((color >> IM_COL32_G_SHIFT) & 0xFF),
            static_cast<std::uint8_t>((color >> IM_COL32_B_SHIFT) & 0xFF)};
}

/// Fallback current colors when building figures headless without an active ImPlot context.
constexpr auto FALLBACK_CURRENT_COLORS = std::to_array<ExportColor>({
    {31, 119, 180},
    {255, 127, 14},
    {44, 160, 44},
    {214, 39, 40},
    {148, 103, 189},
    {140, 86, 75},
});

ExportColor ResolveCurrentExportColor(const std::size_t index) {
    if (ImPlot::GetCurrentContext() != nullptr) {
        return ToExportColor(GetCurrentColor(index));
    }
    return FALLBACK_CURRENT_COLORS[index % FALLBACK_CURRENT_COLORS.size()];
}

double ComputePhaseDegrees(const std::complex<double> phasor) {
    if (std::abs(phasor) <= PHASE_NOISE_FLOOR) {
        return 0.0;
    }
    const double degrees = std::arg(phasor) * (180.0 / std::numbers::pi);
    return std::abs(degrees) < PHASE_NOISE_FLOOR ? 0.0 : degrees;
}

void WriteTwoToneCsvTables(std::ostringstream &out,
                           const Core::HarmonicBalance &result,
                           const std::span<const HarmonicTraceSummary> summaries,
                           const char *amp_name) {
    out << std::format("# Tone 1 Frequency (Hz),{:.9g},Tone 2 Frequency "
                       "(Hz),{:.9g},Products,{},Samples,{},Strategy,{},Iterations,{}\n",
                       result.FundamentalFrequency,
                       result.SecondToneFrequency.value_or(0.0),
                       result.Frequencies.empty() ? 0 : result.Frequencies.size() - 1,
                       result.Times.size(),
                       QuoteCsvField(result.Strategy),
                       result.Iterations);
    out << std::format("\nSignal,Unit,DC,Tone 1 ({}),Tone 2 ({}),IM3 (dBc)\n", amp_name, amp_name);
    for (const HarmonicTraceSummary &summary : summaries) {
        const std::string im3_text = summary.WorstIm3Dbc ? std::format("{:.6g}", *summary.WorstIm3Dbc) : std::string();
        out << std::format("{},{},{:.9g},{:.9g},{:.9g},{}\n",
                           QuoteCsvField(summary.Label),
                           summary.Unit,
                           summary.DcValue,
                           summary.Tone1Magnitude,
                           summary.Tone2Magnitude,
                           im3_text);
    }
    out << std::format("\nSignal,Unit,m1,m2,Product,Order,Frequency (Hz),Magnitude ({}),Magnitude (dB),Magnitude (dBc),"
                       "Phase (deg)\n",
                       amp_name);
    for (const HarmonicTraceSummary &summary : summaries) {
        for (const HarmonicTableRow &row : summary.Rows) {
            const Core::MixingProduct product = row.Product.value_or(Core::MixingProduct{});
            out << std::format("{},{},{},{},{},{},{:.9g},{:.9g},{:.6g},{:.6g},{:.6g}\n",
                               QuoteCsvField(summary.Label),
                               summary.Unit,
                               product.Tone1Order,
                               product.Tone2Order,
                               QuoteCsvField(FormatMixingProduct(product)),
                               row.Order,
                               row.FrequencyHertz,
                               row.MagnitudeLinear,
                               row.MagnitudeDecibels,
                               row.MagnitudeDbc,
                               row.PhaseDegrees);
        }
    }
}

void WriteSingleToneCsvTables(std::ostringstream &out,
                              const Core::HarmonicBalance &result,
                              const std::span<const HarmonicTraceSummary> summaries,
                              const char *amp_name) {
    out << std::format("# Fundamental Frequency (Hz),{:.9g},Harmonics,{},Samples,{},Strategy,{},Iterations,{}\n",
                       result.FundamentalFrequency,
                       result.Frequencies.empty() ? 0 : result.Frequencies.size() - 1,
                       result.Times.size(),
                       QuoteCsvField(result.Strategy),
                       result.Iterations);
    out << "\nSignal,Unit,DC,THD (%)\n";
    for (const HarmonicTraceSummary &summary : summaries) {
        out << std::format("{},{},{:.9g},{:.6g}\n",
                           QuoteCsvField(summary.Label),
                           summary.Unit,
                           summary.DcValue,
                           summary.ThdPercent);
    }
    out << std::format("\nSignal,Unit,Order,Frequency (Hz),Magnitude ({}),Magnitude (dB),Magnitude (dBc),Phase (deg)\n",
                       amp_name);
    for (const HarmonicTraceSummary &summary : summaries) {
        for (const HarmonicTableRow &row : summary.Rows) {
            out << std::format("{},{},{},{:.9g},{:.9g},{:.6g},{:.6g},{:.6g}\n",
                               QuoteCsvField(summary.Label),
                               summary.Unit,
                               row.Order,
                               row.FrequencyHertz,
                               row.MagnitudeLinear,
                               row.MagnitudeDecibels,
                               row.MagnitudeDbc,
                               row.PhaseDegrees);
        }
    }
}

void WriteWaveformCsvTable(std::ostringstream &out,
                           const std::span<const double> times,
                           const std::span<const CsvWaveformColumn> columns) {
    if (times.empty() || columns.empty()) {
        return;
    }
    out << "\nTime (s)";
    for (const CsvWaveformColumn &column : columns) {
        out << ',' << QuoteCsvField(column.Label);
    }
    out << '\n';
    for (std::size_t sample = 0; sample < times.size(); ++sample) {
        out << std::format("{:.9g}", times[sample]);
        for (const CsvWaveformColumn &column : columns) {
            const double value = sample < column.Values.size() ? column.Values[sample] : 0.0;
            out << std::format(",{:.9g}", value);
        }
        out << '\n';
    }
}

std::vector<CsvWaveformColumn> ToCsvWaveformColumns(const HarmonicWaveformSet &waveforms) {
    std::vector<CsvWaveformColumn> columns;
    columns.reserve(waveforms.Traces.size());
    for (const HarmonicWaveformTrace &trace : waveforms.Traces) {
        columns.push_back({trace.Label, trace.Values});
    }
    return columns;
}

std::vector<CsvWaveformColumn> CollectSingleToneWaveformColumns(const Core::HarmonicBalance &result,
                                                                Schematic &schematic) {
    std::vector<CsvWaveformColumn> columns;
    for (std::size_t node = 1; node < result.NodeWaveforms.size(); ++node) {
        if (schematic.GetMeasurements().IsVoltageMeasured(static_cast<int>(node))) {
            columns.push_back(
                {GetVoltageLabel(schematic.GetConnectivity(), static_cast<int>(node)), result.NodeWaveforms[node]});
        }
    }
    for (const Core::ComponentTrace &current : result.CurrentWaveforms) {
        if (schematic.GetMeasurements().IsCurrentMeasured(current.Name)) {
            columns.push_back({std::format("I({})", current.Name), current.Values});
        }
    }
    return columns;
}

ExportFigure BuildWaveformFigure(HarmonicWaveformSet waveforms, const std::optional<ExportRange> &view) {
    ExportFigure figure;
    figure.XAxis = {.Name = "Time", .Unit = "s"};
    figure.Xs = std::move(waveforms.Times);
    figure.XRange = view;
    if (figure.Xs.empty()) {
        return figure;
    }

    ExportPanel panel{.Title = "Reconstructed waveforms"};
    bool has_voltages = false;
    bool has_currents = false;
    std::size_t current_axis_index = 0;
    for (HarmonicWaveformTrace &trace : waveforms.Traces) {
        if (!trace.IsCurrent) {
            if (!has_voltages) {
                panel.YAxes.push_back({.Name = "Voltage", .Unit = "V"});
                has_voltages = true;
                current_axis_index = 1;
            }
            panel.Series.push_back({.Name = trace.Label,
                                    .LegendLabel = trace.Label,
                                    .Values = std::move(trace.Values),
                                    .Axis = 0,
                                    .Color = ToExportColor(GetNodeColor(static_cast<int>(trace.SourceIndex)))});
        } else {
            if (!has_currents) {
                panel.YAxes.push_back({.Name = "Current", .Unit = "A"});
                has_currents = true;
            }
            panel.Series.push_back({.Name = trace.Label,
                                    .LegendLabel = trace.Label,
                                    .Values = std::move(trace.Values),
                                    .Axis = current_axis_index,
                                    .Color = ResolveCurrentExportColor(trace.SourceIndex),
                                    .Dashed = true});
        }
    }
    figure.Panels.push_back(std::move(panel));
    return figure;
}

} // namespace

/**
 * @brief   Formats integer mixing orders as "(m1, m2)" for plot labels, tooltips and tables.
 * @param[in] product  Mixing tone multipliers.
 * @return  Formatted label such as "(1, -1)".
 */
std::string FormatMixingProduct(const Core::MixingProduct product) {
    return std::format("({}, {})", product.Tone1Order, product.Tone2Order);
}

/**
 * @brief   Converts one complex phasor to its displayed scalar magnitude.
 * @param[in] phasor  Peak complex phasor.
 * @param[in] order   Harmonic index (0 for DC).
 * @param[in] unit    Display convention: Peak leaves harmonics unscaled; RMS divides AC harmonics by sqrt(2).
 * @return  Scalar non-negative magnitude.
 */
double
ScaleHarmonicMagnitude(const std::complex<double> phasor, const std::size_t order, const HarmonicAmplitudeUnit unit) {
    const double magnitude = std::abs(phasor);
    if (order == 0 || unit == HarmonicAmplitudeUnit::PEAK) {
        return magnitude;
    }
    return magnitude / std::numbers::sqrt2;
}

/**
 * @brief   Converts a scaled linear magnitude to decibels (dBV or dBA), floored at HARMONIC_DECIBEL_FLOOR.
 * @param[in] scaled_magnitude  Linear magnitude.
 * @return  20 * log10(scaled_magnitude), clamped below at HARMONIC_DECIBEL_FLOOR.
 */
double ToHarmonicDecibels(const double scaled_magnitude) {
    const double safe = std::max(scaled_magnitude, HARMONIC_MAGNITUDE_FLOOR);
    return std::max(HARMONIC_DECIBEL_FLOOR, 20.0 * std::log10(safe));
}

/**
 * @brief   Converts one phasor to decibels relative to the fundamental (dBc).
 * @param[in] phasor                 Complex harmonic phasor.
 * @param[in] fundamental_magnitude  Unscaled magnitude |X_1| of the fundamental.
 * @return  20 * log10(|phasor| / |X_1|), or HARMONIC_DECIBEL_FLOOR when the fundamental is zero.
 */
double ToHarmonicDbc(const std::complex<double> phasor, const double fundamental_magnitude) {
    if (fundamental_magnitude <= 0.0) {
        return HARMONIC_DECIBEL_FLOOR;
    }
    const double ratio = std::max(std::abs(phasor) / fundamental_magnitude, HARMONIC_MAGNITUDE_FLOOR);
    return std::max(HARMONIC_DECIBEL_FLOOR, 20.0 * std::log10(ratio));
}

/**
 * @brief   Extracts the spectrum values of one trace in the chosen amplitude convention and scale.
 * @param[in] phasors   Complex phasors indexed from DC (0).
 * @param[in] unit      Peak or RMS convention for AC harmonics.
 * @param[in] scale     Linear, decibels (dBV/dBA) or relative decibels (dBc).
 * @param[in] products  Mixing orders aligned with phasors for two-tone runs, or empty for one-tone runs.
 * @return  One scalar value per spectral bin.
 */
std::vector<double> ListSpectrumValues(const std::span<const std::complex<double>> phasors,
                                       const HarmonicAmplitudeUnit unit,
                                       const HarmonicScale scale,
                                       const std::span<const Core::MixingProduct> products) {
    std::vector<double> values;
    values.reserve(phasors.size());
    const double carrier = FindCarrierMagnitude(phasors, products);
    for (std::size_t order = 0; order < phasors.size(); ++order) {
        switch (scale) {
        case HarmonicScale::LINEAR:
            values.push_back(ScaleHarmonicMagnitude(phasors[order], order, unit));
            break;
        case HarmonicScale::DECIBEL:
            values.push_back(ToHarmonicDecibels(ScaleHarmonicMagnitude(phasors[order], order, unit)));
            break;
        case HarmonicScale::DBC:
            values.push_back(ToHarmonicDbc(phasors[order], carrier));
            break;
        default:
            values.push_back(0.0);
            break;
        }
    }
    return values;
}

/**
 * @brief   Repeats the one-period time grid across the requested number of cycles, closing at cycle * T0.
 * @param[in] times                  Time instants across [0, T0).
 * @param[in] fundamental_frequency  Fundamental frequency in Hz.
 * @param[in] cycles                 Number of periods to show (clamped to 1..MAX_HARMONIC_WAVEFORM_CYCLES).
 * @return  Monotonic time vector ending at cycles / fundamental_frequency.
 */
std::vector<double>
TilePeriodicTimes(const std::span<const double> times, const double fundamental_frequency, const int cycles) {
    if (times.empty() || !std::isfinite(fundamental_frequency) || fundamental_frequency <= 0.0) {
        return {};
    }
    const int clamped_cycles = ClampCycles(cycles);
    const double period = 1.0 / fundamental_frequency;
    std::vector<double> tiled;
    tiled.reserve(times.size() * static_cast<std::size_t>(clamped_cycles) + 1);
    for (int cycle = 0; cycle < clamped_cycles; ++cycle) {
        const double offset = static_cast<double>(cycle) * period;
        for (const double time : times) {
            tiled.push_back(time + offset);
        }
    }
    tiled.push_back(static_cast<double>(clamped_cycles) * period);
    return tiled;
}

/**
 * @brief   Repeats one period of waveform samples to match TilePeriodicTimes().
 * @param[in] values  Samples across [0, T0).
 * @param[in] cycles  Number of periods to repeat (clamped to 1..MAX_HARMONIC_WAVEFORM_CYCLES).
 * @return  Repeated sample values, plus the periodic endpoint values[0].
 */
std::vector<double> TilePeriodicValues(const std::span<const double> values, const int cycles) {
    if (values.empty()) {
        return {};
    }
    const int clamped_cycles = ClampCycles(cycles);
    std::vector<double> tiled;
    tiled.reserve(values.size() * static_cast<std::size_t>(clamped_cycles) + 1);
    for (int cycle = 0; cycle < clamped_cycles; ++cycle) {
        tiled.insert(tiled.end(), values.begin(), values.end());
    }
    tiled.push_back(values.front());
    return tiled;
}

/**
 * @brief   Tiles the time axis and all measured voltage and current waveforms whose length matches it.
 * @param[in] result     Harmonic balance simulation result.
 * @param[in] schematic  Schematic naming which traces are measured and holding net labels.
 * @param[in] cycles     Number of fundamental periods to show (clamped to 1..MAX_HARMONIC_WAVEFORM_CYCLES).
 * @return  Tiled times and all complete measured traces, voltages first then currents.
 */
HarmonicWaveformSet
BuildHarmonicWaveforms(const Core::HarmonicBalance &result, Schematic &schematic, const int cycles) {
    HarmonicWaveformSet waveforms;
    waveforms.Times = TilePeriodicTimes(result.Times, result.FundamentalFrequency, cycles);
    if (waveforms.Times.empty()) {
        return waveforms;
    }

    for (std::size_t node = 1; node < result.NodeWaveforms.size(); ++node) {
        if (!schematic.GetMeasurements().IsVoltageMeasured(static_cast<int>(node))) {
            continue;
        }
        std::vector<double> values = TilePeriodicValues(result.NodeWaveforms[node], cycles);
        if (values.size() != waveforms.Times.size()) {
            continue;
        }
        waveforms.Traces.push_back({.Label = GetVoltageLabel(schematic.GetConnectivity(), static_cast<int>(node)),
                                    .IsCurrent = false,
                                    .SourceIndex = node,
                                    .Values = std::move(values)});
    }
    for (std::size_t index = 0; index < result.CurrentWaveforms.size(); ++index) {
        const Core::ComponentTrace &current = result.CurrentWaveforms[index];
        if (!schematic.GetMeasurements().IsCurrentMeasured(current.Name)) {
            continue;
        }
        std::vector<double> values = TilePeriodicValues(current.Values, cycles);
        if (values.size() != waveforms.Times.size()) {
            continue;
        }
        waveforms.Traces.push_back({.Label = std::format("I({})", current.Name),
                                    .IsCurrent = true,
                                    .SourceIndex = index,
                                    .Values = std::move(values)});
    }
    return waveforms;
}

/**
 * @brief   Default time window for reconstructing a two-tone waveform: one beat period \f$1 / |f_1 - f_2|\f$.
 * @param[in] result  Two-tone harmonic balance result.
 * @return  Beat period in seconds, or one period of \f$f_1\f$ if no distinct second tone is present.
 */
double DefaultTwoToneWindowSeconds(const Core::HarmonicBalance &result) {
    if (result.SecondToneFrequency.has_value()) {
        const double beat = std::abs(result.FundamentalFrequency - *result.SecondToneFrequency);
        if (std::isfinite(beat) && beat > 0.0) {
            return 1.0 / beat;
        }
    }
    return (std::isfinite(result.FundamentalFrequency) && result.FundamentalFrequency > 0.0)
             ? (1.0 / result.FundamentalFrequency)
             : 1e-3;
}

/**
 * @brief   Reconstructs all measured voltage and current waveforms directly from their phasors over [0,
 * window_seconds].
 * @param[in] result          Harmonic balance result with spectral phasors and frequencies.
 * @param[in] schematic       Schematic naming which traces are measured and holding net labels.
 * @param[in] window_seconds  Positive time window duration in seconds.
 * @return  Uniformly sampled time grid across [0, window_seconds] and evaluated real-time waveforms.
 */
HarmonicWaveformSet
BuildTwoToneWaveforms(const Core::HarmonicBalance &result, Schematic &schematic, const double window_seconds) {
    HarmonicWaveformSet waveforms;
    if (result.Frequencies.empty() || !std::isfinite(window_seconds) || window_seconds <= 0.0) {
        return waveforms;
    }
    const double max_freq = result.Frequencies.back();
    const double desired = std::ceil(SAMPLES_PER_HIGHEST_CYCLE * max_freq * window_seconds);
    const std::size_t intervals = (std::isfinite(desired) && desired > 0.0)
                                    ? std::clamp(static_cast<std::size_t>(desired),
                                                 MIN_TWO_TONE_WAVEFORM_INTERVALS,
                                                 MAX_TWO_TONE_WAVEFORM_INTERVALS)
                                    : MAX_TWO_TONE_WAVEFORM_INTERVALS;
    waveforms.Times.resize(intervals + 1U);
    for (std::size_t m = 0; m <= intervals; ++m) {
        waveforms.Times[m] = static_cast<double>(m) * window_seconds / static_cast<double>(intervals);
    }

    for (std::size_t node = 1; node < result.NodePhasors.size(); ++node) {
        if (!schematic.GetMeasurements().IsVoltageMeasured(static_cast<int>(node))) {
            continue;
        }
        waveforms.Traces.push_back(
            {.Label = GetVoltageLabel(schematic.GetConnectivity(), static_cast<int>(node)),
             .IsCurrent = false,
             .SourceIndex = node,
             .Values = EvaluatePhasorSum(result.NodePhasors[node], result.Frequencies, waveforms.Times)});
    }
    for (std::size_t index = 0; index < result.CurrentPhasors.size(); ++index) {
        const Core::ComponentPhasors &current = result.CurrentPhasors[index];
        if (!schematic.GetMeasurements().IsCurrentMeasured(current.Name)) {
            continue;
        }
        waveforms.Traces.push_back({.Label = std::format("I({})", current.Name),
                                    .IsCurrent = true,
                                    .SourceIndex = index,
                                    .Values = EvaluatePhasorSum(current.Phasors, result.Frequencies, waveforms.Times)});
    }
    return waveforms;
}

/**
 * @brief   Builds the table rows, signed DC level and THD% or carrier levels of a single trace.
 * @param[in] label        Trace label such as "V(OUT)" or "I(D1)".
 * @param[in] unit         Base unit ("V" or "A").
 * @param[in] is_current   True for component currents, false for node voltages.
 * @param[in] phasors      Spectral phasors indexed from DC (0).
 * @param[in] frequencies  Frequency in Hz for each spectral index.
 * @param[in] unit_kind    Peak or RMS display convention.
 * @param[in] products     Mixing orders aligned with phasors for two-tone runs, or empty for one-tone runs.
 * @return  Summary metrics and per-bin table rows.
 */
HarmonicTraceSummary BuildHarmonicTraceSummary(std::string label,
                                               std::string unit,
                                               const bool is_current,
                                               const std::span<const std::complex<double>> phasors,
                                               const std::span<const double> frequencies,
                                               const HarmonicAmplitudeUnit unit_kind,
                                               const std::span<const Core::MixingProduct> products) {
    HarmonicTraceSummary summary;
    summary.Label = std::move(label);
    summary.Unit = std::move(unit);
    summary.IsCurrent = is_current;
    summary.DcValue = phasors.empty() ? 0.0 : phasors[0].real();
    summary.ThdPercent = products.empty() ? Core::ComputeHarmonicBalanceThd(phasors) * 100.0 : 0.0;
    const std::size_t count = products.empty() ? std::min(phasors.size(), frequencies.size())
                                               : std::min({phasors.size(), frequencies.size(), products.size()});
    const double carrier = FindCarrierMagnitude(phasors, products);
    summary.Rows.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const double scaled = ScaleHarmonicMagnitude(phasors[index], index, unit_kind);
        std::size_t row_order = index;
        std::optional<Core::MixingProduct> row_product;
        if (!products.empty()) {
            const Core::MixingProduct p = products[index];
            row_product = p;
            row_order = static_cast<std::size_t>(std::abs(p.Tone1Order) + std::abs(p.Tone2Order));
            if (IsFirstToneFundamental(p)) {
                summary.Tone1Magnitude = scaled;
            } else if (IsSecondToneFundamental(p)) {
                summary.Tone2Magnitude = scaled;
            }
        }
        summary.Rows.push_back({.Order = row_order,
                                .Product = row_product,
                                .FrequencyHertz = frequencies[index],
                                .MagnitudeLinear = scaled,
                                .MagnitudeDecibels = ToHarmonicDecibels(scaled),
                                .MagnitudeDbc = ToHarmonicDbc(phasors[index], carrier),
                                .PhaseDegrees = ComputePhaseDegrees(phasors[index])});
    }
    if (!products.empty()) {
        const Core::TraceIm3 im3 = Core::ComputeTraceIm3(phasors, products);
        summary.Im3LowDbc = im3.Im3LowDbc;
        summary.Im3HighDbc = im3.Im3HighDbc;
        summary.WorstIm3Dbc = im3.WorstIm3Dbc;
    }
    return summary;
}

/**
 * @brief   Collects spectral tables and DC/THD or carrier summaries for all measured nodes and currents.
 * @param[in] result     Harmonic balance simulation result.
 * @param[in] schematic  Schematic naming which traces are measured and holding net labels.
 * @param[in] unit_kind  Peak or RMS display convention.
 * @return  One summary per measured voltage (first) and measured current.
 */
std::vector<HarmonicTraceSummary> BuildHarmonicSummaries(const Core::HarmonicBalance &result,
                                                         Schematic &schematic,
                                                         const HarmonicAmplitudeUnit unit_kind) {
    std::vector<HarmonicTraceSummary> summaries;
    for (std::size_t node = 1; node < result.NodePhasors.size(); ++node) {
        if (!schematic.GetMeasurements().IsVoltageMeasured(static_cast<int>(node))) {
            continue;
        }
        summaries.push_back(
            BuildHarmonicTraceSummary(GetVoltageLabel(schematic.GetConnectivity(), static_cast<int>(node)),
                                      "V",
                                      false,
                                      result.NodePhasors[node],
                                      result.Frequencies,
                                      unit_kind,
                                      result.Products));
    }
    for (const Core::ComponentPhasors &current : result.CurrentPhasors) {
        if (!schematic.GetMeasurements().IsCurrentMeasured(current.Name)) {
            continue;
        }
        summaries.push_back(BuildHarmonicTraceSummary(std::format("I({})", current.Name),
                                                      "A",
                                                      true,
                                                      current.Phasors,
                                                      result.Frequencies,
                                                      unit_kind,
                                                      result.Products));
    }
    return summaries;
}

/**
 * @brief   Formats measured spectra, summaries and reconstructed waveforms as a CSV document.
 * @param[in] result          Harmonic balance simulation result.
 * @param[in] schematic       Schematic naming which traces are measured and holding net labels.
 * @param[in] unit_kind       Peak or RMS display convention.
 * @param[in] window_seconds  Two-tone waveform window in seconds, or none for the default beat period.
 * @return  CSV text ready to write to a file.
 */
std::string BuildHarmonicBalanceCsv(const Core::HarmonicBalance &result,
                                    Schematic &schematic,
                                    const HarmonicAmplitudeUnit unit_kind,
                                    const std::optional<double> &window_seconds) {
    const std::vector<HarmonicTraceSummary> summaries = BuildHarmonicSummaries(result, schematic, unit_kind);
    const char *amp_name = GetHarmonicAmplitudeUnitName(unit_kind);
    std::ostringstream out;
    if (!result.Products.empty()) {
        WriteTwoToneCsvTables(out, result, summaries, amp_name);
        const HarmonicWaveformSet waveforms =
            BuildTwoToneWaveforms(result, schematic, window_seconds.value_or(DefaultTwoToneWindowSeconds(result)));
        WriteWaveformCsvTable(out, waveforms.Times, ToCsvWaveformColumns(waveforms));
        return out.str();
    }

    WriteSingleToneCsvTables(out, result, summaries, amp_name);
    WriteWaveformCsvTable(out, result.Times, CollectSingleToneWaveformColumns(result, schematic));
    return out.str();
}

/**
 * @brief   Builds an exportable figure of the reconstructed periodic waveforms for measured voltages and currents.
 * @param[in] result     Harmonic balance simulation result.
 * @param[in] schematic  Schematic naming which traces are measured and holding net labels.
 * @param[in] cycles     Number of fundamental periods to show.
 * @param[in] view       Visible time range, or none for the full tiled window.
 * @return  ExportFigure holding measured voltage and current waveforms.
 */
ExportFigure BuildHarmonicBalanceFigure(const Core::HarmonicBalance &result,
                                        Schematic &schematic,
                                        const int cycles,
                                        const std::optional<ExportRange> &view) {
    return BuildWaveformFigure(BuildHarmonicWaveforms(result, schematic, cycles), view);
}

/**
 * @brief   Builds an exportable figure of the reconstructed two-tone waveforms across a chosen time window.
 * @param[in] result          Two-tone harmonic balance simulation result.
 * @param[in] schematic       Schematic naming which traces are measured and holding net labels.
 * @param[in] window_seconds  Time window duration in seconds.
 * @param[in] view            Visible time range, or none for the full window.
 * @return  ExportFigure holding measured voltage and current waveforms.
 */
ExportFigure BuildTwoToneHarmonicBalanceFigure(const Core::HarmonicBalance &result,
                                               Schematic &schematic,
                                               const double window_seconds,
                                               const std::optional<ExportRange> &view) {
    return BuildWaveformFigure(BuildTwoToneWaveforms(result, schematic, window_seconds), view);
}

} // namespace GUI
