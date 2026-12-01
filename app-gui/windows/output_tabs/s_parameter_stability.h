/**
 * @file    s_parameter_stability.h
 * @brief   The stability view of the S-parameters tab: K and mu, the gain bound, the noise figure, and the frequency of
 *          the stability and noise circles of a two-port.
 */

#ifndef IMCSIM_S_PARAMETER_STABILITY_H
#define IMCSIM_S_PARAMETER_STABILITY_H

#include "plots/noise_figure_view.h"
#include "plots/plot_types.h"
#include "plots/stability_view.h"
#include "results/two_port_metrics.h"
#include "simulation/simulation_results.h"
#include <cstddef>
#include <optional>
#include <string>

namespace GUI {

/**
 * @class   SParameterStability
 * @brief   What the S-parameters tab works out of a two-port for its stability and its noise: the metrics at every
 *          frequency, their curves, the sentence that says where it can oscillate, and the frequency the Smith chart
 *          draws the stability and noise circles at.
 * @details The factor, gain and noise plots and the circle controls of the Smith chart share that frequency, so a click
 *          on any plot moves the circles. The noise plot is drawn only when the backend gives the noise parameters. A
 *          result that is not a two-port leaves everything empty.
 */
class SParameterStability {
public:
    void StartResult(const Core::SParameters &result);
    void Draw(PlotSpan &view, bool is_fitting);
    const std::string &GetSummary() const;

    // Circles
    std::size_t GetCircleFrequency() const;
    void DrawCirclePicker(const Core::SParameters &result);
    std::string GetCircleFrequencyLabel() const;
    std::string DescribeStabilityCircles(const Core::SParameters &result) const;

private:
    TwoPortSweep m_Sweep;
    StabilityCurves m_Curves;
    NoiseCurves m_NoiseCurves;
    std::string m_Summary;
    double m_InputReferenceOhms = 0.0; ///< Reference impedance of port 1, the source the noise figure is read with.
    /// Index of the frequency of the circles, which each new result sets where mu is lowest.
    std::size_t m_CircleFrequency = 0;

    // Plots
    void DrawFactorPlot(PlotSpan &view, bool is_fitting, float height);
    void DrawGainPlot(PlotSpan &view, bool is_fitting, float height);
    void DrawNoisePlot(PlotSpan &view, bool is_fitting, float height);
    std::optional<std::size_t> PickCircleFrequencyByClick() const;
    void PlotCircleFrequencyLine() const;
    void DrawMetricsTooltip() const;
};

} // namespace GUI

#endif // IMCSIM_S_PARAMETER_STABILITY_H
