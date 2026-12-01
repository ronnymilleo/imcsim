/**
 * @file    sp_analysis.cpp
 * @brief   Multiport scattering parameter (S-parameter) analysis solver.
 */

#include "analyses/analyses.h"

#include "analyses/common/analysis_preamble.h"
#include "analyses/common/frequency_sweep.h"
#include "analyses/sp/port_matrices.h"
#include "analyses/sp/port_noise.h"
#include "analyses/sp/two_port_noise.h"
#include "devices/passive/passive_devices.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <format>
#include <numbers>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace Nodalys {

namespace {

/// The noise parameters are those of a two-port: an input and an output.
constexpr std::size_t TWO_PORT_COUNT = 2;

struct DeviceRestoreGuard {
    std::vector<std::unique_ptr<Device>> &Devices;
    std::size_t OriginalCount = 0;

    ~DeviceRestoreGuard() {
        if (Devices.size() > OriginalCount) {
            Devices.erase(Devices.begin() + static_cast<std::ptrdiff_t>(OriginalCount), Devices.end());
        }
    }
};

/**
 * @struct  PortDrives
 * @brief   What each port needs to be excited and read, one entry per port in the order of the ports.
 */
struct PortDrives {
    std::vector<int> PosUnknowns; ///< Unknown of the port positive node, or -1 when on ground.
    std::vector<int> NegUnknowns; ///< Unknown of the port negative node, or -1 when on ground.
    std::vector<double> SqrtConductances;
    /// Norton current source of each port, as the right-hand side that excites it.
    std::vector<std::vector<std::complex<double>>> Excitations;
};

// The messages of the checks that imcsim runs before any backend are worded the same way here, so a cause reads the
// same wherever it is found: tests/s_parameters_tests.cpp keeps the two in step

std::expected<std::vector<double>, std::string> GenerateFrequencyPoints(const SParameterConfig &settings) {
    if (settings.StartFrequency <= 0.0) {
        return std::unexpected("The start frequency must be positive");
    }
    if (settings.StopFrequency < settings.StartFrequency) {
        return std::unexpected("The stop frequency must be higher than the start frequency");
    }
    if (settings.Points <= 0) {
        return std::unexpected(settings.SweepType == FrequencySweepType::LINEAR
                                   ? "The number of points must be at least 1"
                                   : "The points per decade or octave must be at least 1");
    }

    return MakeFrequencySweep(settings.SweepType, settings.StartFrequency, settings.StopFrequency, settings.Points);
}

std::optional<std::string> CheckPortNumbers(const std::vector<CircuitPort> &sorted_ports) {
    std::set<int> numbers;
    for (const CircuitPort &port : sorted_ports) {
        if (!numbers.insert(port.Number).second) {
            return std::format("Two S-parameter ports are numbered {}; give each port its own number", port.Number);
        }
    }
    // The matrix and the Touchstone file index the ports by number, so a gap would leave a row with no port
    for (int number = 1; number <= static_cast<int>(sorted_ports.size()); ++number) {
        if (!numbers.contains(number)) {
            return std::format("The S-parameter ports must be numbered 1 to {} with no gap; port {} is missing",
                               sorted_ports.size(),
                               number);
        }
    }
    return std::nullopt;
}

std::optional<std::string> CheckPortNodes(const std::vector<CircuitPort> &ports, const int circuit_node_count) {
    for (std::size_t first = 0; first < ports.size(); ++first) {
        const CircuitPort &port = ports[first];
        if (port.ReferenceOhms <= 0.0) {
            return std::format("The reference impedance of port {} must be positive", port.Number);
        }
        if (port.Node == 0 && port.NegativeNode == 0) {
            return std::format("Port {} is on ground; an S-parameter port needs a node of its own", port.Number);
        }
        if (port.Node == port.NegativeNode) {
            return std::format("Port {} has both terminals on node {}; a port needs two distinct terminals",
                               port.Number,
                               port.Node);
        }
        if (port.Node < 0 || port.Node >= circuit_node_count || port.NegativeNode < 0
            || port.NegativeNode >= circuit_node_count) {
            return std::format("Port {} is on a node that is not in the circuit", port.Number);
        }
        for (std::size_t second = first + 1; second < ports.size(); ++second) {
            const bool same_pair = (ports[second].Node == port.Node && ports[second].NegativeNode == port.NegativeNode)
                                || (ports[second].Node == port.NegativeNode && ports[second].NegativeNode == port.Node);
            if (same_pair) {
                return std::format("Ports {} and {} are on the same node; each port needs a node of its own",
                                   port.Number,
                                   ports[second].Number);
            }
        }
    }
    return std::nullopt;
}

std::expected<std::vector<CircuitPort>, std::string> ValidatePorts(const std::vector<CircuitPort> &raw_ports,
                                                                   const int circuit_node_count) {
    if (raw_ports.empty()) {
        return std::unexpected("The circuit has no S-parameter port");
    }
    // The ports may be listed in any order; the matrix follows their numbers
    std::vector<CircuitPort> ports = raw_ports;
    std::ranges::sort(ports, {}, &CircuitPort::Number);
    if (const std::optional<std::string> error = CheckPortNumbers(ports)) {
        return std::unexpected(*error);
    }
    if (const std::optional<std::string> error = CheckPortNodes(ports, circuit_node_count)) {
        return std::unexpected(*error);
    }
    return ports;
}

/**
 * @brief   Fills the impedance and admittance matrices of a frequency from its S matrix.
 */
void AddPortMatrices(SParameterResult &result, const PortMatrix &scattering) {
    result.ImpedanceMatrices.push_back(ComputeImpedanceMatrix(scattering, result.ReferenceOhms));
    result.AdmittanceMatrices.push_back(ComputeAdmittanceMatrix(scattering, result.ReferenceOhms));
}

/**
 * @brief   Terminates each port with its reference impedance to ground, which the operating point is solved with.
 * @details The terminations are devices added to the circuit, so the guard that is returned takes them out again
 *          when it goes out of scope.
 * @return  The guard that removes the terminations.
 */
DeviceRestoreGuard AddPortTerminations(CompiledCircuit &compiled, const std::vector<CircuitPort> &ports) {
    const std::size_t original_device_count = compiled.Devices.size();
    for (const CircuitPort &port : ports) {
        const int u_pos = compiled.System->NodeIndex(port.Node);
        const int u_neg = compiled.System->NodeIndex(port.NegativeNode);
        compiled.Devices.push_back(std::make_unique<ResistorDevice>(u_pos, u_neg, port.ReferenceOhms));
    }
    return DeviceRestoreGuard{compiled.Devices, original_device_count};
}

/**
 * @brief   Pre-assembles the excitation of each port.
 * @details Port j is excited with the Norton equivalent current \f$ I_j = 2 \sqrt{G_j} \f$, where
 *          \f$ G_j = 1 / Z_{0j} \f$.
 */
PortDrives MakePortDrives(const CompiledCircuit &compiled, const std::vector<CircuitPort> &ports) {
    const std::size_t port_count = ports.size();
    const auto size = static_cast<std::size_t>(compiled.System->GetSize());
    PortDrives drives{.PosUnknowns = std::vector<int>(port_count),
                      .NegUnknowns = std::vector<int>(port_count),
                      .SqrtConductances = std::vector<double>(port_count),
                      .Excitations = std::vector<std::vector<std::complex<double>>>(
                          port_count,
                          std::vector<std::complex<double>>(size, std::complex<double>(0.0, 0.0)))};
    for (std::size_t j = 0; j < port_count; ++j) {
        const double gj = 1.0 / ports[j].ReferenceOhms;
        drives.SqrtConductances[j] = std::sqrt(gj);
        const int u_pos = compiled.System->NodeIndex(ports[j].Node);
        const int u_neg = compiled.System->NodeIndex(ports[j].NegativeNode);
        drives.PosUnknowns[j] = u_pos;
        drives.NegUnknowns[j] = u_neg;
        if (u_pos >= 0) {
            drives.Excitations[j][static_cast<std::size_t>(u_pos)] +=
                std::complex<double>(2.0 * drives.SqrtConductances[j], 0.0);
        }
        if (u_neg >= 0) {
            drives.Excitations[j][static_cast<std::size_t>(u_neg)] -=
                std::complex<double>(2.0 * drives.SqrtConductances[j], 0.0);
        }
    }
    return drives;
}

SParameterResult MakeSweepResult(const std::vector<double> &frequencies, const std::vector<CircuitPort> &ports) {
    SParameterResult result;
    result.Frequencies = frequencies;
    result.ReferenceOhms.reserve(ports.size());
    for (const CircuitPort &port : ports) {
        result.ReferenceOhms.push_back(port.ReferenceOhms);
    }
    result.Values.reserve(frequencies.size() * ports.size() * ports.size());
    return result;
}

/**
 * @brief   Converts the port voltages of one frequency to the power-wave scattering matrix
 *          \f$ S_{ij} = V_i \sqrt{G_i} - \delta_{ij} \f$.
 * @param[in] drives     The ports.
 * @param[in] solutions  The solution of the circuit excited at each port.
 * @param[in] frequency  Frequency of the solutions in hertz, for the message of a refusal.
 * @return  The matrix in row-major order, or the entry that is not finite.
 */
std::expected<PortMatrix, std::string>
ScatteringFromSolutions(const PortDrives &drives,
                        const std::vector<std::vector<std::complex<double>>> &solutions,
                        const double frequency) {
    const std::size_t port_count = drives.PosUnknowns.size();
    PortMatrix scattering;
    scattering.reserve(port_count * port_count);
    for (std::size_t i = 0; i < port_count; ++i) {
        const int u_pos = drives.PosUnknowns[i];
        const int u_neg = drives.NegUnknowns[i];
        const double gi_sqrt = drives.SqrtConductances[i];
        for (std::size_t j = 0; j < port_count; ++j) {
            const std::complex<double> v_pos =
                (u_pos < 0) ? std::complex<double>(0.0, 0.0) : solutions[j][static_cast<std::size_t>(u_pos)];
            const std::complex<double> v_neg =
                (u_neg < 0) ? std::complex<double>(0.0, 0.0) : solutions[j][static_cast<std::size_t>(u_neg)];
            const std::complex<double> vi = v_pos - v_neg;
            const double delta_ij = (i == j) ? 1.0 : 0.0;
            const std::complex<double> s_ij = vi * gi_sqrt - delta_ij;
            if (!std::isfinite(s_ij.real()) || !std::isfinite(s_ij.imag())) {
                return std::unexpected(std::format("The native solver produced non-finite S({}, {}) at f = {} Hz",
                                                   i + 1,
                                                   j + 1,
                                                   frequency));
            }
            scattering.push_back(s_ij);
        }
    }
    return scattering;
}

/**
 * @brief   Solves the circuit at each frequency with each port excited in turn and adds the matrices of the frequency.
 */
std::optional<std::string> AddFrequencyPoints(SParameterResult &result,
                                              const CompiledCircuit &compiled,
                                              const MnaSystem &reactive,
                                              const PortDrives &drives) {
    std::vector<std::vector<std::complex<double>>> solutions;
    for (const double frequency : result.Frequencies) {
        const double omega = 2.0 * std::numbers::pi * frequency;
        if (!compiled.System->SolveAcMultiple(reactive, omega, drives.Excitations, solutions)) {
            return std::format("The native S-parameter solver encountered a singular matrix at f = {} Hz", frequency);
        }
        const std::expected<PortMatrix, std::string> scattering = ScatteringFromSolutions(drives, solutions, frequency);
        if (!scattering) {
            return scattering.error();
        }
        result.Values.insert(result.Values.end(), scattering->begin(), scattering->end());
        AddPortMatrices(result, *scattering);
    }
    return std::nullopt;
}

/**
 * @brief   Adds the noise parameters of a two-port at every frequency, from the noise its devices put on its terminated
 *          ports and from its admittance matrix.
 * @details A frequency with no admittance matrix, or where nothing reaches port 2 from port 1, has none. Any other
 *          number of ports adds nothing.
 * @param[in,out] result              The matrices of the sweep, which get the noise parameters.
 * @param[in]     circuit             The circuit linearized with the terminations of the ports in it.
 * @param[in]     drives              The ports.
 * @param[in]     noisy_device_count  Devices of the circuit itself, ahead of the noiseless terminations.
 * @return  None, or the error of a singular matrix.
 */
std::optional<std::string> AddNoiseParameters(SParameterResult &result,
                                              const LinearizedCircuit &circuit,
                                              const PortDrives &drives,
                                              const std::size_t noisy_device_count) {
    if (drives.PosUnknowns.size() != TWO_PORT_COUNT) {
        return std::nullopt;
    }
    const PortNoiseProbe probe{.Circuit = circuit,
                               .Readouts =
                                   MakePortReadouts(drives.PosUnknowns,
                                                    drives.NegUnknowns,
                                                    static_cast<std::size_t>(circuit.Compiled.System->GetSize())),
                               .NoisyDeviceCount = noisy_device_count};
    result.NoiseParameters.reserve(result.Frequencies.size());
    for (std::size_t index = 0; index < result.Frequencies.size(); ++index) {
        const double frequency = result.Frequencies[index];
        const std::optional<PortMatrix> &admittance = result.AdmittanceMatrices[index];
        if (!admittance) {
            result.NoiseParameters.emplace_back();
            continue;
        }
        const std::optional<PortMatrix> correlation = ComputePortNoiseCorrelation(probe, frequency);
        if (!correlation) {
            return std::format("The native S-parameter solver encountered a singular matrix at f = {} Hz", frequency);
        }
        result.NoiseParameters.push_back(ComputeTwoPortNoise(*correlation, *admittance, result.ReferenceOhms));
    }
    return std::nullopt;
}

/**
 * @brief   Tells in the diagnostic messages, when there are any, what the analysis computed.
 */
void AddSweepMessage(std::vector<DiagnosticMessage> *messages,
                     const std::size_t port_count,
                     const std::size_t frequency_count) {
    if (messages != nullptr) {
        messages->push_back({std::format("nodalys: computed S-parameters for {} ports across {} frequency points",
                                         port_count,
                                         frequency_count),
                             false});
    }
}

} // namespace

