/**
 * @file    json_writers.cpp
 * @brief   Low-level JSON scalar, string, array, and node/trace series formatting helpers for result exporters.
 */

#include "export/json_writers.h"

#include <cmath>
#include <format>
#include <numbers>

namespace Nodalys {

/**
 * @brief   Opens a JSON result document with the top-level `"analysis"` discriminator.
 * @param[in,out] ss        Destination output stream.
 * @param[in]     analysis  Analysis identifier string.
 */
void BeginJsonDocument(std::ostringstream &ss, const std::string_view analysis) {
    ss << "{\n  \"analysis\": \"" << analysis << "\",\n";
}

/**
 * @brief   Writes `text` as an escaped JSON string literal.
 * @param[in,out] ss    Destination output stream.
 * @param[in]     text  Raw text to quote and escape.
 */
void WriteJsonQuoted(std::ostringstream &ss, const std::string_view text) {
    ss << '"';
    for (const char ch : text) {
        if (ch == '"' || ch == '\\') {
            ss << '\\';
        }
        ss << ch;
    }
    ss << '"';
}

/**
 * @brief   Writes a vector of real numbers as a JSON array.
 * @param[in,out] ss   Destination output stream.
 * @param[in]     arr  Values to format.
 */
void WriteJsonDoubleArray(std::ostringstream &ss, const std::vector<double> &arr) {
    ss << "[";
    for (std::size_t i = 0; i < arr.size(); ++i) {
        ss << (i > 0 ? ", " : "") << std::format("{:.8g}", arr[i]);
    }
    ss << "]";
}

/**
 * @brief   Writes a vector of strings as a JSON array.
 * @param[in,out] ss      Destination output stream.
 * @param[in]     values  Strings to quote and format.
 */
void WriteJsonStringArray(std::ostringstream &ss, const std::vector<std::string> &values) {
    ss << "[";
    for (std::size_t i = 0; i < values.size(); ++i) {
        ss << (i > 0 ? ", " : "");
        WriteJsonQuoted(ss, values[i]);
    }
    ss << "]";
}

/**
 * @brief   Writes optional numbers as a JSON array using `null` for missing entries.
 * @param[in,out] ss      Destination output stream.
 * @param[in]     values  Optional numbers to format.
 */
void WriteJsonOptionalArray(std::ostringstream &ss, const std::vector<std::optional<double>> &values) {
    ss << "[";
    for (std::size_t i = 0; i < values.size(); ++i) {
        ss << (i > 0 ? ", " : "");
        if (const std::optional<double> &value = values[i]; value.has_value()) {
            ss << std::format("{:.8g}", *value);
        } else {
            ss << "null";
        }
    }
    ss << "]";
}

/**
 * @brief   Writes either the real or imaginary components of `values` as a JSON array.
 * @param[in,out] ss       Destination output stream.
 * @param[in]     values   Complex samples.
 * @param[in]     is_real  True to write real parts, false to write imaginary parts.
 */
void WriteJsonComplexPart(std::ostringstream &ss, const std::vector<std::complex<double>> &values, const bool is_real) {
    ss << "[";
    for (std::size_t i = 0; i < values.size(); ++i) {
        ss << (i > 0 ? ", " : "") << std::format("{:.8g}", is_real ? values[i].real() : values[i].imag());
    }
    ss << "]";
}

/**
 * @brief   Writes named real component traces as JSON object members.
 * @param[in,out] ss      Destination output stream.
 * @param[in]     traces  Named real traces.
 */
void WriteJsonTraceSeries(std::ostringstream &ss, const std::vector<ComponentTrace> &traces) {
    for (std::size_t c = 0; c < traces.size(); ++c) {
        ss << (c > 0 ? ",\n    " : "    ");
        WriteJsonQuoted(ss, traces[c].Name);
        ss << ": ";
        WriteJsonDoubleArray(ss, traces[c].Values);
    }
}

/**
 * @brief   Writes complex harmonic phasors as a JSON array with real, imaginary, magnitude, and phase fields.
 * @param[in,out] ss       Destination output stream.
 * @param[in]     phasors  Complex harmonic phasors.
 */
void WriteJsonPhasorArray(std::ostringstream &ss, const std::vector<std::complex<double>> &phasors) {
    constexpr double RAD_TO_DEG = 180.0 / std::numbers::pi;
    ss << "[";
    for (std::size_t k = 0; k < phasors.size(); ++k) {
        const std::complex<double> &p = phasors[k];
        const double mag = std::abs(p);
        const double phase_deg = std::arg(p) * RAD_TO_DEG;
        ss << (k > 0 ? ", " : "") << "{\"re\": " << std::format("{:.8g}", p.real())
           << ", \"im\": " << std::format("{:.8g}", p.imag()) << ", \"mag\": " << std::format("{:.8g}", mag)
           << ", \"phase_deg\": " << std::format("{:.8g}", phase_deg) << "}";
    }
    ss << "]";
}

/**
 * @brief   Writes named complex component harmonic phasor series as JSON object members.
 * @param[in,out] ss        Destination output stream.
 * @param[in]     currents  Named complex phasor series.
 */
void WriteJsonPhasorSeries(std::ostringstream &ss, const std::vector<ComponentPhasors> &currents) {
    for (std::size_t c = 0; c < currents.size(); ++c) {
        ss << (c > 0 ? ",\n    " : "    ");
        WriteJsonQuoted(ss, currents[c].Name);
        ss << ": ";
        WriteJsonPhasorArray(ss, currents[c].Phasors);
    }
}

} // namespace Nodalys
