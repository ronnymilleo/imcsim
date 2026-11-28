/**
 * @file    loop_stability_view.cpp
 * @brief   Verdict, complex locus, point readouts and SVG/CSV export figures for loop stability (.stb) results.
 */

#include "plots/loop_stability_view.h"

#include "base/node_colors.h"
#include "plots/complex_plane.h"
#include "spice/spice_value.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace GUI {

namespace {

constexpr double ZERO_GAIN_FLOOR = 1e-12;
constexpr double CRITICAL_DISTANCE_TOLERANCE = 1e-3;
constexpr double MARGINAL_PHASE_MARGIN_DEG = 0.5;
constexpr double LOW_PHASE_MARGIN_DEG = 20.0;
constexpr double MARGINAL_GAIN_MARGIN_DB = 0.05;
constexpr double LOW_GAIN_MARGIN_DB = 3.0;
constexpr double ENCIRCLEMENT_THRESHOLD_RAD = std::numbers::pi;
constexpr int READING_DIGITS = 4;

constexpr ExportColor REFERENCE_LINE_COLOR{140, 145, 155};

ExportColor ToExportColor(const ImU32 color) {
    return {static_cast<std::uint8_t>((color >> IM_COL32_R_SHIFT) & 0xFF),
            static_cast<std::uint8_t>((color >> IM_COL32_G_SHIFT) & 0xFF),
            static_cast<std::uint8_t>((color >> IM_COL32_B_SHIFT) & 0xFF)};
}

/**
 * @brief   Accumulates the net winding angle of `1 + T(jw)` around the origin across the positive-frequency sweep.
 */
double ComputeReturnDifferenceWindingRadians(const std::vector<std::complex<double>> &loop_gain) {
    double total_angle = 0.0;
    bool has_previous = false;
    double previous_angle = 0.0;
    for (const std::complex<double> &t_val : loop_gain) {
        const std::complex<double> return_diff = 1.0 + t_val;
        if (std::abs(return_diff) < CRITICAL_DISTANCE_TOLERANCE) {
            continue;
        }
        const double angle = std::arg(return_diff);
        if (has_previous) {
            total_angle += std::remainder(angle - previous_angle, 2.0 * std::numbers::pi);
        } else {
            has_previous = true;
        }
        previous_angle = angle;
    }
    return total_angle;
}

bool PassesThroughCriticalPoint(const std::vector<std::complex<double>> &loop_gain) {
    return std::ranges::any_of(loop_gain, [](const std::complex<double> &t_val) {
        return std::abs(t_val - NYQUIST_CRITICAL_POINT) < CRITICAL_DISTANCE_TOLERANCE;
    });
}

std::string FormatMarginPair(const Core::LoopStability &result) {
    const std::optional<double> pm = result.PhaseMarginDegrees;
    const std::optional<double> ugf = result.UnityGainFrequency;
    const std::optional<double> gm = result.GainMarginDecibels;
    const std::optional<double> pcf = result.PhaseCrossoverFrequency;
    if (pm && ugf && gm && pcf) {
        return std::format("phase margin {} deg at {}Hz, gain margin {} dB at {}Hz",
                           Core::FormatFixed(*pm, 1),
                           Core::FormatValue(*ugf),
                           Core::FormatFixed(*gm, 1),
                           Core::FormatValue(*pcf));
    }
    if (pm && ugf) {
        return std::format("phase margin {} deg at {}Hz (phase stays above -180 deg)",
                           Core::FormatFixed(*pm, 1),
                           Core::FormatValue(*ugf));
    }
    if (gm && pcf) {
        return std::format("gain margin {} dB at {}Hz (|T| stays below 0 dB)",
                           Core::FormatFixed(*gm, 1),
                           Core::FormatValue(*pcf));
    }
    if (!result.MagnitudesDecibels.empty()) {
        const double peak_db = *std::ranges::max_element(result.MagnitudesDecibels);
        return std::format("|T| stays below 0 dB across the sweep (peak {} dB)", Core::FormatFixed(peak_db, 1));
    }
    return "no crossover within the swept band";
}

/**
 * @brief   Checks whether the loop gain rises above the floor anywhere in the sweep, which an unconnected probe does
 * not.
 */
bool HasLoopGain(const Core::LoopStability &result) {
    double max_magnitude = 0.0;
    for (const std::complex<double> &t_val : result.LoopGain) {
        max_magnitude = std::max(max_magnitude, std::abs(t_val));
    }
    return max_magnitude >= ZERO_GAIN_FLOOR;
}

/**
 * @brief   Checks whether the Nyquist locus encircles -1, or a loop that stays above unity gain ends inverted, which
 *          encircles it beyond the sweep.
 */
bool IsEncirclingCriticalPoint(const Core::LoopStability &result) {
    const bool stays_above_unity_inverted = !result.UnityGainFrequency && !result.MagnitudesDecibels.empty()
                                         && result.MagnitudesDecibels.front() > 0.0
                                         && result.PhasesDegrees.back() <= -180.0;
    return ComputeReturnDifferenceWindingRadians(result.LoopGain) > ENCIRCLEMENT_THRESHOLD_RAD
        || stays_above_unity_inverted;
}

/**
 * @brief   Finds why a loop is unstable: a negative phase margin, a negative gain margin, or a Nyquist encirclement,
 *          checked in that order.
 * @return  The verdict to show, or none when the loop is not unstable.
 */
std::optional<std::string> FindInstability(const Core::LoopStability &result) {
    const std::optional<double> pm = result.PhaseMarginDegrees;
    const std::optional<double> ugf = result.UnityGainFrequency;
    const std::optional<double> gm = result.GainMarginDecibels;
    const std::optional<double> pcf = result.PhaseCrossoverFrequency;
    if (pm && ugf && *pm < -MARGINAL_PHASE_MARGIN_DEG) {
        return std::format("Unstable: phase margin is {} deg at {}Hz",
                           Core::FormatFixed(*pm, 1),
                           Core::FormatValue(*ugf));
    }
    if (gm && pcf && *gm < -MARGINAL_GAIN_MARGIN_DB) {
        return std::format("Unstable: gain margin is {} dB at {}Hz",
                           Core::FormatFixed(*gm, 1),
                           Core::FormatValue(*pcf));
    }
    if (IsEncirclingCriticalPoint(result)) {
        return "Unstable: Nyquist locus encircles the critical point (-1 + j0)";
    }
    return std::nullopt;
}

/**
 * @brief   Checks whether the loop sits on the edge of oscillation: through the critical point, or with a margin
 *          about zero.
 */
bool IsOscillatory(const Core::LoopStability &result) {
    const std::optional<double> pm = result.PhaseMarginDegrees;
    const std::optional<double> gm = result.GainMarginDecibels;
    return PassesThroughCriticalPoint(result.LoopGain) || (pm && std::abs(*pm) <= MARGINAL_PHASE_MARGIN_DEG)
        || (gm && std::abs(*gm) <= MARGINAL_GAIN_MARGIN_DB);
}

bool HasLowMargin(const Core::LoopStability &result) {
    const std::optional<double> pm = result.PhaseMarginDegrees;
    const std::optional<double> gm = result.GainMarginDecibels;
    return (pm && *pm < LOW_PHASE_MARGIN_DEG) || (gm && *gm < LOW_GAIN_MARGIN_DB);
}

} // namespace

