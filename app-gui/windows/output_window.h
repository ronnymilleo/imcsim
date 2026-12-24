/**
 * @file    output_window.h
 * @brief   Window that plots the transient, AC sweep and DC sweep results of the schematic.
 */

#ifndef IMCSIM_OUTPUT_WINDOW_H
#define IMCSIM_OUTPUT_WINDOW_H

#include "analysis/analysis_controls.h"
#include "imgui.h"
#include "plots/logic_buses.h"
#include "plots/math_channels.h"
#include "plots/plot_export.h"
#include "plots/plot_exporter.h"
#include "plots/reference_traces.h"
#include "results/playback.h"
#include "results/result_store.h"
#include "schematic/preferences.h"
#include "schematic/schematic.h"
#include "simulation/simulation_results.h"
#include "windows/app_window.h"
#include "windows/output_tabs/ac_sensitivity_tab.h"
#include "windows/output_tabs/ac_sweep_tab.h"
#include "windows/output_tabs/dc_sweep_tab.h"
#include "windows/output_tabs/frame_results.h"
#include "windows/output_tabs/harmonic_balance_tab.h"
#include "windows/output_tabs/load_pull_tab.h"
#include "windows/output_tabs/loop_stability_tab.h"
#include "windows/output_tabs/measurements_tab.h"
#include "windows/output_tabs/monte_carlo_tab.h"
#include "windows/output_tabs/noise_tab.h"
#include "windows/output_tabs/operating_point_tab.h"
#include "windows/output_tabs/plot_tab.h"
#include "windows/output_tabs/pole_zero_tab.h"
#include "windows/output_tabs/power_sweep_tab.h"
#include "windows/output_tabs/s_parameter_tab.h"
#include "windows/output_tabs/spectrum_tab.h"
#include "windows/output_tabs/transient_tab.h"
#include "windows/output_tabs/wav_export_control.h"
#include <cstddef>
#include <optional>
#include <vector>

namespace GUI {

/**
 * @class   OutputWindow
 * @brief   Plots the node voltages and component currents of the last transient over time, the last AC sweep as
 *          a Bode plot, and the last DC sweep against its swept source.
 * @details The results come from the ResultStore, which the analysis controls fill, so the plots disappear as
 *          soon as the circuit changes. Plots show only the measured traces, picked with the Probe tool of the
 *          editor or in the list beside the plots; voltages take the colors the editor gives the nodes, and
 *          currents are dashed on the secondary Y axis on the right. Hovering a plot reads every shown trace at
 *          the nearest sample. The axes of each analysis fit its new results, and keep zoom and pan until the
 *          next one; the voltage and current axes also fit whenever their measured traces change. Like an
 *          oscilloscope, the transient, the Bode plots and the DC sweep have two cursors and a panel on their right
 *          that measures every shown trace: the transient between the cursors or over what is visible, the DC sweep
 *          the same way with the value, change and slope between its cursors, the Bode plot over the whole sweep.
 *          The Spectrum tab transforms the measured traces of the transient over the span its
 *          statistics measure, and reads the fundamental, the harmonics and the THD of each, as a spectrum
 *          analyzer would. The Noise tab plots the noise density at the output and referred to the input on
 *          log-log axes, with the share of each part, and the Transfer function tab lists its DC gain and its
 *          input and output impedances, and the Truth table tab lists the outputs of every combination of some logic
 * inputs. Math channels add traces computed from the others, such as V(1)-V(2) or V(1)*I(R1), to the transient and DC
 * sweep plots: voltages and currents keep their axes, and any other unit, or none, goes on a third axis. Export saves
 * the plot of the current tab as an SVG image, redrawn from its data at a chosen size and theme over the visible X
 * range, or as a CSV table of every sample. It starts closed and opens on the tab of each new result. It also comes to
 * the front then, unless the user turned that off in the View menu: a dot on its title or tab then tells a new result
 * is waiting.
 * The window keeps the list of traces, the math channels and the tab bar; each tab that plots is a class of its own,
 * which keeps its cursors, its view and the fit of its axes.
 */
class OutputWindow : public AppWindow {
public:
    OutputWindow(Schematic &schematic,
                 ResultStore &results,
                 AnalysisControls &controls,
                 TransientPlayback &playback,
                 Preferences &preferences);
    ~OutputWindow() override = default;

