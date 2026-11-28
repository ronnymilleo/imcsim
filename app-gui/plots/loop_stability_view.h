/**
 * @file    loop_stability_view.h
 * @brief   Verdict, complex locus, point readouts and SVG/CSV export figures for loop stability (.stb) results.
 */

#ifndef IMCSIM_LOOP_STABILITY_VIEW_H
#define IMCSIM_LOOP_STABILITY_VIEW_H

#include "plots/ac_complex_view.h"
#include "plots/plot_export.h"
#include "plots/plot_types.h"
#include "simulation/simulation_results.h"
#include <cstddef>
#include <string>

namespace GUI {

/**
 * @enum    LoopStabilityView
 * @brief   Which plot representation the Loop stability tab displays: Bode magnitude/phase or Nyquist locus.
 */
enum class LoopStabilityView {
    BODE,
    NYQUIST
};

/**
 * @enum    LoopStabilityState
 * @brief   Overall closed-loop small-signal stability classification derived from the return ratio.
 */
enum class LoopStabilityState {
    STABLE,
    MARGINALLY_STABLE,
    UNSTABLE,
    NO_LOOP_GAIN
};

/**
 * @struct  LoopStabilityVerdict
 * @brief   Stability state and human-readable one-line summary shown at the top of the Loop stability tab.
 */
struct LoopStabilityVerdict {
    LoopStabilityState State = LoopStabilityState::STABLE;
    std::string Summary;
};

// Verdict and readouts
LoopStabilityVerdict EvaluateLoopStabilityVerdict(const Core::LoopStability &result);
ComplexLocus BuildLoopStabilityLocus(const Core::LoopStability &result);
std::size_t FindNearestLoopFrequency(const Core::LoopStability &result, double frequency_hertz);
std::string DescribeLoopStabilityPoint(const Core::LoopStability &result, std::size_t sample_index);

// Export figures
ExportFigure BuildLoopStabilityBodeFigure(const Core::LoopStability &result, const PlotSpan &view);
ExportFigure BuildLoopStabilityNyquistFigure(const Core::LoopStability &result, bool mirror_negative_frequencies);

} // namespace GUI

#endif // IMCSIM_LOOP_STABILITY_VIEW_H