/**
 * @brief   Classifies closed-loop stability from phase margin, gain margin, and Nyquist return-difference winding.
 * @param[in] result  Simulated loop stability result.
 * @return  Stability state and human-readable one-line verdict.
 */
LoopStabilityVerdict EvaluateLoopStabilityVerdict(const Core::LoopStability &result) {
    if (!HasLoopGain(result)) {
        return {.State = LoopStabilityState::NO_LOOP_GAIN,
                .Summary =
                    std::format("No active loop gain measured across {} (|T| = 0 across the sweep)", result.Probe)};
    }
    if (std::optional<std::string> instability = FindInstability(result)) {
        return {.State = LoopStabilityState::UNSTABLE, .Summary = std::move(*instability)};
    }
    if (IsOscillatory(result)) {
        return {.State = LoopStabilityState::MARGINALLY_STABLE,
                .Summary = std::format("Marginally stable (oscillatory): {}", FormatMarginPair(result))};
    }
    if (HasLowMargin(result)) {
        return {.State = LoopStabilityState::MARGINALLY_STABLE,
                .Summary = std::format("Marginally stable (low margin): {}", FormatMarginPair(result))};
    }
    return {.State = LoopStabilityState::STABLE, .Summary = std::format("Stable: {}", FormatMarginPair(result))};
}

