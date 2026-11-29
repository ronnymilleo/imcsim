/**
 * @file    plot_tab.cpp
 * @brief   The tabs of the Output window and which of them the tab bar shows.
 */

#include "windows/output_tabs/plot_tab.h"

#include <algorithm>

namespace GUI {

namespace {

/// What a tab the table of traits does not list is named, on the bar and in the Export menu.
constexpr const char *UNKNOWN_TAB_NAME = "";
/// The suffix of an export from a tab the table of traits does not list.
constexpr const char *UNKNOWN_TAB_FILE_SUFFIX = "plot";

/**
 * @struct  TabTraits
 * @brief   How a tab is named, what its exports are called and which analysis it reports.
 */
struct TabTraits {
    PlotTab Tab;
    const char *Label;      ///< Name on the tab bar, such as "AC sweep".
    const char *Title;      ///< Name inside a sentence, such as in the Export menu: "AC sweep" or "noise".
    const char *FileSuffix; ///< Suffix of an export after the name of the schematic, such as "ac-sweep".
    /// The analysis whose last run the tab reports; none for a tab that reads the results of others.
    std::optional<Analysis> Reported;
    /// Whether the tab shows its result as tables, which it copies and exports itself, so Export has no figure of it.
    bool IsTable;
};

constexpr auto TAB_TRAITS = std::to_array<TabTraits>({
    {.Tab = PlotTab::OPERATING_POINT,
     .Label = "Operating point",
     .Title = "operating point",
     .FileSuffix = "operating-point",
     .Reported = Analysis::OPERATING_POINT,
     .IsTable = true},
    {.Tab = PlotTab::TRANSIENT,
     .Label = "Transient",
     .Title = "transient",
     .FileSuffix = "transient",
     .Reported = Analysis::TRANSIENT,
     .IsTable = false},
    {.Tab = PlotTab::SPECTRUM,
     .Label = "Spectrum",
     .Title = "spectrum",
     .FileSuffix = "spectrum",
     .Reported = std::nullopt,
     .IsTable = false},
    {.Tab = PlotTab::AC_SWEEP,
     .Label = "AC sweep",
     .Title = "AC sweep",
     .FileSuffix = "ac-sweep",
     .Reported = Analysis::AC_SWEEP,
     .IsTable = false},
    {.Tab = PlotTab::DC_SWEEP,
     .Label = "DC sweep",
     .Title = "DC sweep",
     .FileSuffix = "dc-sweep",
     .Reported = Analysis::DC_SWEEP,
     .IsTable = false},
    {.Tab = PlotTab::NOISE,
     .Label = "Noise",
     .Title = "noise",
     .FileSuffix = "noise",
     .Reported = Analysis::NOISE,
     .IsTable = false},
    {.Tab = PlotTab::TRANSFER_FUNCTION,
     .Label = "Transfer function",
     .Title = "transfer function",
     .FileSuffix = "transfer-function",
     .Reported = Analysis::TRANSFER_FUNCTION,
     .IsTable = true},
    // A DC sensitivity is a table and an AC one a plot, so the tab exports as the shown one does
    {.Tab = PlotTab::SENSITIVITY,
     .Label = "Sensitivity",
     .Title = "sensitivity",
     .FileSuffix = "sensitivity",
     .Reported = Analysis::SENSITIVITY,
     .IsTable = false},
    {.Tab = PlotTab::POLE_ZERO,
     .Label = "Poles and zeros",
     .Title = "poles and zeros",
     .FileSuffix = "poles-and-zeros",
     .Reported = Analysis::POLE_ZERO,
     .IsTable = true},
    {.Tab = PlotTab::S_PARAMETERS,
     .Label = "S-parameters",
     .Title = "S-parameters",
     .FileSuffix = "s-parameters",
     .Reported = Analysis::S_PARAMETERS,
     .IsTable = false},
    {.Tab = PlotTab::TRUTH_TABLE,
     .Label = "Truth table",
     .Title = "truth table",
     .FileSuffix = "truth-table",
     .Reported = Analysis::TRUTH_TABLE,
     .IsTable = true},
    {.Tab = PlotTab::HARMONIC_BALANCE,
     .Label = "Harmonic balance",
     .Title = "harmonic balance",
     .FileSuffix = "harmonic-balance",
     .Reported = Analysis::HARMONIC_BALANCE,
     .IsTable = false},
    {.Tab = PlotTab::LOOP_STABILITY,
     .Label = "Loop stability",
     .Title = "loop stability",
     .FileSuffix = "loop-stability",
     .Reported = Analysis::LOOP_STABILITY,
     .IsTable = false},
    {.Tab = PlotTab::MEASUREMENTS,
     .Label = "Measurements",
     .Title = "measurements",
     .FileSuffix = "measurements",
     .Reported = std::nullopt,
     .IsTable = true},
    // Monte Carlo is a run mode of the analysis it repeats; its histogram goes with the table of runs it exports
    {.Tab = PlotTab::MONTE_CARLO,
     .Label = "Monte Carlo",
     .Title = "Monte Carlo",
     .FileSuffix = "monte-carlo",
     .Reported = std::nullopt,
     .IsTable = true},
});

/**
 * @brief   Finds how a tab is named and what it reports.
 * @return  Its entry in TAB_TRAITS, or null when the table does not list it.
 */
const TabTraits *FindTabTraits(const PlotTab tab) {
    const auto traits = std::ranges::find(TAB_TRAITS, tab, &TabTraits::Tab);
    return traits != TAB_TRAITS.end() ? &*traits : nullptr;
}

} // namespace

/**
 * @brief   The position of a tab in PLOT_TABS and in a TabResults.
 * @param[in] tab  The tab.
 * @return  Its index, from 0.
 */
std::size_t ToIndex(const PlotTab tab) {
    return static_cast<std::size_t>(tab);
}

/**
 * @brief   The name of a tab on the tab bar.
 * @param[in] tab  The tab.
 * @return  Its name, such as "AC sweep".
 */
const char *GetTabLabel(const PlotTab tab) {
    const TabTraits *traits = FindTabTraits(tab);
    return traits != nullptr ? traits->Label : UNKNOWN_TAB_NAME;
}

/**
 * @brief   The name of a tab inside a sentence, as the Export menu writes it.
 * @param[in] tab  The tab.
 * @return  Its name, such as "AC sweep" or "noise".
 */
const char *GetTabTitle(const PlotTab tab) {
    const TabTraits *traits = FindTabTraits(tab);
    return traits != nullptr ? traits->Title : UNKNOWN_TAB_NAME;
}

/**
 * @brief   The suffix the file of an export from a tab takes after the name of the schematic.
 * @param[in] tab  The tab.
 * @return  Such as "ac-sweep", or "plot" for a tab it does not know.
 */
const char *GetTabFileSuffix(const PlotTab tab) {
    const TabTraits *traits = FindTabTraits(tab);
    return traits != nullptr ? traits->FileSuffix : UNKNOWN_TAB_FILE_SUFFIX;
}

/**
 * @brief   Tells whether a tab shows its result as tables, which it copies and exports itself.
 * @param[in] tab  The tab.
 * @return  True for the tabs the Export button has no figure of, such as the operating point and the measurements.
 */
bool IsTableTab(const PlotTab tab) {
    const TabTraits *traits = FindTabTraits(tab);
    return traits != nullptr && traits->IsTable;
}

/**
 * @brief   Picks the tabs the bar shows: those with a result, so twelve labels never crowd and clip each other, and the
 *          one the user is on, so an edit that drops its result does not pull it away before the run that follows.
 * @param[in] has_result  Whether each tab has a result.
 * @param[in] kept        The tab the user is on, shown with or without a result, or none.
 * @return  The shown tabs and the others, each in the order of PLOT_TABS.
 */
TabListing ListTabs(const TabResults &has_result, const std::optional<PlotTab> kept) {
    TabListing listing;
    for (const PlotTab tab : PLOT_TABS) {
        if (has_result[ToIndex(tab)] || tab == kept) {
            listing.Shown.push_back(tab);
        } else {
            listing.Others.push_back(tab);
        }
    }
    return listing;
}

/**
 * @brief   The analysis whose last run a tab reports.
 * @param[in] tab  The tab.
 * @return  The analysis, or none for the spectrum, which transforms the transient, for the measurements, which read
 *          several, and for Monte Carlo, a run mode of the analysis it repeats.
 */
std::optional<Analysis> GetTabAnalysis(const PlotTab tab) {
    const TabTraits *traits = FindTabTraits(tab);
    return traits != nullptr ? traits->Reported : std::nullopt;
}

/**
 * @brief   The tab that shows the result of an analysis, or why its last run failed.
 * @param[in] analysis  The analysis.
 * @return  Its tab, or the operating point for an analysis no tab reports.
 */
PlotTab GetAnalysisTab(const Analysis analysis) {
    const auto traits = std::ranges::find(TAB_TRAITS, std::optional(analysis), &TabTraits::Reported);
    return traits != TAB_TRAITS.end() ? traits->Tab : PlotTab::OPERATING_POINT;
}

} // namespace GUI
