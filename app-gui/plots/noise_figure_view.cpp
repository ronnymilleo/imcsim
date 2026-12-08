/**
 * @file    noise_figure_view.cpp
 * @brief   What the Output window shows of the noise of a two-port: the curves of NF and Fmin, the readings of the
 *          noise parameters, and what they add to the figures of the export, with the noise circles on the Smith chart.
 */

#include "plots/noise_figure_view.h"

#include "plots/s_parameter_view.h"
#include "results/noise_circles.h"
#include "simulation/s_parameters.h"
#include "spice/spice_value.h"
#include <cmath>
#include <complex>
#include <format>
#include <limits>
#include <utility>

namespace GUI {

namespace {

constexpr double MISSING = std::numeric_limits<double>::quiet_NaN();

/// Decimals of a noise figure on screen, as the datasheets give it.
constexpr int NOISE_FIGURE_DECIMALS = 2;
/// Significant digits of the noise resistance and of the optimum reflection.
constexpr int READING_DIGITS = 3;

std::string FormatNoiseFigure(const double decibels) {
    return std::format("{:.{}f} dB", decibels, NOISE_FIGURE_DECIMALS);
}

std::string FormatFrequency(const double frequency_hertz) {
    return Core::FormatValue(frequency_hertz) + "Hz";
}

/**
 * @brief   Words the steps of the noise circles above Fmin, such as "0.5, 1 and 2 dB".
 */
std::string DescribeCircleSteps() {
    std::string text;
    for (std::size_t index = 0; index < NOISE_CIRCLE_STEPS_DECIBELS.size(); ++index) {
        const bool is_last = index + 1 == NOISE_CIRCLE_STEPS_DECIBELS.size();
        text += index == 0 ? "" : (is_last ? " and " : ", ");
        text += std::format("{:g}", NOISE_CIRCLE_STEPS_DECIBELS[index]);
    }
    return text + " dB";
}

/**
 * @brief   A column of the table, one value per frequency, empty where the two-port has no noise parameters.
 */
template <typename Read>
ExportSeries MakeNoiseColumn(const TwoPortSweep &sweep, std::string name, std::string unit, Read read) {
    ExportSeries series{.Name = std::move(name), .TableUnit = std::move(unit)};
    series.Values.reserve(sweep.Noise.size());
    for (const std::optional<Core::TwoPortNoise> &noise : sweep.Noise) {
        series.Values.push_back(noise ? read(*noise) : MISSING);
    }
    return series;
}

} // namespace

/**
 * @brief   Tells whether the sweep carries the noise parameters, which only some backends give.
 * @param[in] sweep  Metrics of a sweep.
 * @return  True when there is one entry per frequency, absent or not.
 */
bool HasNoise(const TwoPortSweep &sweep) {
    return !sweep.Noise.empty() && sweep.Noise.size() == sweep.Frequencies.size();
}

/**
 * @brief   Works out the noise curves of the Stability view.
 * @param[in] sweep  Metrics of a sweep.
 * @return  NF and Fmin in decibels, with a gap (not a number) where the two-port has no noise parameters; empty
 *          without them.
 */
NoiseCurves BuildNoiseCurves(const TwoPortSweep &sweep) {
    NoiseCurves curves;
    if (!HasNoise(sweep)) {
        return curves;
    }
    curves.Frequencies = sweep.Frequencies;
    for (const std::optional<Core::TwoPortNoise> &noise : sweep.Noise) {
        curves.NoiseFigureDecibels.push_back(noise ? noise->NoiseFigureDecibels : MISSING);
        curves.MinimumNoiseFigureDecibels.push_back(noise ? noise->MinimumNoiseFigureDecibels : MISSING);
    }
    return curves;
}

/**
 * @brief   Words why the noise of a two-port is not shown for a result.
 * @return  One sentence: the engine in use does not give the noise parameters and the Nodalys engine does.
 */
std::string DescribeUnavailableNoise() {
    return "The engine in use does not give the noise parameters of a two-port (NF, Fmin, Rn and Gamma opt); the "
           "Nodalys engine does";
}

/**
 * @brief   Words the noise parameters at one frequency for a tooltip, one line each.
 * @param[in] noise           Noise parameters at the frequency, or none.
 * @param[in] reference_ohms  Reference impedance of port 1, the source of NF.
 * @return  NF with the source of port 1, Fmin and Rn, and the optimum source as a reflection and an impedance; a line
 *          that says there are none without them.
 */
std::vector<std::string> DescribeNoise(const std::optional<Core::TwoPortNoise> &noise, const double reference_ohms) {
    if (!noise) {
        return {"No noise parameters here"};
    }
    const std::complex<double> optimum = noise->OptimumReflection;
    const std::optional<std::complex<double>> impedance = Core::ToImpedance(optimum, reference_ohms);
    return {std::format("NF {} with a {} ohm source",
                        FormatNoiseFigure(noise->NoiseFigureDecibels),
                        Core::FormatValue(reference_ohms)),
            std::format("Fmin {}, Rn = {:.{}g} ohm",
                        FormatNoiseFigure(noise->MinimumNoiseFigureDecibels),
                        noise->NoiseResistanceOhms,
                        READING_DIGITS),
            std::format("Gamma opt {:.{}g} at {:.{}g} deg, Zopt = {}",
                        std::abs(optimum),
                        READING_DIGITS,
                        Core::ToDegrees(optimum),
                        READING_DIGITS,
                        impedance ? FormatImpedance(*impedance) + " ohm" : "infinite (open circuit)")};
}

/**
 * @brief   Labels the Smith chart with the noise figures at the frequency of the circles.
 * @param[in] noise  Noise parameters at that frequency, or none.
 * @return  Text such as "NF 2.10 dB, Fmin 1.35 dB", or one that says there are none.
 */
std::string DescribeNoiseCircleLabel(const std::optional<Core::TwoPortNoise> &noise) {
    if (!noise) {
        return "No noise parameters";
    }
    return std::format("NF {}, Fmin {}",
                       FormatNoiseFigure(noise->NoiseFigureDecibels),
                       FormatNoiseFigure(noise->MinimumNoiseFigureDecibels));
}

/**
 * @brief   Names a noise circle in the legend and in the table.
 * @param[in] noise_figure_decibels  Noise figure of the circle.
 * @return  Text such as "NF 1.60 dB".
 */
std::string NameNoiseCircle(const double noise_figure_decibels) {
    return "NF " + FormatNoiseFigure(noise_figure_decibels);
}

/**
 * @brief   Words what the noise circles show at one frequency when there are none to draw.
 * @param[in] noise            Noise parameters at the frequency, or none.
 * @param[in] reference_ohms   Reference impedance of port 1.
 * @param[in] frequency_hertz  The frequency.
 * @return  A sentence when there is no circle, because the two-port has no noise parameters there or its noise
 *          figure is the same for every source; otherwise one that names the steps of the circles above Fmin.
 */
std::string DescribeNoiseCircles(const std::optional<Core::TwoPortNoise> &noise,
                                 const double reference_ohms,
                                 const double frequency_hertz) {
    const std::string frequency = FormatFrequency(frequency_hertz);
    if (!noise) {
        return std::format("No noise circles at {}: nothing reaches port 2 from port 1 there, or the ports have no "
                           "admittance matrix",
                           frequency);
    }
    if (IsNoiseFigureFlat(*noise, reference_ohms)) {
        return std::format("No noise circles at {}: the noise figure is {} whatever the source",
                           frequency,
                           FormatNoiseFigure(noise->MinimumNoiseFigureDecibels));
    }
    return std::format("Noise circles at {} above Fmin; the dot is the optimum source", DescribeCircleSteps());
}

/**
 * @brief   Adds a panel of NF and Fmin to the figure of the Stability view.
 * @param[in,out] figure  Figure of the Stability view, whose frequencies are those of the sweep.
 * @param[in]     sweep   Metrics of the sweep.
 * @note    A sweep without noise parameters adds nothing.
 */
void AddNoisePanel(ExportFigure &figure, const TwoPortSweep &sweep) {
    if (!HasNoise(sweep)) {
        return;
    }
    const NoiseCurves curves = BuildNoiseCurves(sweep);
    ExportPanel panel{.Title = "Noise", .YAxes = {{.Name = "Noise figure (dB)", .Unit = "dB", .UsesPrefixes = false}}};
    panel.Series.push_back({.Name = "NF",
                            .LegendLabel = "NF at the reference of port 1",
                            .Values = curves.NoiseFigureDecibels,
                            .Color = NOISE_FIGURE_COLOR});
    panel.Series.push_back({.Name = "Fmin",
                            .LegendLabel = "Fmin",
                            .Values = curves.MinimumNoiseFigureDecibels,
                            .Color = MINIMUM_NOISE_FIGURE_COLOR,
                            .Dashed = true});
    figure.Panels.push_back(std::move(panel));
}

/**
 * @brief   Adds the noise parameters to the table of the Stability view.
 * @param[in,out] panel  The panel of the table.
 * @param[in]     sweep  Metrics of the sweep.
 * @note    Adds NF, Fmin, Rn and the magnitude and angle of Gamma opt, each cell empty where the two-port has no noise
 *          parameters; a sweep without them adds nothing.
 */
void AddNoiseColumns(ExportPanel &panel, const TwoPortSweep &sweep) {
    if (!HasNoise(sweep)) {
        return;
    }
    using Noise = Core::TwoPortNoise;
    panel.Series.push_back(
        MakeNoiseColumn(sweep, "NF", "dB", [](const Noise &noise) { return noise.NoiseFigureDecibels; }));
    panel.Series.push_back(
        MakeNoiseColumn(sweep, "Fmin", "dB", [](const Noise &noise) { return noise.MinimumNoiseFigureDecibels; }));
    panel.Series.push_back(
        MakeNoiseColumn(sweep, "Rn", "Ohm", [](const Noise &noise) { return noise.NoiseResistanceOhms; }));
    panel.Series.push_back(MakeNoiseColumn(sweep, "|Gamma opt|", "", [](const Noise &noise) {
        return std::abs(noise.OptimumReflection);
    }));
    panel.Series.push_back(MakeNoiseColumn(sweep, "Gamma opt angle", "deg", [](const Noise &noise) {
        return Core::ToDegrees(noise.OptimumReflection);
    }));
}

/**
 * @brief   Adds the noise circles at one frequency to a Smith chart, with the optimum source.
 * @param[in,out] figure     Figure of the Smith chart, with or without the stability circles.
 * @param[in]     result     S matrix of the sweep, with its noise parameters.
 * @param[in]     frequency  Index of the frequency the circles are worked out at.
 * @note    Adds a circle for each step of NOISE_CIRCLE_STEPS_DECIBELS above Fmin and the optimum source as a point,
 *          listed in the table only, and names them in the title. A figure that is not a Smith chart, a result that
 *          is not a two-port with noise parameters, or a frequency without them adds nothing.
 */
void AddNoiseCircles(ExportFigure &figure, const Core::SParameters &result, const std::size_t frequency) {
    if (!figure.Smith || !IsTwoPort(result) || !result.HasNoiseParameters() || frequency >= result.Frequencies.size()) {
        return;
    }
    const std::optional<Core::TwoPortNoise> &point = result.NoiseParameters[frequency];
    if (!point) {
        return;
    }
    const Core::TwoPortNoise &noise = *point;
    const double reference_ohms = result.ReferenceOhms.front();
    const double frequency_hertz = result.Frequencies[frequency];
    ExportSmith &smith = *figure.Smith;
    const bool has_stability_circles = !smith.Circles.empty();
    for (const NoiseCircle &circle : ComputeNoiseCircles(noise, reference_ohms)) {
        smith.Circles.push_back({.Name = NameNoiseCircle(circle.NoiseFigureDecibels),
                                 .Color = NOISE_CIRCLE_COLOR,
                                 .FrequencyHertz = frequency_hertz,
                                 .Shape = "circle",
                                 .Center = circle.Center,
                                 .Radius = circle.Radius,
                                 .Boundary = {SampleNoiseCircle(circle)},
                                 .NoiseFigureDecibels = circle.NoiseFigureDecibels});
    }
    smith.Circles.push_back({.Name = "Optimum source",
                             .Color = NOISE_CIRCLE_COLOR,
                             .FrequencyHertz = frequency_hertz,
                             .Shape = "point",
                             .Center = noise.OptimumReflection,
                             .NoiseFigureDecibels = noise.MinimumNoiseFigureDecibels});
    smith.Title +=
        has_stability_circles
            ? std::format("; noise circles at Fmin + {}", DescribeCircleSteps())
            : std::format(", noise circles at {}, Fmin + {}", FormatFrequency(frequency_hertz), DescribeCircleSteps());
}

} // namespace GUI
