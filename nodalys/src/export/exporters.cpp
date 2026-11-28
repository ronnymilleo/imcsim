/**
 * @file    exporters.cpp
 * @brief   Exports simulation results in Nutmeg SPICE rawfile, CSV, and JSON formats.
 */

#include "nodalys/exporters.h"

#include <complex>
#include <format>
#include <fstream>
#include <sstream>

namespace Nodalys {

namespace {

/// Touchstone writes a two-port as one line of its four parameters.
constexpr int PORTS_IN_ONE_LINE = 2;
/// Largest number of parameters, as real and imaginary pairs, on one line of a Touchstone file with more ports.
constexpr int PAIRS_PER_LINE = 4;

/**
 * @brief   Writes a parameter as the real and imaginary parts Touchstone expects, after a space.
 */
void WriteComplexPair(std::ostringstream &ss, const std::complex<double> value) {
    ss << std::format(" {:.10g} {:.10g}", value.real(), value.imag());
}

} // namespace

/**
 * @brief   Dispatches any SimulationResult variant to its SPICE Nutmeg RAW exporter (or CSV fallback for summary-only
 *          results).
 * @param[in] result  Simulation result variant to serialize.
 * @param[in] title   Header title written into the RAW file.
 * @return  Formatted SPICE RAW text.
 */
std::string ExportRaw(const SimulationResult &result, std::string_view title) {
    return std::visit(
        [&](const auto &res) -> std::string {
            using T = std::decay_t<decltype(res)>;
            if constexpr (std::is_same_v<T, OperatingPointResult> || std::is_same_v<T, TransientResult>
                          || std::is_same_v<T, DcSweepResult> || std::is_same_v<T, AcSweepResult>
                          || std::is_same_v<T, SParameterResult> || std::is_same_v<T, PoleZeroResult>
                          || std::is_same_v<T, SensitivityResult> || std::is_same_v<T, AcSensitivityResult>
                          || std::is_same_v<T, HarmonicBalanceResult> || std::is_same_v<T, LoopStabilityResult>) {
                return ExportRaw(res, title);
            } else {
                // SPICE raw files do not standardly represent .TF or .NOISE direct summaries without vectors
                return ExportCsv(res);
            }
        },
        result);
}

/**
 * @brief   Dispatches any SimulationResult variant to its CSV exporter.
 * @param[in] result  Simulation result variant to serialize.
 * @return  Formatted CSV text.
 */
std::string ExportCsv(const SimulationResult &result) {
    return std::visit([](const auto &res) { return ExportCsv(res); }, result);
}

/**
 * @brief   Dispatches any SimulationResult variant to its JSON exporter.
 * @param[in] result  Simulation result variant to serialize.
 * @return  Formatted JSON text.
 */
std::string ExportJson(const SimulationResult &result) {
    return std::visit([](const auto &res) { return ExportJson(res); }, result);
}

/**
 * @brief   Writes S-parameters as a Touchstone version 1 file, in real and imaginary parts.
 * @param[in] result  S-parameters to write.
 * @return  The text of the file, or an empty string when the result has no ports.
 */
std::string ExportTouchstone(const SParameterResult &result) {
    const int ports = result.GetPortCount();
    if (ports <= 0) {
        return "";
    }
    const double z0 = result.ReferenceOhms.empty() ? 50.0 : result.ReferenceOhms.front();
    std::ostringstream ss;
    ss << "! Nodalys S-Parameter Simulation\n";
    ss << "# HZ S RI R " << std::format("{:.8g}", z0) << "\n";

    for (std::size_t pt = 0; pt < result.Frequencies.size(); ++pt) {
        ss << std::format("{:.10g}", result.Frequencies[pt]);
        if (ports == PORTS_IN_ONE_LINE) {
            // S11, S21, S12, S22
            for (const int col : {1, 2}) {
                for (const int row : {1, 2}) {
                    WriteComplexPair(ss, result.Get(pt, row, col));
                }
            }
            ss << "\n";
        } else {
            for (int row = 1; row <= ports; ++row) {
                if (row > 1) {
                    ss << " ";
                }
                int pairs_in_line = 0;
                for (int col = 1; col <= ports; ++col) {
                    if (pairs_in_line == PAIRS_PER_LINE) {
                        ss << "\n ";
                        pairs_in_line = 0;
                    }
                    WriteComplexPair(ss, result.Get(pt, row, col));
                    ++pairs_in_line;
                }
                ss << "\n";
            }
        }
    }
    return ss.str();
}

/**
 * @brief   Writes string content verbatim to a file on disk.
 * @param[in] filepath  Destination filesystem path.
 * @param[in] content   Bytes to write.
 * @return  True if the file opened and wrote cleanly.
 */
bool SaveStringToFile(std::string_view filepath, std::string_view content) {
    std::ofstream file{std::string(filepath)};
    if (!file.is_open()) {
        return false;
    }
    file.write(content.data(), static_cast<std::streamsize>(content.size()));
    return file.good();
}

} // namespace Nodalys