/**
 * @brief   Computes the scattering, impedance and admittance matrices of the ports of the circuit over a range of
 *          frequencies, and the noise parameters of a two-port.
 * @param[in,out] compiled  Compiled circuit with its matrix and devices; the terminations of the ports are added for
 *                          the analysis and taken out again.
 * @param[in]     settings  Ports, when they are not those of the circuit, and frequency range.
 * @param[in]     options   Numerical limits of the operating point.
 * @param[out]    messages  Diagnostic messages collected during the analysis; may be null.
 * @return  The matrices at each frequency, with the noise parameters when there are two ports, or an error description.
 */
std::expected<SParameterResult, std::string> ComputeSParameters(CompiledCircuit &compiled,
                                                                const SParameterConfig &settings,
                                                                const ConvergenceOptions &options,
                                                                std::vector<DiagnosticMessage> *messages) {
    const auto validated_ports =
        ValidatePorts(settings.Ports.empty() ? compiled.Ports : settings.Ports, compiled.CircuitNodeCount);
    if (!validated_ports) {
        return std::unexpected(validated_ports.error());
    }
    const auto freq_points = GenerateFrequencyPoints(settings);
    if (!freq_points) {
        return std::unexpected(freq_points.error());
    }

    // The terminations stay in the circuit until the end of the analysis
    const DeviceRestoreGuard restore_guard = AddPortTerminations(compiled, *validated_ports);
    const std::expected<std::vector<double>, std::string> x_dc =
        SolveOperatingPoint(compiled,
                            options,
                            "The native solver found no operating point to linearize the S-parameter analysis around",
                            messages);
    if (!x_dc) {
        return std::unexpected(x_dc.error());
    }
    const MnaSystem reactive = BuildReactiveSystem(compiled, *x_dc);
    const PortDrives drives = MakePortDrives(compiled, *validated_ports);
    SParameterResult result = MakeSweepResult(*freq_points, *validated_ports);
    if (const std::optional<std::string> failure = AddFrequencyPoints(result, compiled, reactive, drives)) {
        return std::unexpected(*failure);
    }
    const LinearizedCircuit linearized{.Compiled = compiled, .Reactive = reactive, .DcSolution = *x_dc};
    if (const auto failure = AddNoiseParameters(result, linearized, drives, restore_guard.OriginalCount)) {
        return std::unexpected(*failure);
    }
    AddSweepMessage(messages, validated_ports->size(), freq_points->size());
    return result;
}

} // namespace Nodalys
