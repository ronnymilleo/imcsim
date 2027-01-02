/**
 * @file    json_exporter.cpp
 * @brief   Exports simulation results in JSON structured format.
 */

#include "nodalys/exporters.h"

#include "export/json_writers.h"
#include <algorithm>
#include <complex>
#include <format>
#include <numbers>
#include <optional>
#include <sstream>

namespace Nodalys {

namespace {

/**
 * @brief   Writes the matrices of ports of every frequency as an array, with null where the circuit has no finite one.
 */
void WritePortMatrices(std::ostringstream &ss, const std::vector<std::optional<PortMatrix>> &matrices) {
    ss << "[\n";
    for (std::size_t pt = 0; pt < matrices.size(); ++pt) {
        ss << "    ";
        const std::optional<PortMatrix> &matrix = matrices[pt];
        if (matrix) {
            ss << "[";
            for (std::size_t index = 0; index < matrix->size(); ++index) {
                const std::complex<double> value = (*matrix)[index];
                ss << (index > 0 ? ", " : "") << "{\"re\": " << std::format("{:.8g}", value.real())
                   << ", \"im\": " << std::format("{:.8g}", value.imag()) << "}";
            }
            ss << "]";
        } else {
            ss << "null";
        }
        ss << (pt + 1 < matrices.size() ? ",\n" : "\n");
    }
    ss << "  ]";
}

/**
 * @brief   Writes the two-port noise parameters at every frequency as an array, with null where absent.
 */
void WriteTwoPortNoiseList(std::ostringstream &ss, const std::vector<std::optional<TwoPortNoise>> &noise_parameters) {
    ss << "[\n";
    for (std::size_t pt = 0; pt < noise_parameters.size(); ++pt) {
        ss << "    ";
        if (const std::optional<TwoPortNoise> &noise = noise_parameters[pt]) {
            ss << std::format("{{\"nf_db\": {:.8g}, \"fmin_db\": {:.8g}, \"rn_ohms\": {:.8g}, "
                              "\"gamma_opt\": {{\"re\": {:.8g}, \"im\": {:.8g}}}}}",
                              noise->NoiseFigureDecibels,
                              noise->MinimumNoiseFigureDecibels,
                              noise->NoiseResistanceOhms,
                              noise->OptimumReflection.real(),
                              noise->OptimumReflection.imag());
        } else {
            ss << "null";
        }
        ss << (pt + 1 < noise_parameters.size() ? ",\n" : "\n");
    }
    ss << "  ]";
}

void WriteScatteringValues(std::ostringstream &ss, const SParameterResult &result) {
    const int ports = result.GetPortCount();
    ss << "[\n";
    for (std::size_t pt = 0; pt < result.Frequencies.size(); ++pt) {
        ss << "    [";
        for (int i = 1; i <= ports; ++i) {
            for (int j = 1; j <= ports; ++j) {
                const auto s = result.Get(pt, i, j);
                if (i > 1 || j > 1) {
                    ss << ", ";
                }
                ss << "{\"re\": " << std::format("{:.8g}", s.real()) << ", \"im\": " << std::format("{:.8g}", s.imag())
                   << "}";
            }
        }
        ss << (pt + 1 < result.Frequencies.size() ? "],\n" : "]\n");
    }
    ss << "  ]";
}

/**
 * @brief   Writes the roots of a polynomial, poles or zeros, as an array with the frequency of each in hertz.
 */
void WriteRootList(std::ostringstream &ss, const std::vector<std::complex<double>> &roots) {
    constexpr double TWO_PI = 2.0 * std::numbers::pi;
    ss << "[";
    for (std::size_t i = 0; i < roots.size(); ++i) {
        const double f_hz = std::abs(roots[i]) / TWO_PI;
        ss << (i > 0 ? ", " : "") << "{\"real\": " << std::format("{:.8g}", roots[i].real())
           << ", \"imag\": " << std::format("{:.8g}", roots[i].imag())
           << ", \"frequency_hz\": " << std::format("{:.8g}", f_hz) << "}";
    }
    ss << "]";
}

const char *DescribeParameter(const SensitivityParameter parameter) {
    switch (parameter) {
    case SensitivityParameter::RESISTANCE:
        return "resistance";
    case SensitivityParameter::CAPACITANCE:
        return "capacitance";
    case SensitivityParameter::INDUCTANCE:
        return "inductance";
    case SensitivityParameter::VOLTAGE:
        return "voltage";
    case SensitivityParameter::CURRENT:
        return "current";
    case SensitivityParameter::GAIN:
        return "gain";
    default:
        return "unknown";
    }
}

void WriteHarmonicBalanceThd(std::ostringstream &ss, const HarmonicBalanceResult &result) {
    bool first_thd = true;
    for (std::size_t node = 1; node < result.NodePhasors.size(); ++node) {
        ss << (first_thd ? "" : ",\n") << "    \"v(" << node
           << ")\": " << std::format("{:.6g}", ComputeThd(result.NodePhasors[node]) * 100.0);
        first_thd = false;
    }
    for (const auto &cur : result.CurrentPhasors) {
        ss << (first_thd ? "" : ",\n") << "    \"i(" << cur.Name
           << ")\": " << std::format("{:.6g}", ComputeThd(cur.Phasors) * 100.0);
        first_thd = false;
    }
}

} // namespace

/**
 * @brief   Serializes a DC operating point (.op) result to JSON text.
 * @param[in] result  Simulation result to export.
 * @return  Formatted JSON string.
 */
std::string ExportJson(const OperatingPointResult &result) {
    std::ostringstream ss;
    BeginJsonDocument(ss, "operating_point");
    ss << "  \"node_voltages\": {";
    bool first = true;
    for (std::size_t node = 1; node < result.NodeVoltages.size(); ++node) {
        if (!first) {
            ss << ", ";
        }
        first = false;
        ss << "\"" << node << "\": " << std::format("{:.8g}", result.NodeVoltages[node]);
    }
    ss << "},\n  \"currents\": {";
    first = true;
    for (const auto &cur : result.Currents) {
        if (!first) {
            ss << ", ";
        }
        first = false;
        ss << "\"" << cur.Name << "\": " << std::format("{:.8g}", cur.Current);
    }
    ss << "}\n}\n";
    return ss.str();
}

/**
 * @brief   Serializes a time-domain transient (.tran) result to JSON text.
 * @param[in] result  Simulation result to export.
 * @return  Formatted JSON string.
 */
std::string ExportJson(const TransientResult &result) {
    std::ostringstream ss;
    BeginJsonDocument(ss, "transient");
    ss << "  \"points\": " << result.Times.size() << ",\n";
    ss << "  \"times\": ";
    WriteJsonDoubleArray(ss, result.Times);
    ss << ",\n  \"node_voltages\": {\n";
    WriteJsonNodeSeries(ss, "    ", result.NodeVoltages, WriteJsonDoubleArray);
    ss << "\n  },\n  \"currents\": {\n";
    WriteJsonTraceSeries(ss, result.Currents);
    ss << "\n  }\n}\n";
    return ss.str();
}

/**
 * @brief   Serializes a DC sweep (.dc) result to JSON text.
 * @param[in] result  Simulation result to export.
 * @return  Formatted JSON string.
 */
std::string ExportJson(const DcSweepResult &result) {
    std::ostringstream ss;
    BeginJsonDocument(ss, "dc_sweep");
    ss << "  \"swept_source\": \"" << result.SweptSource << "\",\n";
    ss << "  \"swept_values\": ";
    WriteJsonDoubleArray(ss, result.SweptValues);
    ss << ",\n  \"curves\": [\n";
    for (std::size_t idx = 0; idx < result.Curves.size(); ++idx) {
        if (idx > 0) {
            ss << ",\n";
        }
        const auto &curve = result.Curves[idx];
        ss << "    {\n      \"step_value\": " << std::format("{:.8g}", curve.StepValue) << ",\n";
        ss << "      \"node_voltages\": {\n";
        WriteJsonNodeSeries(ss, "        ", curve.NodeVoltages, WriteJsonDoubleArray);
        ss << "\n      }\n    }";
    }
    ss << "\n  ]\n}\n";
    return ss.str();
}

/**
 * @brief   Serializes a small-signal AC sweep (.ac) result to JSON text.
 * @param[in] result  Simulation result to export.
 * @return  Formatted JSON string.
 */
std::string ExportJson(const AcSweepResult &result) {
    std::ostringstream ss;
    BeginJsonDocument(ss, "ac_sweep");
    ss << "  \"frequencies\": ";
    WriteJsonDoubleArray(ss, result.Frequencies);
    ss << ",\n  \"node_magnitudes_db\": {\n";
    WriteJsonNodeSeries(ss, "    ", result.NodeMagnitudesDecibels, WriteJsonDoubleArray);
    ss << "\n  },\n  \"node_phases_deg\": {\n";
    WriteJsonNodeSeries(ss, "    ", result.NodePhasesDegrees, WriteJsonDoubleArray);
    ss << "\n  }\n}\n";
    return ss.str();
}

/**
 * @brief   Serializes a small-signal DC transfer function (.tf) result to JSON text.
 * @param[in] result  Simulation result to export.
 * @return  Formatted JSON string.
 */
std::string ExportJson(const TransferFunctionResult &result) {
    std::ostringstream ss;
    BeginJsonDocument(ss, "transfer_function");
    ss << "  \"input_source\": \"" << result.InputSource << "\",\n";
    ss << "  \"gain\": " << std::format("{:.8g}", result.Gain) << ",\n";
    ss << "  \"gain_unit\": \"" << result.GainUnit << "\",\n";
    ss << "  \"input_impedance_ohm\": " << std::format("{:.8g}", result.InputImpedance) << ",\n";
    ss << "  \"output_impedance_ohm\": " << std::format("{:.8g}", result.OutputImpedance) << "\n}\n";
    return ss.str();
}

/**
 * @brief   Serializes a small-signal AC noise (.noise) result to JSON text.
 * @param[in] result  Simulation result to export.
 * @return  Formatted JSON string.
 */
std::string ExportJson(const NoiseResult &result) {
    std::ostringstream ss;
    BeginJsonDocument(ss, "noise");
    ss << "  \"output_positive_node\": " << result.OutputNode << ",\n";
    ss << "  \"output_negative_node\": " << result.OutputNegativeNode << ",\n";
    ss << "  \"input_source\": \"" << result.InputSource << "\",\n";
    ss << "  \"output_total\": " << std::format("{:.8g}", result.OutputTotal) << ",\n";
    ss << "  \"input_total\": " << std::format("{:.8g}", result.InputTotal) << ",\n";
    ss << "  \"frequencies\": ";
    WriteJsonDoubleArray(ss, result.Frequencies);
    ss << ",\n  \"output_densities\": ";
    WriteJsonDoubleArray(ss, result.OutputDensities);
    ss << ",\n  \"input_densities\": ";
    WriteJsonDoubleArray(ss, result.InputDensities);
    ss << "\n}\n";
    return ss.str();
}

/**
 * @brief   Serializes a multiport S/Z/Y scattering parameter (.sp) result to JSON text.
 * @param[in] result  Simulation result to export.
 * @return  Formatted JSON string.
 */
std::string ExportJson(const SParameterResult &result) {
    std::ostringstream ss;
    BeginJsonDocument(ss, "s_parameters");
    ss << "  \"ports\": " << result.GetPortCount() << ",\n";
    ss << "  \"reference_ohms\": ";
    WriteJsonDoubleArray(ss, result.ReferenceOhms);
    ss << ",\n  \"frequencies\": ";
    WriteJsonDoubleArray(ss, result.Frequencies);
    ss << ",\n  \"values\": ";
    WriteScatteringValues(ss, result);
    if (result.ImpedanceMatrices.size() == result.Frequencies.size()
        && result.AdmittanceMatrices.size() == result.Frequencies.size()) {
        ss << ",\n  \"impedance\": ";
        WritePortMatrices(ss, result.ImpedanceMatrices);
        ss << ",\n  \"admittance\": ";
        WritePortMatrices(ss, result.AdmittanceMatrices);
    }
    if (result.NoiseParameters.size() == result.Frequencies.size()
        && std::ranges::any_of(result.NoiseParameters,
                               [](const std::optional<TwoPortNoise> &noise) { return noise.has_value(); })) {
        ss << ",\n  \"noise_parameters\": ";
        WriteTwoPortNoiseList(ss, result.NoiseParameters);
    }
    ss << "\n}\n";
    return ss.str();
}

/**
 * @brief   Serializes a small-signal pole-zero (.pz) result to JSON text.
 * @param[in] result  Simulation result to export.
 * @return  Formatted JSON string.
 */
std::string ExportJson(const PoleZeroResult &result) {
    std::ostringstream ss;
    BeginJsonDocument(ss, "pole_zero");
    ss << "  \"poles\": ";
    WriteRootList(ss, result.Poles);
    ss << ",\n  \"zeros\": ";
    WriteRootList(ss, result.Zeros);
    ss << "\n}\n";
    return ss.str();
}

/**
 * @brief   Serializes a DC sensitivity (.sens) result to JSON text.
 * @param[in] result  Simulation result to export.
 * @return  Formatted JSON string.
 */
std::string ExportJson(const SensitivityResult &result) {
    std::ostringstream ss;
    BeginJsonDocument(ss, "sensitivity");
    ss << "  \"output_positive_node\": " << result.OutputPositiveNode << ",\n";
    ss << "  \"output_negative_node\": " << result.OutputNegativeNode << ",\n";
    ss << "  \"vectors\": {\n";
    bool first = true;
    for (const auto &[name, val] : result.Vectors) {
        if (!first) {
            ss << ",\n";
        }
        first = false;
        ss << "    \"" << name << "\": " << std::format("{:.8g}", val);
    }
    ss << "\n  }\n}\n";
    return ss.str();
}

/**
 * @brief   Serializes a small-signal AC sensitivity (.sens ... ac) result to JSON text.
 * @param[in] result  Simulation result to export.
 * @return  Formatted JSON string.
 */
std::string ExportJson(const AcSensitivityResult &result) {
    std::ostringstream ss;
    BeginJsonDocument(ss, "ac_sensitivity");
    ss << "  \"output_positive_node\": " << result.OutputPositiveNode << ",\n";
    ss << "  \"output_negative_node\": " << result.OutputNegativeNode << ",\n";
    ss << "  \"input_source\": ";
    WriteJsonQuoted(ss, result.InputSource);
    ss << ",\n  \"frequencies\": ";
    WriteJsonDoubleArray(ss, result.Frequencies);
    ss << ",\n  \"output_re\": ";
    WriteJsonComplexPart(ss, result.Output, true);
    ss << ",\n  \"output_im\": ";
    WriteJsonComplexPart(ss, result.Output, false);
    ss << ",\n  \"warnings\": ";
    WriteJsonStringArray(ss, result.Warnings);
    ss << ",\n  \"elements\": [\n";
    for (std::size_t index = 0; index < result.Elements.size(); ++index) {
        const AcElementSensitivity &element = result.Elements[index];
        ss << "    {\"name\": ";
        WriteJsonQuoted(ss, element.Name);
        ss << ", \"parameter\": \"" << DescribeParameter(element.Parameter)
           << "\", \"value\": " << std::format("{:.8g}", element.Value) << ",\n     \"derivative_re\": ";
        WriteJsonComplexPart(ss, element.Derivatives, true);
        ss << ",\n     \"derivative_im\": ";
        WriteJsonComplexPart(ss, element.Derivatives, false);
        ss << ",\n     \"magnitude_db_per_percent\": ";
        WriteJsonOptionalArray(ss, element.MagnitudeDecibelsPerPercent);
        ss << ",\n     \"phase_deg_per_percent\": ";
        WriteJsonOptionalArray(ss, element.PhaseDegreesPerPercent);
        ss << "}" << (index + 1 < result.Elements.size() ? ",\n" : "\n");
    }
    ss << "  ]\n}\n";
    return ss.str();
}

/**
 * @brief   Serializes a periodic steady-state Harmonic Balance (.hb) result to JSON text.
 * @param[in] result  Simulation result to export.
 * @return  Formatted JSON string.
 */
std::string ExportJson(const HarmonicBalanceResult &result) {
    std::ostringstream ss;
    BeginJsonDocument(ss, "harmonic_balance");
    ss << "  \"iterations\": " << result.Iterations << ",\n  \"strategy\": ";
    WriteJsonQuoted(ss, result.Strategy);
    ss << ",\n  \"warnings\": ";
    WriteJsonStringArray(ss, result.Warnings);
    ss << ",\n  \"frequencies\": ";
    WriteJsonDoubleArray(ss, result.Frequencies);
    ss << ",\n  \"node_phasors\": {\n";
    WriteJsonNodeSeries(ss, "    ", result.NodePhasors, WriteJsonPhasorArray);
    ss << "\n  },\n  \"current_phasors\": {\n";
    WriteJsonPhasorSeries(ss, result.CurrentPhasors);
    ss << "\n  },\n  \"thd_percent\": {\n";
    WriteHarmonicBalanceThd(ss, result);
    ss << "\n  },\n  \"times\": ";
    WriteJsonDoubleArray(ss, result.Times);
    ss << ",\n  \"node_waveforms\": {\n";
    WriteJsonNodeSeries(ss, "    ", result.NodeWaveforms, WriteJsonDoubleArray);
    ss << "\n  },\n  \"current_waveforms\": {\n";
    WriteJsonTraceSeries(ss, result.CurrentWaveforms);
    ss << "\n  }\n}\n";
    return ss.str();
}

/**
 * @brief   Serializes a bilateral loop stability (.stb) result to JSON text.
 * @param[in] result  Simulation result to export.
 * @return  Formatted JSON string.
 */
std::string ExportJson(const LoopStabilityResult &result) {
    const auto write_optional = [](std::ostringstream &out, const std::optional<double> &value) {
        if (value) {
            out << std::format("{:.8g}", *value);
        } else {
            out << "null";
        }
    };
    std::ostringstream ss;
    BeginJsonDocument(ss, "loop_stability");
    ss << "  \"probe_source\": ";
    WriteJsonQuoted(ss, result.ProbeSource);
    ss << ",\n  \"unity_gain_frequency_hz\": ";
    write_optional(ss, result.UnityGainFrequency);
    ss << ",\n  \"phase_margin_deg\": ";
    write_optional(ss, result.PhaseMarginDegrees);
    ss << ",\n  \"phase_crossover_frequency_hz\": ";
    write_optional(ss, result.PhaseCrossoverFrequency);
    ss << ",\n  \"gain_margin_db\": ";
    write_optional(ss, result.GainMarginDecibels);
    ss << ",\n  \"warnings\": ";
    WriteJsonStringArray(ss, result.Warnings);
    ss << ",\n  \"frequencies\": ";
    WriteJsonDoubleArray(ss, result.Frequencies);
    ss << ",\n  \"magnitudes_db\": ";
    WriteJsonDoubleArray(ss, result.MagnitudesDecibels);
    ss << ",\n  \"phases_deg\": ";
    WriteJsonDoubleArray(ss, result.PhasesDegrees);
    ss << ",\n  \"loop_gain_re\": ";
    WriteJsonComplexPart(ss, result.LoopGain, true);
    ss << ",\n  \"loop_gain_im\": ";
    WriteJsonComplexPart(ss, result.LoopGain, false);
    ss << "\n}\n";
    return ss.str();
}

} // namespace Nodalys
