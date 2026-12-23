/**
 * @file    ac_sweep_tab.cpp
 * @brief   The AC sweep tab of the Output window: the Bode plots of the measured traces and their response.
 */

#include "windows/output_tabs/ac_sweep_tab.h"

#include "implot.h"
#include "plots/plot_figures.h"
#include "plots/statistics_table.h"
#include "results/trace_statistics.h"
#include "windows/output_tabs/cursor_widgets.h"
#include "windows/output_tabs/plot_widgets.h"
#include "windows/output_tabs/statistics_widgets.h"
#include "windows/output_tabs/step_widgets.h"
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace GUI {

namespace {

/**
 * @struct  BodeReferenceView
 * @brief   Borrowed pointers into an optional pinned Bode reference snapshot.
 */
struct BodeReferenceView {
    const std::vector<double> *Frequencies = nullptr;
    const std::vector<ReferenceSeries> *Magnitudes = nullptr;
    const std::vector<ReferenceSeries> *Phases = nullptr;
};

BodeReferenceView MakeBodeReferenceView(const BodeReference *const reference) {
    if (reference == nullptr) {
        return {};
    }
    return {.Frequencies = &reference->Frequencies, .Magnitudes = &reference->Magnitudes, .Phases = &reference->Phases};
}

bool HasReferenceAxis(const BodeReference *const reference, const ImAxis axis) {
    return reference != nullptr && HasReferenceOnAxis(reference->Magnitudes, axis);
}

std::string ResolveBodeThirdAxisName(const ACMathTraces &math, const BodeReference *const reference) {
    const std::string live_unit = ThirdAxisUnit(math.Magnitudes);
    if (!live_unit.empty()) {
        return live_unit;
    }
    if (reference != nullptr && !reference->ThirdAxisUnit.empty()) {
        return reference->ThirdAxisUnit;
    }
    return "Math";
}

void DrawEmptyACSweep(std::optional<BodeReference> *const reference) {
    ImGui::TextDisabled("No AC sweep for the current circuit; pick it beside Run in the editor");
    if (reference == nullptr || !reference->has_value()) {
        return;
    }
    const ReferenceAction action = DrawReferenceControls(false, true);
    ImGui::SameLine();
    ImGui::TextDisabled("Pinned reference kept; run again to compare");
    if (action == ReferenceAction::CLEAR) {
        reference->reset();
    }
}

void ApplyBodeReferenceAction(const ReferenceAction action,
                              const Core::ACSweep &sweep,
                              const ACMathTraces &math,
                              Schematic &schematic,
                              std::optional<BodeReference> *const reference) {
    if (reference == nullptr) {
        return;
    }
    if (action == ReferenceAction::CLEAR) {
        reference->reset();
    } else if (action == ReferenceAction::PIN) {
        *reference = CaptureACSweepReference(sweep, math, schematic);
    }
}

} // namespace

/**
 * @brief   Creates the tab.
 * @param[in] schematic  Schematic that keeps the measurements and the names of nets; it must outlive the tab.
 * @param[in] results    Results whose AC sweep is shown; they must outlive the tab.
 */
ACSweepTab::ACSweepTab(Schematic &schematic, ResultStore &results) : m_Schematic(schematic), m_Results(results) {
}

/**
 * @brief   Draws the tab: the step picker of a stepped run, both Bode plots and the response of every shown trace.
 * @param[in]     frame      Whether any trace is measured, and the math channels over the sweep with their errors.
 * @param[in,out] exporter   Plot exporter used by the stepped-run CSV export button, or null when unavailable.
 * @param[in,out] reference  Pinned AC sweep Bode snapshot owned by OutputWindow, or null when unavailable.
 */
void ACSweepTab::Draw(const FrameResults &frame, PlotExporter *exporter, std::optional<BodeReference> *reference) {
    const auto &sweep = m_Results.GetACSweep();
    if (!sweep) {
        DrawEmptyACSweep(reference);
        return;
    }
    const bool has_reference = reference != nullptr && reference->has_value();
    const bool has_traces = frame.AnythingMeasured || !frame.ACSweepMath.Magnitudes.empty();
    const bool can_pin = reference != nullptr && m_ViewMode == ACSweepView::BODE && has_traces;
    ReferenceAction action = ReferenceAction::NONE;
    DrawWithStatistics(
        [&] {
            const float right_edge = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x;
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s",
                                has_traces
                                    ? "Relative to the AC magnitude of the sources: a magnitude of 1 reads as gain"
                                    : NOTHING_MEASURED);
            if (m_ViewMode == ACSweepView::BODE) {
                DrawCursorToggle(m_Cursors, right_edge);
            }
            DrawMathErrors(frame.ACSweepErrors);
            DrawViewChoices();
            DrawViewOptions();
            if (m_ViewMode == ACSweepView::BODE || has_reference) {
                ImGui::SameLine(0.0f, ImGui::GetFontSize());
                action = DrawReferenceControls(can_pin, has_reference);
            }
            DrawStepSelectors();
            DrawSelectedView(*sweep, frame.ACSweepMath, has_reference ? &**reference : nullptr);
        },
        [&] { DrawStatistics(*sweep, frame.ACSweepMath, exporter); });
    ApplyBodeReferenceAction(action, *sweep, frame.ACSweepMath, m_Schematic, reference);
}

