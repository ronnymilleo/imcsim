/**
 * @file    test_printers.h
 * @brief   Teaches Catch2 how to print editor and simulation types, so failed checks show the values instead of "{?}".
 */

#ifndef IMCSIM_TEST_PRINTERS_H
#define IMCSIM_TEST_PRINTERS_H

#include "analysis/run_report.h"
#include "base/helpers.h"
#include "results/result_table.h"
#include "simulation/live_change.h"
#include "simulation/simulation_results.h"
#include "ui_elements/ui_wire.h"
#include "windows/output_tabs/plot_tab.h"
#include <catch2/catch_tostring.hpp>
#include <format>
#include <string>

/**
 * @struct  Catch::StringMaker<GUI::GridPoint>
 * @brief   Formats a schematic grid point for Catch2 failure messages.
 */
template <>
struct Catch::StringMaker<GUI::GridPoint> {
    /**
     * @brief   Formats a grid point as `(X, Y)`.
     * @param[in] point  Grid point to format.
     * @return  Coordinate text.
     */
    static std::string convert(const GUI::GridPoint &point) { return std::format("({}, {})", point.X, point.Y); }
};

/**
 * @struct  Catch::StringMaker<GUI::UIWire>
 * @brief   Formats a schematic wire segment for Catch2 failure messages.
 */
template <>
struct Catch::StringMaker<GUI::UIWire> {
    /**
     * @brief   Formats a wire segment by its start and end grid points.
     * @param[in] wire  Wire segment to format.
     * @return  Endpoint range text.
     */
    static std::string convert(const GUI::UIWire &wire) {
        return std::format("{}{}, {})-({}, {})",
                           wire.IsBus() ? "bus (" : "(",
                           wire.GetStart().X,
                           wire.GetStart().Y,
                           wire.GetEnd().X,
                           wire.GetEnd().Y);
    }
};

/**
 * @struct  Catch::StringMaker<Core::LiveChange>
 * @brief   Formats a live simulation parameter change for Catch2 failure messages.
 */
template <>
struct Catch::StringMaker<Core::LiveChange> {
    /**
     * @brief   Formats a live change with its element name, quantity, and value.
     * @param[in] change  Live change to format.
     * @return  Description text.
     */
    static std::string convert(const Core::LiveChange &change) {
        return std::format("{} {} = {}",
                           change.Element,
                           change.Quantity == Core::LiveQuantity::RESISTANCE ? "resistance" : "dc",
                           change.Value);
    }
};

/**
 * @struct  Catch::StringMaker<GUI::ResultCell>
 * @brief   Formats a cell of a result table for Catch2 failure messages.
 */
template <>
struct Catch::StringMaker<GUI::ResultCell> {
    /**
     * @brief   Formats a cell by its text and, when it has one, its number.
     * @param[in] cell  Cell to format.
     * @return  Such as `"4.700V" (4.7)`, or `"open"` for a cell of text.
     */
    static std::string convert(const GUI::ResultCell &cell) {
        return cell.Value ? std::format("\"{}\" ({})", cell.Text, *cell.Value) : std::format("\"{}\"", cell.Text);
    }
};

/**
 * @struct  Catch::StringMaker<GUI::PlotTab>
 * @brief   Formats a tab of the Output window for Catch2 failure messages.
 */
template <>
struct Catch::StringMaker<GUI::PlotTab> {
    /**
     * @brief   Formats a tab by its title.
     * @param[in] tab  Tab to format.
     * @return  The title of the tab, such as "AC Sweep".
     */
    static std::string convert(const GUI::PlotTab tab) { return GUI::GetTabTitle(tab); }
};

/**
 * @struct  Catch::StringMaker<GUI::RunOutcome>
 * @brief   Formats how a run went for Catch2 failure messages.
 */
template <>
struct Catch::StringMaker<GUI::RunOutcome> {
    /**
     * @brief   Formats an outcome by its name.
     * @param[in] outcome  Outcome to format.
     * @return  The name of the outcome, such as "failed".
     */
    static std::string convert(const GUI::RunOutcome outcome) {
        switch (outcome) {
        case GUI::RunOutcome::NONE:
            return "none";
        case GUI::RunOutcome::SUCCEEDED:
            return "succeeded";
        case GUI::RunOutcome::SUCCEEDED_WITH_WARNINGS:
            return "succeeded with warnings";
        case GUI::RunOutcome::STOPPED:
            return "stopped";
        case GUI::RunOutcome::FAILED:
            return "failed";
        default:
            return std::format("outcome {}", static_cast<int>(outcome));
        }
    }
};

/**
 * @struct  Catch::StringMaker<Core::MixingProduct>
 * @brief   Formats a two-tone mixing product for Catch2 failure messages.
 */
template <>
struct Catch::StringMaker<Core::MixingProduct> {
    /**
     * @brief   Formats a mixing product as `(m1, m2)`.
     * @param[in] product  Mixing product to format.
     * @return  Formatted tone multipliers.
     */
    static std::string convert(const Core::MixingProduct &product) {
        return std::format("({}, {})", product.Tone1Order, product.Tone2Order);
    }
};

#endif // IMCSIM_TEST_PRINTERS_H
