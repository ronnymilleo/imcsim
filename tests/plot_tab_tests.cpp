/**
 * @file    plot_tab_tests.cpp
 * @brief   Tests for which tabs the Output window shows.
 */

#include "windows/output_tabs/plot_tab.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <iterator>
#include <string_view>
#include <vector>

TEST_CASE("Only the tabs with a result are shown, the others wait in the menu", "[plot_tab]") {
    GUI::TabResults has_result{};
    has_result[GUI::ToIndex(GUI::PlotTab::TRANSIENT)] = true;
    has_result[GUI::ToIndex(GUI::PlotTab::SPECTRUM)] = true;
    const GUI::TabListing listing = GUI::ListTabs(has_result, std::nullopt);
    CHECK(listing.Shown == std::vector{GUI::PlotTab::TRANSIENT, GUI::PlotTab::SPECTRUM});
    CHECK(listing.Others.size() == GUI::PLOT_TABS.size() - 2);
}

TEST_CASE("The tab the user is on stays when an edit drops its result", "[plot_tab]") {
    GUI::TabResults has_result{};
    has_result[GUI::ToIndex(GUI::PlotTab::OPERATING_POINT)] = true;
    const GUI::TabListing listing = GUI::ListTabs(has_result, GUI::PlotTab::AC_SWEEP);
    // In the order of the bar, not the order they were kept
    CHECK(listing.Shown == std::vector{GUI::PlotTab::OPERATING_POINT, GUI::PlotTab::AC_SWEEP});
}

TEST_CASE("Without results or a kept tab the bar shows nothing", "[plot_tab]") {
    const GUI::TabListing listing = GUI::ListTabs(GUI::TabResults{}, std::nullopt);
    CHECK(listing.Shown.empty());
    CHECK(listing.Others.size() == GUI::PLOT_TABS.size());
}

TEST_CASE("Every tab has a label", "[plot_tab]") {
    for (const GUI::PlotTab tab : GUI::PLOT_TABS) {
        CHECK(std::string_view(GUI::GetTabLabel(tab)).size() > 0);
    }
}

TEST_CASE("Every analysis has a tab that reports it back", "[plot_tab]") {
    for (std::size_t index = 0; index < GUI::ANALYSIS_COUNT; ++index) {
        const auto analysis = static_cast<GUI::Analysis>(index);
        CHECK(GUI::GetTabAnalysis(GUI::GetAnalysisTab(analysis)) == analysis);
    }
}

TEST_CASE("The spectrum, measurements and Monte Carlo tabs report no analysis of their own", "[plot_tab]") {
    CHECK_FALSE(GUI::GetTabAnalysis(GUI::PlotTab::SPECTRUM).has_value());
    CHECK_FALSE(GUI::GetTabAnalysis(GUI::PlotTab::MEASUREMENTS).has_value());
    CHECK_FALSE(GUI::GetTabAnalysis(GUI::PlotTab::MONTE_CARLO).has_value());
}

TEST_CASE("The measurements tab sits before Monte Carlo and shows with a result like any other", "[plot_tab]") {
    const auto measurements = std::ranges::find(GUI::PLOT_TABS, GUI::PlotTab::MEASUREMENTS);
    REQUIRE(measurements != GUI::PLOT_TABS.end());
    CHECK(*std::next(measurements) == GUI::PlotTab::MONTE_CARLO);
    CHECK(std::string_view(GUI::GetTabLabel(GUI::PlotTab::MEASUREMENTS)) == "Measurements");
    CHECK(std::string_view(GUI::GetTabFileSuffix(GUI::PlotTab::MEASUREMENTS)) == "measurements");

    GUI::TabResults has_result{};
    has_result[GUI::ToIndex(GUI::PlotTab::TRANSIENT)] = true;
    has_result[GUI::ToIndex(GUI::PlotTab::MEASUREMENTS)] = true;
    has_result[GUI::ToIndex(GUI::PlotTab::MONTE_CARLO)] = true;
    CHECK(GUI::ListTabs(has_result, std::nullopt).Shown
          == std::vector{GUI::PlotTab::TRANSIENT, GUI::PlotTab::MEASUREMENTS, GUI::PlotTab::MONTE_CARLO});
}

TEST_CASE("Every tab sits in the bar at the index of its result", "[plot_tab]") {
    for (std::size_t index = 0; index < GUI::PLOT_TABS.size(); ++index) {
        CHECK(GUI::ToIndex(GUI::PLOT_TABS[index]) == index);
    }
}

TEST_CASE("Every tab has a title for the Export menu and a suffix for its files", "[plot_tab]") {
    for (const GUI::PlotTab tab : GUI::PLOT_TABS) {
        CHECK_FALSE(std::string_view(GUI::GetTabTitle(tab)).empty());
        CHECK(std::string_view(GUI::GetTabFileSuffix(tab)) != "plot");
    }
}

TEST_CASE("The table tabs copy and export their tables themselves, the plot tabs through Export", "[plot_tab]") {
    CHECK(GUI::IsTableTab(GUI::PlotTab::OPERATING_POINT));
    CHECK(GUI::IsTableTab(GUI::PlotTab::MEASUREMENTS));
    CHECK(GUI::IsTableTab(GUI::PlotTab::MONTE_CARLO));
    CHECK_FALSE(GUI::IsTableTab(GUI::PlotTab::TRANSIENT));
    CHECK_FALSE(GUI::IsTableTab(GUI::PlotTab::SENSITIVITY));
}
