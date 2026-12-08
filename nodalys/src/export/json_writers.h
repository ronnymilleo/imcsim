/**
 * @file    json_writers.h
 * @brief   Low-level JSON scalar, string, array, and node/trace series formatting helpers for result exporters.
 */

#ifndef NODALYS_EXPORT_JSON_WRITERS_H
#define NODALYS_EXPORT_JSON_WRITERS_H

#include "nodalys/results.h"
#include <complex>
#include <cstddef>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace Nodalys {

void BeginJsonDocument(std::ostringstream &ss, std::string_view analysis);
void WriteJsonQuoted(std::ostringstream &ss, std::string_view text);
void WriteJsonDoubleArray(std::ostringstream &ss, const std::vector<double> &arr);
void WriteJsonStringArray(std::ostringstream &ss, const std::vector<std::string> &values);
void WriteJsonOptionalArray(std::ostringstream &ss, const std::vector<std::optional<double>> &values);
void WriteJsonComplexPart(std::ostringstream &ss, const std::vector<std::complex<double>> &values, bool is_real);
void WriteJsonTraceSeries(std::ostringstream &ss, const std::vector<ComponentTrace> &traces);
void WriteJsonPhasorArray(std::ostringstream &ss, const std::vector<std::complex<double>> &phasors);
void WriteJsonPhasorSeries(std::ostringstream &ss, const std::vector<ComponentPhasors> &currents);

/**
 * @brief   Writes the members of a JSON object holding one series per non-ground node, one line per node.
 * @param[in,out] ss           Destination output stream.
 * @param[in]     indent       Leading whitespace before each node key.
 * @param[in]     nodes        Node-indexed series (index 0 is ground and omitted).
 * @param[in]     write_array  Formatter invoked as `write_array(ss, nodes[node])`.
 */
template <typename Series, typename WriteArray>
void WriteJsonNodeSeries(std::ostringstream &ss,
                         const std::string_view indent,
                         const Series &nodes,
                         const WriteArray &write_array) {
    for (std::size_t node = 1; node < nodes.size(); ++node) {
        if (node > 1) {
            ss << ",\n";
        }
        ss << indent << "\"" << node << "\": ";
        write_array(ss, nodes[node]);
    }
}

} // namespace Nodalys

#endif // NODALYS_EXPORT_JSON_WRITERS_H