/**
 * @brief   The checkboxes of the views that have an option: the poles and zeros on Bode, the mirror on Nyquist.
 */
void ACSweepTab::DrawViewOptions() {
    if (m_ViewMode == ACSweepView::BODE && m_Results.GetPoleZero()) {
        ImGui::SameLine();
        ImGui::Checkbox("Show poles and zeros", &m_ShowPoleZero);
        ImGui::SetItemTooltip("Mark the natural frequency of each pole (p) and zero (z) of the last Poles and zeros "
                              "analysis with a dashed line; the colors are those of its s-plane");
    }
    if (m_ViewMode == ACSweepView::NYQUIST) {
        ImGui::SameLine();
        ImGui::Checkbox("Mirror negative frequencies", &m_MirrorNegativeFrequencies);
        ImGui::SetItemTooltip("Draw the conjugate branch H(-jw) = conj(H(jw)) dashed to complete the Nyquist "
                              "contour");
    }
}

/**
 * @brief   The selectors of the stepped run: the outer value of a grid and the inner value of its selected family.
 */
void ACSweepTab::DrawStepSelectors() {
    const auto &grid = m_Results.GetACSweepGrid();
    if (grid) {
        ImGui::PushID("outer_step");
        if (const std::optional<std::size_t> picked =
                DrawStepSelector(grid->Parameter, grid->Unit, grid->Values, grid->Selected, "Outer step")) {
            m_Results.SelectACSweepOuterStep(*picked);
        }
        ImGui::PopID();
    }
    if (const auto &steps = m_Results.GetACSweepSteps()) {
        if (const std::optional<std::size_t> picked = DrawStepSelector(steps->Parameter,
                                                                       steps->Unit,
                                                                       steps->Values,
                                                                       steps->Selected,
                                                                       grid ? "Inner step" : "Shown step")) {
            m_Results.SelectACSweepStep(*picked);
        }
    }
}

/**
 * @brief   Draws the selected view, falling back to Bode when the heat map has no stepped sweep to color.
 * @param[in] sweep      The sweep of the selected step.
 * @param[in] math       The math channels over the sweep.
 * @param[in] reference  Pinned Bode reference snapshot, or null when none is pinned.
 */
void ACSweepTab::DrawSelectedView(const Core::ACSweep &sweep,
                                  const ACMathTraces &math,
                                  const BodeReference *reference) {
    if (m_ViewMode == ACSweepView::HEATMAP && !m_Results.GetACSweepSteps()) {
        m_ViewMode = ACSweepView::BODE;
    }
    if (m_ViewMode == ACSweepView::BODE) {
        DrawPlots(sweep, math, reference);
    } else if (m_ViewMode == ACSweepView::HEATMAP) {
        DrawACSweepHeatmap(m_Results, m_Heatmap);
    } else {
        DrawComplexView(sweep, math);
    }
}

/**
 * @brief   Tells whether the tab has something to export.
 * @param[in] frame  Whether any trace is measured, and the math channels over the sweep.
 * @return  True when the active view (Bode, Nyquist, Polar, or Heat map) has data to export.
 */
bool ACSweepTab::CanExport(const FrameResults &frame) const {
    if (m_ViewMode == ACSweepView::HEATMAP) {
        return CanExportACSweepHeatmap(m_Results, m_Heatmap);
    }
    return m_Results.GetACSweep() && (frame.AnythingMeasured || !frame.ACSweepMath.Magnitudes.empty());
}