    PlotTab GetShownTab() const;
    void ShowTab(PlotTab tab, bool may_come_to_front = true);
    void UpdateAudio();
    void StopAudio();
    const PinnedReferenceTraces &GetReferences() const;
    void OpenExportPopup();
    void SetTransientCursors(double cursor_a, double cursor_b);
    void SetTransientXAxis(XAxisSelection selection);

private:
    Schematic &m_Schematic;
    ResultStore &m_Results;
    AnalysisControls &m_Controls;
    TransientPlayback &m_Playback;
    /// Whether a new result brings the window to the front, and the coloring the Sensitivity tab switches on.
    Preferences &m_Preferences;

    // Math channels
    MathChannels m_MathChannels;
    LogicBuses m_Buses; ///< The panel of the logic buses, which the transient plot draws as lanes of numbers.
    /// Over the whole run, or none while it grows; the plot of a run in progress evaluates the window instead.
    std::optional<FullMath> m_FullMath;

    // Tabs
    OperatingPointTab m_OperatingPointTab;
    TransientTab m_TransientTab;
    SpectrumTab m_SpectrumTab;
    ACSweepTab m_ACSweepTab;
    DCSweepTab m_DCSweepTab;
    NoiseTab m_NoiseTab;
    ACSensitivityTab m_ACSensitivityTab;
    PoleZeroTab m_PoleZeroTab;
    SParameterTab m_SParameterTab;
    HarmonicBalanceTab m_HarmonicBalanceTab;
    PowerSweepTab m_PowerSweepTab; ///< Shown in the Harmonic balance tab in place of it when the last run swept power.
    LoadPullTab m_LoadPullTab; ///< Shown in the Harmonic balance tab in place of it when the last run pulled the load.
    LoopStabilityTab m_LoopStabilityTab;
    MeasurementsTab m_MeasurementsTab;
    MonteCarloTab m_MonteCarloTab;
    PlotTab m_ShownTab = PlotTab::TRANSIENT; ///< The tab shown this frame, which Export saves.
    std::optional<PlotTab> m_TabToShow;      ///< Tab to bring to the front on the next frame, after a new result.
    /// The tab the user is on, which the bar keeps while its result is gone; none before the first result.
    std::optional<PlotTab> m_KeptTab;
    std::vector<PlotTab> m_OtherTabs; ///< The tabs without a result, which More lists.

    PlotExporter m_Exporter;
    bool m_IsExportPopupRequested = false; ///< Opens the Export popup from DrawExportButton() on the next frame.
    WavExportControl m_WavExport;
    PinnedReferenceTraces m_References;
    /// Document version matching m_References; replacing the schematic clears pinned traces.
    std::size_t m_ReferenceDocumentVersion = 0;

    // Frame
    void Draw() override;
    void SyncReferenceDocument();
    const std::vector<Core::ComponentTrace> &GetListedCurrents() const;
    std::size_t GetListedNodeCount() const;
    void UpdateFullMath();
    FrameResults EvaluateFrame(std::size_t node_count, const std::vector<Core::ComponentTrace> &currents) const;
    void DrawTraceList(std::size_t node_count, const std::vector<Core::ComponentTrace> &currents);
    void DrawMathPanel(std::size_t node_count, const std::vector<Core::ComponentTrace> &currents);
    void DrawBusPanel(std::size_t node_count);

    // Tabs
    bool DrawTabs(const FrameResults &frame);
    TabResults FindTabResults() const;
    std::optional<Analysis> FindFailedAnalysis(PlotTab tab) const;
    void DrawRunFailure(Analysis analysis) const;
    void DrawTab(PlotTab tab, const FrameResults &frame);
    void DrawPlotTab(PlotTab tab, const FrameResults &frame);
    void DrawTableTab(PlotTab tab);
    void DrawSensitivity();
    void DrawMonteCarlo();
    void DrawOtherAnalyses(float width);

    // Export
    void DrawCopyForAiButton(ImVec2 tab_row,
                             float tab_row_width,
                             float export_width,
                             float copy_ai_width,
                             float spacing) const;
    void DrawExportButton(ImVec2 tab_row, float tab_row_width, float export_width, const FrameResults &frame);
    bool CanExport(const FrameResults &frame) const;
    bool HasLongerRun() const;
    ExportFigure BuildShownFigure(const FrameResults &frame, bool is_whole_run, bool is_table) const;
};

} // namespace GUI

#endif // IMCSIM_OUTPUT_WINDOW_H
