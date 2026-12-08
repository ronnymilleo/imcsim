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

/// Relative tolerance for detecting degenerate harmonic relationships such as f2 = 2 f1.
constexpr double FREQ_RATIO_RELTOL = 1e-9;

PortTap MakePortTap(const CompiledCircuit &compiled, const CircuitPort &port) {
    return {.PosUnknown = compiled.System->NodeIndex(port.Node),
            .NegUnknown = compiled.System->NodeIndex(port.NegativeNode),
            .SqrtConductance = std::sqrt(1.0 / port.ReferenceOhms)};
}

void AddCosineDrive(const HbWorkspace &ws,
                    const PortTap &tap,
                    const int harmonic,
                    const double norton_current,
                    std::vector<double> &rhs) {
    if (harmonic <= 0 || harmonic > ws.Harmonics) {
        return;
    }
    const int cos_slot = 2 * harmonic - 1;
    if (tap.PosUnknown >= 0) {
        rhs[ws.Index(tap.PosUnknown, cos_slot)] += norton_current;
    }
    if (tap.NegUnknown >= 0) {
        rhs[ws.Index(tap.NegUnknown, cos_slot)] -= norton_current;
    }
}

bool HasThirdOrderIntermodProducts(const HarmonicBalanceConfig &balance) {
    if (!balance.SecondTone.has_value()) {
        return false;
    }
    switch (balance.SecondTone->Truncation) {
    case MixingTruncation::DIAMOND:
        return balance.Harmonics >= 3;
    case MixingTruncation::BOX:
        return balance.Harmonics >= 2 && balance.SecondTone->Harmonics >= 2;
    default:
        return false;
    }
}

bool IsCloseRatio(const double lhs, const double rhs) {
    return std::abs(lhs - rhs) <= FREQ_RATIO_RELTOL * std::max(lhs, rhs);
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
 * @brief   Validates a balance configuration for a two-port sweep and resolves its sample count.
 * @param[in] balance            Harmonic balance configuration of the sweep.
 * @param[in] analysis_name      Names the analysis in the refusal message.
 * @param[in] allow_second_tone  True when the sweep supports equal-amplitude two-tone IM3/IP3 operation.
 * @return  The sample count of the period, or why the configuration is refused.
 */
std::expected<std::size_t, std::string> ValidateSweepBalance(const HarmonicBalanceConfig &balance,
                                                             const std::string_view analysis_name,
                                                             const bool allow_second_tone) {
    if (balance.SecondTone.has_value()) {
        if (!allow_second_tone) {
            return std::unexpected(std::format("Harmonic balance {} does not support a second tone", analysis_name));
        }
        if (const std::expected<std::size_t, std::string> checked = ValidateAndResolveSampleCount(balance); !checked) {
            return checked;
        }
        if (!HasThirdOrderIntermodProducts(balance)) {
            return std::unexpected(std::format("Two-tone harmonic balance {} requires diamond order >= 3 or box "
                                               "orders >= 2 on both tones for third-order intermodulation",
                                               analysis_name));
        }
        const double f1 = balance.FundamentalFrequency;
        const double f2 = balance.SecondTone->Frequency;
        if (IsCloseRatio(2.0 * f1, f2) || IsCloseRatio(2.0 * f2, f1)) {
            return std::unexpected(std::format("Two-tone harmonic balance {} requires IM3 frequencies off DC (2*f1 != "
                                               "f2 and 2*f2 != f1)",
                                               analysis_name));
        }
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
    AddCosineDrive(ws, drive.Input, ws.Mixing.Tone1Step, norton_current, drive.UnitRhs);
    if (ws.Mixing.Tone2Step > 0) {
        AddCosineDrive(ws, drive.Input, ws.Mixing.Tone2Step, norton_current, drive.UnitRhs);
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
    return ReadMixingProduct(ws, x_hb, tap, {.Tone1Order = 1, .Tone2Order = 0});
}

/**
 * @brief   Reads the complex peak phasor of one mixing product (or its opposite pair) across a port.
 * @param[in] ws       Workspace holding the mixing plan and harmonic layout.
 * @param[in] x_hb     The solved harmonics of all unknowns.
 * @param[in] tap      Where the port is read.
 * @param[in] product  Signed mixing orders \f$(m_1, m_2)\f$ to extract.
 * @return  Complex peak phasor oriented to `product`, or zero when absent or at DC.
 */
std::complex<double> ReadMixingProduct(const HbWorkspace &ws,
                                       const std::vector<double> &x_hb,
                                       const PortTap &tap,
                                       const MixingProduct product) {
    const auto read = [&](const int unknown, const int slot) {
        return unknown < 0 ? 0.0 : x_hb[ws.Index(unknown, slot)];
    };
    const MixingProduct flipped{.Tone1Order = -product.Tone1Order, .Tone2Order = -product.Tone2Order};
    for (int k = 1; k <= ws.Harmonics; ++k) {
        const MixingProduct stored = ws.Mixing.Products[static_cast<std::size_t>(k)];
        if (stored != product && stored != flipped) {
            continue;
        }
        const double cosine = read(tap.PosUnknown, 2 * k - 1) - read(tap.NegUnknown, 2 * k - 1);
        const double sine = read(tap.PosUnknown, 2 * k) - read(tap.NegUnknown, 2 * k);
        const std::complex<double> raw(cosine, -sine);
        return stored == product ? raw : std::conj(raw);
    }
    return {0.0, 0.0};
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
