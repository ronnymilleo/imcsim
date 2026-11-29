/**
 * @file    plot_tab.h
 * @brief   The tabs of the Output window and which of them the tab bar shows.
 */

#ifndef IMCSIM_PLOT_TAB_H
#define IMCSIM_PLOT_TAB_H

#include "schematic/simulation_settings.h"
#include <array>
#include <cstddef>
#include <optional>
#include <vector>

namespace GUI {

/**
 * @enum    PlotTab
 * @brief   The tabs of the Output window, one per analysis, the spectrum of the transient and the measurements the
 *          user picked.
 */
enum class PlotTab {
    OPERATING_POINT,
    TRANSIENT,
    SPECTRUM,
    AC_SWEEP,
    DC_SWEEP,
    NOISE,
    TRANSFER_FUNCTION,
    SENSITIVITY,
    POLE_ZERO,
    S_PARAMETERS,
    TRUTH_TABLE,
    HARMONIC_BALANCE,
    LOOP_STABILITY,
    MEASUREMENTS,
    MONTE_CARLO
};

/// Every tab, in the order of the tab bar.
inline constexpr std::array<PlotTab, 15> PLOT_TABS = {PlotTab::OPERATING_POINT,
                                                      PlotTab::TRANSIENT,
                                                      PlotTab::SPECTRUM,
                                                      PlotTab::AC_SWEEP,
                                                      PlotTab::DC_SWEEP,
                                                      PlotTab::NOISE,
                                                      PlotTab::TRANSFER_FUNCTION,
                                                      PlotTab::SENSITIVITY,
                                                      PlotTab::POLE_ZERO,
                                                      PlotTab::S_PARAMETERS,
                                                      PlotTab::TRUTH_TABLE,
                                                      PlotTab::HARMONIC_BALANCE,
                                                      PlotTab::LOOP_STABILITY,
                                                      PlotTab::MEASUREMENTS,
                                                      PlotTab::MONTE_CARLO};

/// Whether each tab has a result to show, indexed by the tab.
using TabResults = std::array<bool, PLOT_TABS.size()>;

/**
 * @struct  TabListing
 * @brief   The tabs the bar shows, and the others, which a menu beside them offers.
 */
struct TabListing {
    std::vector<PlotTab> Shown;
    std::vector<PlotTab> Others;
};

// Tabs
std::size_t ToIndex(PlotTab tab);
const char *GetTabLabel(PlotTab tab);
const char *GetTabTitle(PlotTab tab);
const char *GetTabFileSuffix(PlotTab tab);
bool IsTableTab(PlotTab tab);
TabListing ListTabs(const TabResults &has_result, std::optional<PlotTab> kept);

// Analyses
std::optional<Analysis> GetTabAnalysis(PlotTab tab);
PlotTab GetAnalysisTab(Analysis analysis);

} // namespace GUI

#endif // IMCSIM_PLOT_TAB_H
