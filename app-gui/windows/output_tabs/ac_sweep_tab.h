/**
 * @file    ac_sweep_tab.h
 * @brief   The AC sweep tab of the Output window: the Bode plots of the measured traces and their response.
 */

#ifndef IMCSIM_AC_SWEEP_TAB_H
#define IMCSIM_AC_SWEEP_TAB_H

#include "plots/ac_complex_view.h"
#include "plots/plot_export.h"
#include "plots/plot_types.h"
#include "plots/reference_traces.h"
#include "plots/trace_fit_state.h"
#include "results/result_store.h"
#include "schematic/schematic.h"
#include "simulation/simulation_results.h"
#include "windows/output_tabs/ac_heatmap_view.h"
#include "windows/output_tabs/complex_plane_plot.h"
#include "windows/output_tabs/frame_results.h"
#include "windows/output_tabs/step_measure_widgets.h"
#include <optional>
#include <string>
#include <vector>

namespace GUI {

/**
 * @class   ACSweepTab
 * @brief   Plots the last AC sweep as magnitude and phase on a logarithmic frequency axis, with the response of every
 *          shown trace on the right, as a network analyzer would.
 * @details Both plots share their frequency range and cursors, so zooming one zooms the other. Currents go on the
 *          secondary axis of both, relative to 1 A instead of 1 V, and math channels of any other unit on a third. With
 * a pole-zero result, the plots can mark the natural frequency of every pole and zero.
 */
class ACSweepTab {
public:
    ACSweepTab(Schematic &schematic, ResultStore &results);

    void Draw(const FrameResults &frame,
              PlotExporter *exporter = nullptr,
              std::optional<BodeReference> *reference = nullptr);

    // Export
    bool CanExport(const FrameResults &frame) const;
    ExportFigure BuildFigure(const FrameResults &frame) const;

private:
    /**
     * @struct  BodePlot
     * @brief   What sets one of the two plots apart: its axes, the values of the sweep it reads and its math traces.
     */
    struct BodePlot {
        const char *Id;
        const char *VoltageAxis;
        const char *CurrentAxis;
        std::string ThirdAxis;
        const char *Unit; ///< Unit of the cursor readout, such as " dB".
        std::vector<std::vector<double>> Core::ACSweep::*Nodes;
        std::vector<Core::ComponentTrace> Core::ACSweep::*Currents;
        const std::vector<MathTrace> *Math;
        /// Pinned frequency grid and reference series for this Bode panel, or null when none is pinned.
        const std::vector<double> *ReferenceFrequencies = nullptr;
        const std::vector<ReferenceSeries> *Reference = nullptr;
        /// The magnitude plot labels the steps and the poles and zeros; the phase plot only marks them.
        bool HasLabels;
    };

    /**
     * @struct  PlotFits
     * @brief   What both plots share in a frame: which axes fit and which traces they show.
     */
    struct PlotFits {
        TraceFits Fits;
        bool ShowsCurrents;
        bool HasCurrentAxis;
        bool HasThirdAxis;
        ImPlotAxisFlags VoltageAxisFlags;
        float Height;
    };

    Schematic &m_Schematic;
    ResultStore &m_Results;
    /// What the plots showed last frame, so their axes fit for a new result and when their traces change.
    TraceFitState m_Fit;
    PlotCursors m_Cursors;                   ///< Shared by both plots.
    PlotSpan m_View{.From = 1.0, .To = 1e6}; ///< The visible frequency range, shared by both plots.
    /// Whether the plots mark the poles and zeros of the last pole-zero analysis, when there is one.
    bool m_ShowPoleZero = false;
    ACSweepView m_ViewMode = ACSweepView::BODE;
    bool m_MirrorNegativeFrequencies = false; ///< Draws the conjugate negative-frequency locus on Nyquist plots.
    bool m_IsComplexFitting = true;
    ComplexPlanePlot m_ComplexPlot;
    StepMeasurePanel m_StepMeasures;
    HeatmapViewState m_Heatmap; ///< What the heat map view shows, kept across frames.

    void DrawViewChoices();
    void DrawViewOptions();
    void DrawStepSelectors();
    void DrawSelectedView(const Core::ACSweep &sweep, const ACMathTraces &math, const BodeReference *reference);
    void DrawComplexView(const Core::ACSweep &sweep, const ACMathTraces &math);
    void DrawPlots(const Core::ACSweep &sweep, const ACMathTraces &math, const BodeReference *reference);
    void DrawPlot(const Core::ACSweep &sweep, const BodePlot &plot, const PlotFits &fits);
    void DrawRoots(bool has_labels);
    void DrawStatistics(const Core::ACSweep &sweep, const ACMathTraces &math, PlotExporter *exporter);
};

} // namespace GUI

#endif // IMCSIM_AC_SWEEP_TAB_H
