/**
 * @file    touchstone_export.cpp
 * @brief   Writes an S-parameter result as a Touchstone version 1 file, the .sNp text that network analyzers and RF
 *          tools read.
 */

#include "simulation/touchstone_export.h"

#include "spice/spice_value.h"
#include <array>
#include <complex>
#include <cstddef>
#include <format>

namespace Core {

namespace {

/// Significant digits of every number, enough that the file reads back the sweep to the precision of the solver.
constexpr int NUMBER_DIGITS = 10;
/// A line of the data holds at most this many pairs of numbers, as the format asks.
constexpr int MAX_PAIRS_PER_LINE = 4;
/// Ports of a matrix written in a single line per frequency, in the order S11 S21 S12 S22.
constexpr int PORTS_IN_ONE_LINE = 2;

/**
 * @brief   The two numbers a value is written as, such as the real and imaginary parts.
 */
std::string FormatPair(const std::complex<double> value, const TouchstoneFormat format) {
    const std::array<double, 2> pair = ToTouchstonePair(value, format);
    return std::format("{:.{}g} {:.{}g}", pair[0], NUMBER_DIGITS, pair[1], NUMBER_DIGITS);
}

/**
 * @brief   A two-port is a single line per frequency; the others are one row of the matrix at a time, split in lines
 *          of four values. GetTouchstoneEntry() gives the entry of each position in both cases.
 */
std::string FormatPoint(const SParameters &result,
                        const std::size_t frequency,
                        const double hertz_per_unit,
                        const TouchstoneFormat format) {
    const int ports = result.GetPortCount();
    std::string text = std::format("{:.{}g}", result.Frequencies[frequency] / hertz_per_unit, NUMBER_DIGITS);
    int pairs_in_line = 0;
    for (int position = 0; position < ports * ports; ++position) {
        const TouchstoneEntry entry = GetTouchstoneEntry(ports, position);
        // Every row after the first of a larger matrix starts an indented line, and so does a fifth pair in a row
        if (ports != PORTS_IN_ONE_LINE && position > 0 && (entry.Column == 1 || pairs_in_line == MAX_PAIRS_PER_LINE)) {
            text += "\n ";
            pairs_in_line = 0;
        }
        text += " " + FormatPair(result.Get(frequency, entry.Row, entry.Column), format);
        ++pairs_in_line;
    }
    return text + "\n";
}

} // namespace

/**
 * @brief   Writes an S-parameter result as a Touchstone version 1 file.
 * @param[in] result   S matrix of the sweep.
 * @param[in] options  Frequency unit and number format.
 * @return  The text of the file, or why it cannot be written: nothing to write, or ports with different reference
 *          impedances, which version 1 cannot hold.
 * @details A comment line names the program, the option line is "# GHz S MA R 50" in the default options, and each
 *          frequency follows with its matrix. A two-port lists S11 S21 S12 S22; larger matrices list row by row, at
 *          most four values to a line, and the continuation lines are indented.
 */
std::expected<std::string, std::string> FormatTouchstone(const SParameters &result, const TouchstoneOptions &options) {
    if (result.Frequencies.empty() || result.GetPortCount() < 1) {
        return std::unexpected("There is nothing to export");
    }
    const double reference = result.ReferenceOhms.front();
    for (std::size_t port = 1; port < result.ReferenceOhms.size(); ++port) {
        if (result.ReferenceOhms[port] != reference) {
            return std::unexpected(std::format(
                "A Touchstone file holds one reference impedance, and port 1 has {} ohm while port {} has {} ohm; "
                "give the ports the same Z0 to export",
                FormatValue(reference),
                port + 1,
                FormatValue(result.ReferenceOhms[port])));
        }
    }
    const double hertz_per_unit = GetTouchstoneHertzPerUnit(options.Unit);
    std::string text = std::format("! S-parameters from imcsim, {} {}\n",
                                   result.GetPortCount(),
                                   result.GetPortCount() == 1 ? "port" : "ports");
    if (result.GetPortCount() == PORTS_IN_ONE_LINE) {
        text += "! Frequency S11 S21 S12 S22\n";
    }
    text += std::format("# {} S {} R {}\n",
                        GetTouchstoneUnitName(options.Unit),
                        GetTouchstoneFormatName(options.Format),
                        reference);
    for (std::size_t frequency = 0; frequency < result.Frequencies.size(); ++frequency) {
        text += FormatPoint(result, frequency, hertz_per_unit, options.Format);
    }
    return text;
}

} // namespace Core
