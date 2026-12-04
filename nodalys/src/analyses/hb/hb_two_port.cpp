/**
 * @file    hb_two_port.cpp
 * @brief   The two-port of a harmonic balance sweep: its checks, the drive of port 1 and the readings of its ports and
 *          supplies, shared by the power sweep and the load-pull.
 */

#include "analyses/hb/hb_two_port.h"

#include "analyses/common/circuit_ports.h"
#include "analyses/hb/hb_mixing.h"
#include <cmath>
#include <format>
#include <numbers>
#include <optional>
#include <utility>

namespace Nodalys {

namespace {

/// Coefficient slot of the cosine of the fundamental in the harmonics of an unknown.
constexpr int FUNDAMENTAL_COSINE_SLOT = 1;
/// Coefficient slot of the sine of the fundamental in the harmonics of an unknown.
constexpr int FUNDAMENTAL_SINE_SLOT = 2;

PortTap MakePortTap(const CompiledCircuit &compiled, const CircuitPort &port) {
    return {.PosUnknown = compiled.System->NodeIndex(port.Node),
            .NegUnknown = compiled.System->NodeIndex(port.NegativeNode),
            .SqrtConductance = std::sqrt(1.0 / port.ReferenceOhms)};
}

/**
 * @brief   The DC current that enters the first terminal of a source.
 * @details A voltage source reads its branch unknown; a current source is its own waveform, whose mean over the
 *          period is its DC part.
 */
double FindDcCurrent(const HbWorkspace &ws, const IndependentSourceDevice &source, const std::vector<double> &x_dc) {
    if (source.IsVoltageSource()) {
        return source.TerminalCurrent(0, x_dc);
    }
    const auto &current_source = static_cast<const CurrentSourceDevice &>(source);
    const double source_freq = current_source.GetPeriodicity().Frequency;
    const double period = source_freq > 0.0 ? (1.0 / source_freq) : (2.0 * std::numbers::pi / ws.Omega0);
    double sum = 0.0;
    for (std::size_t m = 0; m < ws.SampleCount; ++m) {
        sum +=
            current_source.SamplePeriodicCurrent(0,
                                                 static_cast<double>(m) * period / static_cast<double>(ws.SampleCount));
    }
    return sum / static_cast<double>(ws.SampleCount);
}

} // namespace

/**
 * @brief   Refuses a balance too large for the dense Jacobian, and warns about sharp edges and a slow system.
 * @param[in]  compiled      The circuit, with the terminations of its ports.
 * @param[in]  balance       Fundamental and harmonics of the balance.
 * @param[in]  sample_count  Samples of the period.
 * @param[out] warnings      Receives the warnings about sharp edges and a large system.
 * @return  Nothing, or the reason the system is refused.
 */
std::expected<void, std::string> CheckBalance(const CompiledCircuit &compiled,
                                              const HarmonicBalanceConfig &balance,
                                              const std::size_t sample_count,
                                              std::vector<std::string> &warnings) {
    if (std::optional<std::string> warning = FindSharpEdgeWarning(compiled, balance, sample_count)) {
        warnings.push_back(std::move(*warning));
    }
    return ValidateSystemSize(compiled.System->GetSize(), CountArtificialHarmonics(balance), warnings);
}

/**
 * @brief   Validates a single-tone balance configuration for a two-port sweep and resolves its sample count.
 * @param[in] balance        Harmonic balance configuration of the sweep.
 * @param[in] analysis_name  Names the analysis in the refusal message when a second tone is set.
 * @return  The sample count of the period, or why the configuration is refused.
 */
std::expected<std::size_t, std::string> ValidateSweepBalance(const HarmonicBalanceConfig &balance,
                                                             const std::string_view analysis_name) {
    if (balance.SecondTone.has_value()) {
        return std::unexpected(std::format("Harmonic balance {} does not support a second tone", analysis_name));
    }
    return ValidateAndResolveSampleCount(balance);
}

/**
 * @brief   Checks the ports and the devices of a circuit for a sweep that drives port 1 and loads port 2.
 * @param[in] compiled       The circuit.
 * @param[in] ports          The ports of the configuration, or empty for those of the circuit.
 * @param[in] balance        The balance the devices must fit.
 * @param[in] analysis_name  Names the analysis in the message about the ports, such as "power sweep".
 * @return  The ports sorted by number, at least two, or why the circuit cannot be swept.
 */
std::expected<std::vector<CircuitPort>, std::string> ValidateTwoPortCircuit(const CompiledCircuit &compiled,
                                                                            const std::vector<CircuitPort> &ports,
                                                                            const HarmonicBalanceConfig &balance,
                                                                            const std::string_view analysis_name) {
    std::expected<std::vector<CircuitPort>, std::string> sorted =
        ValidatePorts(ports.empty() ? compiled.Ports : ports, compiled.CircuitNodeCount);
    if (!sorted) {
        return sorted;
    }
    if (sorted->size() < 2) {
        return std::unexpected(std::format("The {} needs two ports: port 1 at the input, which it drives, and port 2 "
                                           "at the output, which it loads",
                                           analysis_name));
    }
    if (const std::expected<void, std::string> devices = ValidateDevices(compiled, balance); !devices) {
        return std::unexpected(devices.error());
    }
    return sorted;
}

/**
 * @brief   Splits the excitation into that of the circuit, which stays, and that of port 1, which the sweep scales.
 * @details Port 1 is driven by a Norton source behind its reference impedance, whose current at the fundamental is
 *          \f$2 a_1 / \sqrt{Z_{01}}\f$ for an incident peak power wave \f$a_1\f$, on the cosine, so \f$a_1\f$ is real
 *          and sets the zero of phase.
 * @param[in] ws        Workspace whose excitation holds the sources of the circuit only.
 * @param[in] compiled  The circuit, for the unknowns of the ports.
 * @param[in] ports     The ports sorted by number; the first is the input and the second the output.
 * @return  The two parts of the excitation and where the input and the output are read.
 */
PortDrive MakePortDrive(const HbWorkspace &ws, const CompiledCircuit &compiled, const std::vector<CircuitPort> &ports) {
    PortDrive drive{.CircuitRhs = ws.BaseRhsHarmonics,
                    .UnitRhs = std::vector<double>(ws.BaseRhsHarmonics.size(), 0.0),
                    .Input = MakePortTap(compiled, ports[0]),
                    .Output = MakePortTap(compiled, ports[1])};
    const double norton_current = 2.0 * drive.Input.SqrtConductance;
    if (drive.Input.PosUnknown >= 0) {
        drive.UnitRhs[ws.Index(drive.Input.PosUnknown, FUNDAMENTAL_COSINE_SLOT)] += norton_current;
    }
    if (drive.Input.NegUnknown >= 0) {
        drive.UnitRhs[ws.Index(drive.Input.NegUnknown, FUNDAMENTAL_COSINE_SLOT)] -= norton_current;
    }
    return drive;
}

/**
 * @brief   Sets the excitation of the balance to the sources of the circuit plus port 1 at an incident wave.
 * @param[in,out] ws        Workspace whose excitation is set.
 * @param[in]     drive     The two parts of the excitation.
 * @param[in]     incident  Peak incident power wave \f$a_1\f$, in square-root watts.
 */
void SetIncidentWave(HbWorkspace &ws, const PortDrive &drive, const double incident) {
    for (std::size_t index = 0; index < ws.BaseRhsHarmonics.size(); ++index) {
        ws.BaseRhsHarmonics[index] = drive.CircuitRhs[index] + incident * drive.UnitRhs[index];
    }
}

/**
 * @brief   Reads the voltage of a port at the fundamental.
 * @param[in] ws    Workspace, for the layout of the harmonics.
 * @param[in] x_hb  The solved harmonics of all unknowns.
 * @param[in] tap   Where the port is read.
 * @return  The peak phasor \f$X_1 = a_1 - j b_1\f$ of the cosine and sine coefficients of the port voltage.
 */
std::complex<double> ReadFundamental(const HbWorkspace &ws, const std::vector<double> &x_hb, const PortTap &tap) {
    const auto read = [&](const int unknown, const int slot) {
        return unknown < 0 ? 0.0 : x_hb[ws.Index(unknown, slot)];
    };
    const double cosine = read(tap.PosUnknown, FUNDAMENTAL_COSINE_SLOT) - read(tap.NegUnknown, FUNDAMENTAL_COSINE_SLOT);
    const double sine = read(tap.PosUnknown, FUNDAMENTAL_SINE_SLOT) - read(tap.NegUnknown, FUNDAMENTAL_SINE_SLOT);
    return {cosine, -sine};
}

/**
 * @brief   The DC power the independent sources of the circuit deliver, \f$-\sum V_{\text{dc}} I_{\text{dc}}\f$.
 * @details Only the DC parts count, which is the whole power of a DC supply; the source of port 1 is not a device of
 *          the circuit, so it is not counted.
 * @param[in] ws           Workspace, for the layout of the harmonics.
 * @param[in] partitioned  The devices by role, whose sources are summed.
 * @param[in] x_hb         The solved harmonics of all unknowns.
 * @return  The DC power delivered, in watts.
 */
double
MeasureSupplyPowerWatts(const HbWorkspace &ws, const PartitionedCircuit &partitioned, const std::vector<double> &x_hb) {
    std::vector<double> x_dc(static_cast<std::size_t>(ws.UnknownCount));
    for (int u = 0; u < ws.UnknownCount; ++u) {
        x_dc[static_cast<std::size_t>(u)] = x_hb[ws.Index(u, 0)];
    }
    const auto node_dc = [&x_dc](const int unknown) {
        return unknown < 0 ? 0.0 : x_dc[static_cast<std::size_t>(unknown)];
    };
    double delivered = 0.0;
    for (const IndependentSourceDevice *source : partitioned.Sources) {
        const double voltage = node_dc(source->GetNodeA()) - node_dc(source->GetNodeB());
        delivered -= voltage * FindDcCurrent(ws, *source, x_dc);
    }
    return delivered;
}

/**
 * @brief   Asks the stop callback once, between two points, so a sweep of a linear circuit, which never runs Newton,
 *          stops as well.
 * @param[in,out] ws  Workspace whose stop flag is set when the callback asks for a stop.
 * @return  Whether the sweep is to stop.
 */
bool IsStopRequested(HbWorkspace &ws) {
    if (!ws.IsStopped && ws.ShouldStop && ws.ShouldStop()) {
        ws.IsStopped = true;
    }
    return ws.IsStopped;
}

} // namespace Nodalys
