/**
 * @file    noise_figure_view.h
 * @brief   What the Output window shows of the noise of a two-port: the curves of NF and Fmin, the readings of the
 *          noise parameters, and what they add to the figures of the export, with the noise circles on the Smith chart.
 * @details Pure functions with no ImGui, so the tests run them; the drawing is in the S-parameters tab.
 */

#ifndef IMCSIM_NOISE_FIGURE_VIEW_H
#define IMCSIM_NOISE_FIGURE_VIEW_H

#include "plots/plot_export.h"
#include "results/two_port_metrics.h"
#include "simulation/simulation_results.h"
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace GUI {

/// The colors of the noise curves and circles, so the window and the export agree.
constexpr ExportColor NOISE_FIGURE_COLOR{240, 180, 60};
constexpr ExportColor MINIMUM_NOISE_FIGURE_COLOR{90, 200, 230};
constexpr ExportColor NOISE_CIRCLE_COLOR{250, 205, 90};

/**
 * @struct  NoiseCurves
 * @brief   The curves of the noise of a two-port, one value per frequency, not a number where it has none.
 */
struct NoiseCurves {
    std::vector<double> Frequencies;
    std::vector<double> NoiseFigureDecibels; ///< NF with a source of the reference impedance of port 1.
    std::vector<double> MinimumNoiseFigureDecibels;
};

// Curves
bool HasNoise(const TwoPortSweep &sweep);
NoiseCurves BuildNoiseCurves(const TwoPortSweep &sweep);

// Readings
std::string DescribeUnavailableNoise();
std::vector<std::string> DescribeNoise(const std::optional<Core::TwoPortNoise> &noise, double reference_ohms);
std::string DescribeNoiseCircleLabel(const std::optional<Core::TwoPortNoise> &noise);
std::string NameNoiseCircle(double noise_figure_decibels);
std::string
DescribeNoiseCircles(const std::optional<Core::TwoPortNoise> &noise, double reference_ohms, double frequency_hertz);

// Figures
void AddNoisePanel(ExportFigure &figure, const TwoPortSweep &sweep);
void AddNoiseColumns(ExportPanel &panel, const TwoPortSweep &sweep);
void AddNoiseCircles(ExportFigure &figure, const Core::SParameters &result, std::size_t frequency);

} // namespace GUI

#endif // IMCSIM_NOISE_FIGURE_VIEW_H
