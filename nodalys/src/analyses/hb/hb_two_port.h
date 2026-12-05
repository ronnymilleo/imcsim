/**
 * @file    hb_two_port.h
 * @brief   The two-port of a harmonic balance sweep: its checks, the drive of port 1 and the readings of its ports and
 *          supplies, shared by the power sweep and the load-pull.
 */

#ifndef NODALYS_HB_TWO_PORT_H
#define NODALYS_HB_TWO_PORT_H

#include "analyses/hb/hb_setup.h"
#include "analyses/hb/hb_workspace.h"
#include "compiler/compiled_circuit.h"
#include "nodalys/analyses.h"
#include "nodalys/types.h"
#include <complex>
#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace Nodalys {

/**
 * @struct  PortTap
 * @brief   Where the voltage of a port is read, and the square root of its reference conductance.
 */
struct PortTap {
    int PosUnknown = -1; ///< Unknown of the positive terminal, or -1 on ground.
    int NegUnknown = -1; ///< Unknown of the negative terminal, or -1 on ground.
    double SqrtConductance = 0.0;
};

/**
 * @struct  PortDrive
 * @brief   The excitation a sweep scales and the ports it reads.
 */
struct PortDrive {
    std::vector<double> CircuitRhs; ///< The excitation of the sources of the circuit, which stays.
    std::vector<double> UnitRhs;    ///< The excitation of the source of port 1 for an incident wave of 1.
    PortTap Input;
    PortTap Output;
};

// Checks
[[nodiscard]] std::expected<void, std::string> CheckBalance(const CompiledCircuit &compiled,
                                                            const HarmonicBalanceConfig &balance,
                                                            std::size_t sample_count,
                                                            std::vector<std::string> &warnings);
[[nodiscard]] std::expected<std::size_t, std::string> ValidateSweepBalance(const HarmonicBalanceConfig &balance,
                                                                           std::string_view analysis_name,
                                                                           bool allow_second_tone = false);
[[nodiscard]] std::expected<std::vector<CircuitPort>, std::string>
ValidateTwoPortCircuit(const CompiledCircuit &compiled,
                       const std::vector<CircuitPort> &ports,
                       const HarmonicBalanceConfig &balance,
                       std::string_view analysis_name);

// Drive
[[nodiscard]] PortDrive
MakePortDrive(const HbWorkspace &ws, const CompiledCircuit &compiled, const std::vector<CircuitPort> &ports);
void SetIncidentWave(HbWorkspace &ws, const PortDrive &drive, double incident);

// Readings
[[nodiscard]] std::complex<double>
ReadFundamental(const HbWorkspace &ws, const std::vector<double> &x_hb, const PortTap &tap);
[[nodiscard]] std::complex<double>
ReadMixingProduct(const HbWorkspace &ws, const std::vector<double> &x_hb, const PortTap &tap, MixingProduct product);
[[nodiscard]] double
MeasureSupplyPowerWatts(const HbWorkspace &ws, const PartitionedCircuit &partitioned, const std::vector<double> &x_hb);

// Stop
[[nodiscard]] bool IsStopRequested(HbWorkspace &ws);

} // namespace Nodalys

#endif // NODALYS_HB_TWO_PORT_H