/**
 * @brief   Builds the complex locus `T(jw)` for interactive Nyquist plotting or SVG/CSV export.
 * @param[in] result  Simulated loop stability result.
 * @return  Complex locus carrying `result.LoopGain`.
 */
ComplexLocus BuildLoopStabilityLocus(const Core::LoopStability &result) {
    const std::string label = std::format("T({})", result.Probe);
    return {.Name = label,
            .LegendLabel = label,
            .Unit = "",
            .Color = GetNodeColor(1),
            .IsDashed = false,
            .IsFaint = false,
            .Values = result.LoopGain};
}

/**
 * @brief   Finds the index of the frequency point nearest to `frequency_hertz` on a logarithmic scale.
 * @param[in] result           Simulated loop stability result.
 * @param[in] frequency_hertz  Hovered frequency in hertz.
 * @return  Zero-based index into `result.Frequencies`.
 */
std::size_t FindNearestLoopFrequency(const Core::LoopStability &result, const double frequency_hertz) {
    if (result.Frequencies.empty() || frequency_hertz <= 0.0) {
        return 0;
    }
    const auto upper = std::ranges::lower_bound(result.Frequencies, frequency_hertz);
    if (upper == result.Frequencies.begin()) {
        return 0;
    }
    if (upper == result.Frequencies.end()) {
        return result.Frequencies.size() - 1;
    }
    const auto index = static_cast<std::size_t>(upper - result.Frequencies.begin());
    const double prev_dist = std::abs(std::log(frequency_hertz / result.Frequencies[index - 1]));
    const double next_dist = std::abs(std::log(result.Frequencies[index] / frequency_hertz));
    return prev_dist <= next_dist ? (index - 1) : index;
}

/**
 * @brief   Formats the multi-line hover tooltip for one sample of `T(jw)` (frequency, dB, linear gain, unwrapped
 *          phase, and rectangular coordinates).
 * @param[in] result        Simulated loop stability result.
 * @param[in] sample_index  Zero-based sample index.
 * @return  Formatted tooltip string.
 */
std::string DescribeLoopStabilityPoint(const Core::LoopStability &result, const std::size_t sample_index) {
    if (sample_index >= result.Frequencies.size() || sample_index >= result.LoopGain.size()) {
        return {};
    }
    const double frequency = result.Frequencies[sample_index];
    const std::complex<double> value = result.LoopGain[sample_index];
    const double magnitude = std::abs(value);
    const double mag_db = result.MagnitudesDecibels[sample_index];
    const double phase_deg = result.PhasesDegrees[sample_index];
    return std::format("T({}) at {}Hz\n{:.{}g} ({} dB) at {} deg\n{:.{}g} {} j{:.{}g}",
                       result.Probe,
                       Core::FormatValue(frequency),
                       magnitude,
                       READING_DIGITS,
                       Core::FormatFixed(mag_db, 2),
                       Core::FormatFixed(phase_deg, 2),
                       value.real(),
                       READING_DIGITS,
                       value.imag() < 0.0 ? "-" : "+",
                       std::abs(value.imag()),
                       READING_DIGITS);
}

/**
 * @brief   Builds a 2-panel Bode `ExportFigure` (magnitude in dB and unwrapped phase in deg) with reference lines and
 *          margin notes.
 * @param[in] result  Simulated loop stability result.
 * @param[in] view    Visible frequency span.
 * @return  Export figure for SVG rendering and CSV table export.
 */
