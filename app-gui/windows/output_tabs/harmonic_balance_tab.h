/**
 * @file    harmonic_balance_tab.h
 * @brief   The Harmonic balance tab of the Output window: harmonic spectra, reconstructed periodic waveforms and THD.
 */

#ifndef IMCSIM_HARMONIC_BALANCE_TAB_H
#define IMCSIM_HARMONIC_BALANCE_TAB_H

#include "plots/harmonic_balance_view.h"
#include "plots/plot_export.h"
#include "plots/plot_exporter.h"
#include "plots/plot_types.h"
#include "plots/trace_fit_state.h"
#include "results/result_store.h"
#include "schematic/preferences.h"
#include "schematic/schematic.h"
#include "windows/output_tabs/two_tone_measures_panel.h"
#include <array>
#include <cstddef>
#include <optional>
#include <vector>

namespace GUI {

/**
 * @class   HarmonicBalanceTab
 * @brief   Draws the harmonic balance spectrum, reconstructed periodic waveforms, DC/THD summaries and harmonic table.
 */
class HarmonicBalanceTab {
public:
    HarmonicBalanceTab(Schematic &schematic, const ResultStore &results, Preferences &preferences);

    void Draw(PlotExporter &exporter);

    // Export
    bool CanExport() const;
    ExportFigure BuildFigure() const;

private:
    Schematic &m_Schematic;
    const ResultStore &m_Results;
    Preferences &m_Preferences;

    TraceFitState m_SpectrumFit;
    TraceFitState m_WaveformFit;
    PlotSpan m_WaveformView;

    HarmonicScale m_Scale = HarmonicScale::LINEAR;
    std::optional<HarmonicScale> m_DrawnScale;
    std::optional<HarmonicAmplitudeUnit> m_DrawnAmplitudeUnit;
    int m_Cycles = 1;
    std::optional<int> m_DrawnCycles;
    double m_WindowSeconds = 1e-3;
    std::optional<double> m_DrawnWindowSeconds;
    std::size_t m_LoadedWindowVersion = 0;
    std::array<char, 32> m_WindowText{};
    bool m_IsWindowInvalid = false;
    std::size_t m_SelectedTableTrace = 0;
    TwoToneMeasuresPanel m_TwoToneMeasures;

    // Controls and views
    void SyncWaveformWindow(const Core::HarmonicBalance &result);
    void SetWaveformWindow(double window_seconds);
    void DrawControls(const Core::HarmonicBalance &result, bool has_measured, PlotExporter &exporter);
    void DrawWindowControl(const Core::HarmonicBalance &result);
    void DrawSpectrumPlot(const Core::HarmonicBalance &result, bool has_voltages, bool has_currents, float height);
    void SetupSpectrumAxes(bool has_voltages, bool has_currents) const;
    void PlotSpectrumStems(const Core::HarmonicBalance &result, bool has_voltages, bool has_currents) const;
    void DrawWaveformPlot(const Core::HarmonicBalance &result, bool has_voltages, bool has_currents, float height);
    void DrawStatistics(const Core::HarmonicBalance &result);

    // Fits
    TraceFits TakeSpectrumFits(const Core::HarmonicBalance &result);
    TraceFits TakeWaveformFits(const Core::HarmonicBalance &result);
};

} // namespace GUI

#endif // IMCSIM_HARMONIC_BALANCE_TAB_H
