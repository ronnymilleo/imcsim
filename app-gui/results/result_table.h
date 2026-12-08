/**
 * @file    result_table.h
 * @brief   A table of a result as the Output window shows it, written as a Markdown or a CSV table.
 * @details Plain data and pure functions with no ImGui, so the tests run them; each result has its own function that
 *          fills a table, next to the rest of what the Output window shows of it.
 */

#ifndef IMCSIM_RESULT_TABLE_H
#define IMCSIM_RESULT_TABLE_H

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace GUI {

/**
 * @struct  ResultCell
 * @brief   One cell of a result table: the text the screen shows and, for a number, the number itself.
 */
struct ResultCell {
    std::string Text; ///< As the screen and the Markdown show it, such as "4.700kV" or "open".
    /// The number in SI units, unrounded, which the CSV writes in place of the text; none for a cell of text.
    std::optional<double> Value;

    /**
     * @brief   Checks whether two cells hold the same text and the same number.
     * @return  True when every field is equal.
     */
    bool operator==(const ResultCell &) const = default;
};

/**
 * @struct  ResultTable
 * @brief   The headers of the columns and the rows of cells under them.
 * @details A row with fewer cells than there are columns is written with the cells it lacks left empty.
 */
struct ResultTable {
    std::vector<std::string> Columns;
    std::vector<std::vector<ResultCell>> Rows;
};

// Cells
ResultCell MakeTextCell(std::string text);
ResultCell MakeMeasurementCell(double value, std::string_view unit);

// Writing
std::string FormatResultTableCsv(const ResultTable &table);
std::string FormatResultTableMarkdown(const ResultTable &table);

} // namespace GUI

#endif // IMCSIM_RESULT_TABLE_H
