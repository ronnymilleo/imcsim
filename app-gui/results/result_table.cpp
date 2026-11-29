/**
 * @file    result_table.cpp
 * @brief   A table of a result as the Output window shows it, written as a Markdown or a CSV table.
 */

#include "results/result_table.h"

#include "base/csv_fields.h"
#include "spice/spice_value.h"
#include <cmath>
#include <cstddef>
#include <format>
#include <utility>

namespace GUI {

namespace {

/// What a row reads past its last cell.
const ResultCell EMPTY_CELL;

/// What the separator line under the headers of a Markdown table holds for each column.
constexpr std::string_view MARKDOWN_SEPARATOR = "---";

const ResultCell &GetCell(const std::vector<ResultCell> &row, const std::size_t column) {
    return column < row.size() ? row[column] : EMPTY_CELL;
}

/**
 * @brief   The number of a cell that has one, so a spreadsheet reads it unrounded and without its unit; the text of
 *          the others, and of a number that is not finite, which a CSV number cannot hold.
 */
std::string FormatCsvCell(const ResultCell &cell) {
    if (cell.Value && std::isfinite(*cell.Value)) {
        return FormatCsvNumber(*cell.Value);
    }
    return QuoteCsvField(cell.Text);
}

std::string JoinCsvLine(const std::vector<std::string> &fields) {
    std::string line;
    for (std::size_t index = 0; index < fields.size(); ++index) {
        line += index == 0 ? fields[index] : "," + fields[index];
    }
    return line + "\n";
}

/**
 * @brief   Escapes the pipes of a cell, which would otherwise split it in two.
 */
std::string EscapeMarkdownCell(const std::string_view text) {
    std::string escaped;
    for (const char character : text) {
        if (character == '|') {
            escaped += '\\';
        }
        escaped += character;
    }
    return escaped;
}

std::string JoinMarkdownLine(const std::vector<std::string> &cells) {
    std::string line = "|";
    for (const std::string &cell : cells) {
        line += std::format(" {} |", cell);
    }
    return line + "\n";
}

} // namespace

/**
 * @brief   Makes a cell of text, which every format writes as it is.
 * @param[in] text  Text of the cell, such as a name or "open".
 * @return  The cell, with no number.
 */
ResultCell MakeTextCell(std::string text) {
    return {.Text = std::move(text), .Value = std::nullopt};
}

/**
 * @brief   Makes a cell of a measured value, which the screen shows rounded with a scale suffix and its unit.
 * @param[in] value  Value in SI units.
 * @param[in] unit   Unit the text ends with, such as "V"; empty when another column gives it.
 * @return  The cell, with a text such as "4.700kV" and the value unrounded.
 */
ResultCell MakeMeasurementCell(const double value, const std::string_view unit) {
    return {.Text = std::format("{}{}", Core::FormatMeasurement(value), unit), .Value = value};
}

/**
 * @brief   Writes a table as CSV, for a spreadsheet.
 * @param[in] table  Table to write.
 * @return  A line of headers, then a line per row; a cell with a number holds it unrounded and without unit, any
 *          other cell its text, quoted when it holds a comma, a quote or a line break.
 */
std::string FormatResultTableCsv(const ResultTable &table) {
    std::vector<std::string> headers;
    for (const std::string &column : table.Columns) {
        headers.push_back(QuoteCsvField(column));
    }
    std::string text = JoinCsvLine(headers);
    for (const std::vector<ResultCell> &row : table.Rows) {
        std::vector<std::string> fields;
        for (std::size_t column = 0; column < table.Columns.size(); ++column) {
            fields.push_back(FormatCsvCell(GetCell(row, column)));
        }
        text += JoinCsvLine(fields);
    }
    return text;
}

/**
 * @brief   Writes a table as Markdown, to paste into notes or documents.
 * @param[in] table  Table to write.
 * @return  A line of headers, a separator line, then a line per row with the texts the screen shows, each cell
 *          between pipes with a space on either side.
 */
std::string FormatResultTableMarkdown(const ResultTable &table) {
    std::vector<std::string> headers;
    for (const std::string &column : table.Columns) {
        headers.push_back(EscapeMarkdownCell(column));
    }
    std::string text = JoinMarkdownLine(headers);
    text += JoinMarkdownLine(std::vector<std::string>(table.Columns.size(), std::string(MARKDOWN_SEPARATOR)));
    for (const std::vector<ResultCell> &row : table.Rows) {
        std::vector<std::string> cells;
        for (std::size_t column = 0; column < table.Columns.size(); ++column) {
            cells.push_back(EscapeMarkdownCell(GetCell(row, column).Text));
        }
        text += JoinMarkdownLine(cells);
    }
    return text;
}

} // namespace GUI
