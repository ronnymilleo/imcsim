/**
 * @file    convergence_plot.cpp
 * @brief   The Newton convergence plot of a native operating point: residual and step per iteration.
 */

#include "windows/output_tabs/convergence_plot.h"

#include "base/theme.h"
#include "base/value_field.h"
#include "implot.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace GUI {

namespace {

/// A residual of zero reads at this floor on the logarithmic axis, below every tolerance that matters.
constexpr double RESIDUAL_FLOOR = 1e-16;
constexpr float CONVERGENCE_HEIGHT = 12.0f;

/**
 * @brief   The values of one series of the plot, zero clamped to the floor the logarithmic axis needs.
 */
template <typename Member>
std::vector<double> SeriesOf(const std::vector<Core::NewtonIteration> &trace, Member member) {
    std::vector<double> values;
    values.reserve(trace.size());
    for (const Core::NewtonIteration &iteration : trace) {
        values.push_back(std::max(static_cast<double>(iteration.*member), RESIDUAL_FLOOR));
    }
    return values;
}

} // namespace

/**
 * @brief   Draws the residual and the step of each Newton iteration on a logarithmic axis, for teaching and debugging.
 * @param[in] trace  One record per iteration of the native solve; nothing is drawn when it is empty, as for ngspice.
 * @details Both series are normalized: 1 is the tolerance the convergence test allows, so a curve falling below the
 *          dashed line at 1 has converged. Iterations a device limited are marked, since their step is not the raw
 *          Newton candidate.
 */
void DrawNewtonConvergence(const std::vector<Core::NewtonIteration> &trace) {
    if (trace.empty()) {
        return;
    }
    DrawFieldLabel("Newton convergence");
    const std::vector<double> iterations = SeriesOf(trace, &Core::NewtonIteration::Iteration);
    const std::vector<double> residuals = SeriesOf(trace, &Core::NewtonIteration::Residual);
    const std::vector<double> deltas = SeriesOf(trace, &Core::NewtonIteration::StepDelta);
    std::vector<double> limited_x;
    std::vector<double> limited_y;
    for (std::size_t index = 0; index < trace.size(); ++index) {
        if (trace[index].IsLimited) {
            limited_x.push_back(iterations[index]);
            limited_y.push_back(residuals[index]);
        }
    }
    const auto count = static_cast<int>(trace.size());
    if (ImPlot::BeginPlot("##newton_convergence", ImVec2(-1, ImGui::GetFontSize() * CONVERGENCE_HEIGHT))) {
        ImPlot::SetupAxis(ImAxis_X1, "Iteration");
        ImPlot::SetupAxis(ImAxis_Y1, "Normalized", ImPlotAxisFlags_AutoFit);
        ImPlot::SetupAxisScale(ImAxis_Y1, ImPlotScale_Log10);
        ImPlot::SetupAxisLimits(ImAxis_X1, 1, std::max(2, count), ImGuiCond_Always);
        ImPlot::PlotLine("Residual", iterations.data(), residuals.data(), count);
        ImPlot::PlotLine("Step", iterations.data(), deltas.data(), count);
        if (!limited_x.empty()) {
            ImPlot::PlotScatter("Limited", limited_x.data(), limited_y.data(), static_cast<int>(limited_x.size()));
        }
        const double one[] = {1.0};
        ImPlot::PlotInfLines("Tolerance", one, 1);
        ImPlot::EndPlot();
    }
    ImGui::SetItemTooltip("Residual: the largest KCL/KVL mismatch over its row tolerance. Step: the largest change "
                          "from the previous iterate over its unknown tolerance. Both converge at 1; the solve also "
                          "needs a step no device limited");
}

} // namespace GUI
