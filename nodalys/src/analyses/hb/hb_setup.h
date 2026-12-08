/**
 * @file    hb_setup.h
 * @brief   Checks a circuit for harmonic balance and prepares its linear part and its excitation.
 */

#ifndef NODALYS_HB_SETUP_H
#define NODALYS_HB_SETUP_H

#include "analyses/hb/hb_workspace.h"
#include "compiler/compiled_circuit.h"
#include "devices/sources/independent_sources.h"
#include "nodalys/analyses.h"
#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace Nodalys {

/**
 * @struct  PartitionedCircuit
 * @brief   The devices of a circuit sorted by the role they play in the balance.
 */
struct PartitionedCircuit {
    std::vector<Device *> LinearDevices;
    std::vector<Device *> NonlinearDevices;
    std::vector<IndependentSourceDevice *> Sources;
};

// Validation
[[nodiscard]] std::optional<std::string>
FindSharpEdgeWarning(const CompiledCircuit &compiled, const HarmonicBalanceConfig &config, std::size_t sample_count);
[[nodiscard]] std::expected<std::size_t, std::string>
ValidateAndResolveSampleCount(const HarmonicBalanceConfig &config);
[[nodiscard]] std::expected<void, std::string> ValidateDevices(const CompiledCircuit &compiled,
                                                               const HarmonicBalanceConfig &config);
[[nodiscard]] std::expected<void, std::string>
ValidateSystemSize(int unknown_count, std::size_t harmonics, std::vector<std::string> &warnings);

// Partition
PartitionedCircuit PartitionDevices(const CompiledCircuit &compiled);

// Linear part and excitation
void AssembleLinearAndExcitation(HbWorkspace &ws,
                                 const PartitionedCircuit &partitioned,
                                 const HarmonicBalanceConfig &config);

} // namespace Nodalys

#endif // NODALYS_HB_SETUP_H