ExportFigure BuildLoopStabilityBodeFigure(const Core::LoopStability &result, const PlotSpan &view) {
    const ExportColor trace_color = ToExportColor(GetNodeColor(1));
    const std::string trace_label = std::format("T({})", result.Probe);

    ExportPanel magnitude_panel;
    magnitude_panel.Title = "Loop gain magnitude";
    magnitude_panel.YAxes.push_back({.Name = "Magnitude", .Unit = "dB", .UsesPrefixes = false});
    magnitude_panel.Series.push_back({.Name = "0 dB",
                                      .LegendLabel = "",
                                      .Values = std::vector<double>(result.Frequencies.size(), 0.0),
                                      .Color = REFERENCE_LINE_COLOR,
                                      .Dashed = true,
                                      .InTable = false});
    magnitude_panel.Series.push_back({.Name = std::format("|{}|", trace_label),
                                      .LegendLabel = trace_label,
                                      .Values = result.MagnitudesDecibels,
                                      .Color = trace_color,
                                      .Heavy = true});
    if (const std::optional<double> ugf = result.UnityGainFrequency) {
        magnitude_panel.Notes.push_back(
            {.X = *ugf, .Y = 0.0, .Text = std::format("0 dB @ {}Hz", Core::FormatValue(*ugf))});
    }
    if (result.PhaseCrossoverFrequency && result.GainMarginDecibels) {
        const double pcf = *result.PhaseCrossoverFrequency;
        const double gm = *result.GainMarginDecibels;
        magnitude_panel.Notes.push_back(
            {.X = pcf, .Y = -gm, .Text = std::format("GM = {} dB", Core::FormatFixed(gm, 1))});
    }

    ExportPanel phase_panel;
    phase_panel.Title = "Loop gain phase";
    phase_panel.YAxes.push_back({.Name = "Phase", .Unit = "deg", .UsesPrefixes = false});
    phase_panel.Series.push_back({.Name = "-180 deg",
                                  .LegendLabel = "",
                                  .Values = std::vector<double>(result.Frequencies.size(), -180.0),
                                  .Color = REFERENCE_LINE_COLOR,
                                  .Dashed = true,
                                  .InTable = false});
    phase_panel.Series.push_back({.Name = std::format("Phase({})", trace_label),
                                  .LegendLabel = trace_label,
                                  .Values = result.PhasesDegrees,
                                  .Color = trace_color,
                                  .Heavy = true});
    if (result.UnityGainFrequency && result.PhaseMarginDegrees) {
        const double ugf = *result.UnityGainFrequency;
        const double pm = *result.PhaseMarginDegrees;
        phase_panel.Notes.push_back(
            {.X = ugf, .Y = -180.0 + pm, .Text = std::format("PM = {} deg", Core::FormatFixed(pm, 1))});
    }
    if (const std::optional<double> pcf = result.PhaseCrossoverFrequency) {
        phase_panel.Notes.push_back(
            {.X = *pcf, .Y = -180.0, .Text = std::format("-180 deg @ {}Hz", Core::FormatValue(*pcf))});
    }

    ExportFigure figure;
    figure.XAxis = {.Name = "Frequency", .Unit = "Hz", .UsesPrefixes = true};
    figure.XLogarithmic = true;
    figure.Xs = result.Frequencies;
    if (view.From > 0.0 && view.To > view.From) {
        figure.XRange = ExportRange{.From = view.From, .To = view.To};
    }
    figure.Panels.push_back(std::move(magnitude_panel));
    figure.Panels.push_back(std::move(phase_panel));
    return figure;
}

/**
 * @brief   Builds a Nyquist `ExportFigure` of `T(jw)` marking the `-1 + j0` critical point and optional `-f` mirror.
 * @param[in] result                       Simulated loop stability result.
 * @param[in] mirror_negative_frequencies  True to draw the conjugate negative-frequency locus.
 * @return  Export figure carrying `ComplexPlane`.
 */
ExportFigure BuildLoopStabilityNyquistFigure(const Core::LoopStability &result,
                                             const bool mirror_negative_frequencies) {
    ComplexLocus locus = BuildLoopStabilityLocus(result);
    ExportComplexPlane plane;
    plane.Title = std::format("Loop gain Nyquist plot ({})", result.Probe);
    plane.Kind = ComplexPlaneKind::NYQUIST;
    plane.MirrorNegativeFrequencies = mirror_negative_frequencies;
    plane.CriticalPoint = NYQUIST_CRITICAL_POINT;
    plane.Traces.push_back({.Name = std::move(locus.Name),
                            .LegendLabel = std::move(locus.LegendLabel),
                            .Unit = std::move(locus.Unit),
                            .Color = ToExportColor(locus.Color),
                            .Dashed = false,
                            .Faint = false,
                            .Frequencies = result.Frequencies,
                            .Values = std::move(locus.Values)});

    ExportFigure figure;
    figure.ComplexPlane = std::move(plane);
    return figure;
}

} // namespace GUI