/**
 * @brief   The figure of the active AC sweep view (Bode, Nyquist, Polar, or Heat map) for the export.
 * @param[in] frame  The math channels over the sweep.
 * @return  The figure, or an empty one without an AC sweep.
 */
ExportFigure ACSweepTab::BuildFigure(const FrameResults &frame) const {
    if (m_ViewMode == ACSweepView::HEATMAP) {
        return BuildACSweepHeatmapFigure(m_Results, m_Heatmap);
    }
    if (const std::optional<Core::ACSweep> &sweep = m_Results.GetACSweep()) {
        if (m_ViewMode == ACSweepView::BODE) {
            return BuildACSweepFigure(*sweep, frame.ACSweepMath, m_Results, m_Schematic, m_View);
        }
        const ComplexPlaneKind kind =
            m_ViewMode == ACSweepView::NYQUIST ? ComplexPlaneKind::NYQUIST : ComplexPlaneKind::POLAR;
        return BuildACSweepComplexFigure(*sweep,
                                         frame.ACSweepMath,
                                         m_Results,
                                         m_Schematic,
                                         kind,
                                         m_MirrorNegativeFrequencies);
    }
    return {};
}

void ACSweepTab::DrawViewChoices() {
    if (ImGui::RadioButton("Bode", m_ViewMode == ACSweepView::BODE)) {
        m_ViewMode = ACSweepView::BODE;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Nyquist", m_ViewMode == ACSweepView::NYQUIST)) {
        m_ViewMode = ACSweepView::NYQUIST;
        m_IsComplexFitting = true;
    }
    ImGui::SetItemTooltip("Complex-plane locus Re vs Im with the unit circle and critical point (-1, 0)");
    ImGui::SameLine();
    if (ImGui::RadioButton("Polar", m_ViewMode == ACSweepView::POLAR)) {
        m_ViewMode = ACSweepView::POLAR;
        m_IsComplexFitting = true;
    }
    ImGui::SetItemTooltip("Magnitude and phase on concentric circles and 30-degree angle spokes");
    ImGui::SameLine();
    const bool has_steps = m_Results.GetACSweepSteps().has_value();
    ImGui::BeginDisabled(!has_steps);
    if (ImGui::RadioButton("Heat map", m_ViewMode == ACSweepView::HEATMAP)) {
        m_ViewMode = ACSweepView::HEATMAP;
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("Gain or phase of one trace over frequency and the stepped values, as a color grid; needs a "
                          "stepped AC sweep");
}

void ACSweepTab::DrawComplexView(const Core::ACSweep &sweep, const ACMathTraces &math) {
    ShownTraces shown{.Nodes = ListMeasuredNodes(sweep.NodeMagnitudesDecibels.size(), m_Schematic),
                      .Currents = ListMeasuredCurrents(sweep.CurrentMagnitudesDecibels, m_Schematic),
                      .MathLabels = ListMathLabels(math.Magnitudes)};
    const TraceFits fits = m_Fit.TakeFits(m_Results.GetACSweepVersion(), std::move(shown));
    if (fits.IsNewResult || fits.HaveVoltagesChanged || fits.HaveCurrentsChanged || fits.HasMathChanged) {
        m_IsComplexFitting = true;
    }
    const std::vector<ComplexLocus> loci = BuildACSweepComplexLoci(sweep, math, m_Results, m_Schematic);
    const ComplexPlaneKind kind =
        m_ViewMode == ACSweepView::NYQUIST ? ComplexPlaneKind::NYQUIST : ComplexPlaneKind::POLAR;
    m_ComplexPlot.Draw(
        kind == ComplexPlaneKind::NYQUIST ? "##ac_nyquist" : "##ac_polar",
        kind,
        loci,
        m_MirrorNegativeFrequencies,
        false,
        m_IsComplexFitting,
        [&](const std::size_t locus_index, const std::size_t sample_index) {
            return DescribeACSweepComplexReading(sweep.Frequencies[sample_index], loci[locus_index], sample_index);
        });
}

/**
 * @brief   Currents go on the secondary axis of both plots: their magnitudes are relative to 1 A instead of 1 V, and
 *          their phases follow so each current stays on the same side in both plots. Math channels in volts or amperes
 *          share those axes; any other unit, such as the ohms of an impedance, goes on a third.
 * @details Both plots share their frequency range and cursors, so zooming one zooms the other.
 */
void ACSweepTab::DrawPlots(const Core::ACSweep &sweep, const ACMathTraces &math, const BodeReference *reference) {
    ShownTraces shown{.Nodes = ListMeasuredNodes(sweep.NodeMagnitudesDecibels.size(), m_Schematic),
                      .Currents = ListMeasuredCurrents(sweep.CurrentMagnitudesDecibels, m_Schematic),
                      .MathLabels = ListMathLabels(math.Magnitudes)};
    const bool shows_currents = !shown.Currents.empty();
    const bool has_voltages = HasMeasuredVoltage(sweep.NodeMagnitudesDecibels.size(), m_Schematic)
                           || UsesAxis(math.Magnitudes, ImAxis_Y1) || HasReferenceAxis(reference, ImAxis_Y1);
    const bool has_current_axis =
        shows_currents || UsesAxis(math.Magnitudes, ImAxis_Y2) || HasReferenceAxis(reference, ImAxis_Y2);
    const bool has_third_axis = UsesAxis(math.Magnitudes, ImAxis_Y3) || HasReferenceAxis(reference, ImAxis_Y3);
    const PlotFits fits{.Fits = m_Fit.TakeFits(m_Results.GetACSweepVersion(), std::move(shown)),
                        .ShowsCurrents = shows_currents,
                        .HasCurrentAxis = has_current_axis,
                        .HasThirdAxis = has_third_axis,
                        .VoltageAxisFlags = VoltageAxisFlags(has_voltages, has_current_axis || has_third_axis),
                        .Height = PlotHeight(2)};
    const std::string third_name = ResolveBodeThirdAxisName(math, reference);
    const BodeReferenceView ref_view = MakeBodeReferenceView(reference);
    DrawPlot(sweep,
             {.Id = "Magnitude##ac",
              .VoltageAxis = "Gain (dB)",
              .CurrentAxis = "Current (dB)",
              .ThirdAxis = std::format("{} (dB)", third_name),
              .Unit = " dB",
              .Nodes = &Core::ACSweep::NodeMagnitudesDecibels,
              .Currents = &Core::ACSweep::CurrentMagnitudesDecibels,
              .Math = &math.Magnitudes,
              .ReferenceFrequencies = ref_view.Frequencies,
              .Reference = ref_view.Magnitudes,
              .HasLabels = true},
             fits);
    DrawPlot(sweep,
             {.Id = "Phase##ac",
              .VoltageAxis = "Phase (deg)",
              .CurrentAxis = "Current phase (deg)",
              .ThirdAxis = std::format("{} phase (deg)", third_name),
              .Unit = " deg",
              .Nodes = &Core::ACSweep::NodePhasesDegrees,
              .Currents = &Core::ACSweep::CurrentPhasesDegrees,
              .Math = &math.Phases,
              .ReferenceFrequencies = ref_view.Frequencies,
              .Reference = ref_view.Phases,
              .HasLabels = false},
             fits);
}

/**
 * @brief   One of the two plots: the pinned reference and other steps faint, the measured traces, the math channels,
 *          the poles and zeros and the cursors, on a logarithmic frequency axis.
 */
void ACSweepTab::DrawPlot(const Core::ACSweep &sweep, const BodePlot &plot, const PlotFits &fits) {
    SetNextFits(fits.Fits, *plot.Math);
    const bool has_reference =
        plot.Reference != nullptr && plot.ReferenceFrequencies != nullptr && !plot.Reference->empty();
    if (!BeginTracePlot(plot.Id, ImVec2(-1.0f, fits.Height), has_reference)) {
        return;
    }
    ImPlot::SetupAxes("Frequency", plot.VoltageAxis, ImPlotAxisFlags_None, fits.VoltageAxisFlags);
    SetupLogFrequencyAxis(&m_View);
    if (fits.HasCurrentAxis) {
        ImPlot::SetupAxis(ImAxis_Y2, plot.CurrentAxis, ImPlotAxisFlags_AuxDefault);
    }
    if (fits.HasThirdAxis) {
        ImPlot::SetupAxis(ImAxis_Y3, plot.ThirdAxis.c_str(), ImPlotAxisFlags_AuxDefault);
    }
    if (has_reference) {
        PlotReferenceSeries(*plot.ReferenceFrequencies, *plot.Reference);
    }
    const auto &steps = m_Results.GetACSweepSteps();
    std::vector<StepTraces> step_traces;
    if (steps) {
        step_traces = MakeStepTraces(steps->Results, &Core::ACSweep::Frequencies, plot.Nodes, plot.Currents);
        PlotOtherSteps(step_traces, steps->Selected, m_Schematic, fits.ShowsCurrents, {});
    }
    std::vector<PlottedTrace> plotted;
    PlotNodes(sweep.Frequencies, sweep.*plot.Nodes, m_Schematic, plot.Unit, "", plotted);
    if (fits.ShowsCurrents) {
        PlotCurrents(sweep.Frequencies, sweep.*plot.Currents, m_Schematic, plot.Unit, "", plotted);
    }
    PlotMath(sweep.Frequencies, *plot.Math, "", plotted, plot.Unit);
    if (steps && plot.HasLabels) {
        LabelSteps(step_traces,
                   steps->Selected,
                   ListStepLabels(steps->Parameter, steps->Unit, steps->Values),
                   m_Schematic,
                   fits.ShowsCurrents,
                   {});
    }
    DrawRoots(plot.HasLabels);
    DrawCursors(m_Cursors, true);
    DrawCursorReadout(sweep.Frequencies, "Hz", true, plotted);
    ImPlot::EndPlot();
}

/**
 * @brief   Marks the poles and zeros with a dashed vertical line each, when the user asked and there is a result.
 * @param[in] has_labels  Whether the lines are labelled with their frequency, as on the magnitude plot.
 * @note    Call it inside a plot.
 */
void ACSweepTab::DrawRoots(const bool has_labels) {
    if (m_ShowPoleZero && m_Results.GetPoleZero()) {
        DrawRootMarkers(*m_Results.GetPoleZero(), has_labels);
    }
}

/**
 * @brief   Like the measurements of a network analyzer: peak, -3 dB band, unity gain and phase margin for every shown
 *          trace, always over the whole sweep, since they describe the response and a narrower span would move the peak
 *          that the -3 dB points refer to; the cursors only read the gain and phase at two frequencies.
 */
void ACSweepTab::DrawStatistics(const Core::ACSweep &sweep, const ACMathTraces &math, PlotExporter *exporter) {
    const bool use_cursors = m_ViewMode == ACSweepView::BODE;
    const PlotCursors &cursors = m_Cursors;
    const CursorReadings cursor_readings =
        use_cursors ? ReadCursors(cursors, "Hz", {ReadCursorDecades(cursors)}) : CursorReadings{};
    DrawStatisticsHeader("Response over the whole sweep");
    std::vector<PlottedTrace> magnitudes =
        ListTraces(sweep.NodeMagnitudesDecibels, sweep.CurrentMagnitudesDecibels, m_Schematic, " dB", " dB");
    std::vector<PlottedTrace> phases =
        ListTraces(sweep.NodePhasesDegrees, sweep.CurrentPhasesDegrees, m_Schematic, " deg", " deg");
    for (std::size_t index = 0; index < math.Magnitudes.size(); ++index) {
        const MathTrace &magnitude = math.Magnitudes[index];
        magnitudes.push_back(ToPlottedTrace(magnitude, " dB"));
        phases.push_back({magnitude.Label, &math.Phases[index].Values, " deg", magnitude.Color});
    }
    if (magnitudes.empty()) {
        ImGui::TextDisabled("Measure a trace to see its statistics");
    } else {
        std::vector<BodeTrace> traces;
        for (std::size_t index = 0; index < magnitudes.size(); ++index) {
            traces.push_back({.MagnitudesDecibels = *magnitudes[index].Values, .PhasesDegrees = *phases[index].Values});
        }
        const std::vector<StatisticsRow> rows =
            BuildBodeStatistics(sweep.Frequencies, traces, use_cursors ? GetShownCursors(cursors) : std::nullopt);
        DrawTraceTable("bode_statistics", magnitudes, rows, cursor_readings);
    }
    if (const auto &steps = m_Results.GetACSweepSteps()) {
        if (const std::optional<std::size_t> picked =
                m_StepMeasures.DrawACSweep(*steps, m_Results.GetACSweepVersion(), m_Schematic, exporter)) {
            m_Results.SelectACSweepStep(*picked);
        }
    }
}

} // namespace GUI
