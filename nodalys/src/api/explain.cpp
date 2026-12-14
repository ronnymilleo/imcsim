/**
 * @file    explain.cpp
 * @brief   On-demand introspection of a native solve for the classroom: the MNA matrix with each part's stamp and the
 *          companion model of a capacitor at the first transient step.
 */

#include "nodalys/explain.h"

#include "analyses/common/analysis_preamble.h"
#include "analyses/common/solution_readout.h"
#include "api/circuit_impl.h"
#include "compiler/compiled_circuit.h"
#include "devices/device.h"
#include "devices/passive/passive_devices.h"
#include <format>
#include <map>
#include <utility>

namespace Nodalys {

namespace {

/**
 * @brief   Labels every unknown of the system: node voltages by node number, branch currents by the device that carries
 *          them, and any branch no device claims by its index.
 */
std::vector<std::string> LabelUnknowns(const CompiledCircuit &compiled) {
    const MnaSystem &sys = *compiled.System;
    const auto size = static_cast<std::size_t>(sys.GetSize());
    std::vector<std::string> labels(size);
    for (int node = 1; node <= compiled.CompiledNodeCount; ++node) {
        const int index = sys.NodeIndex(node);
        if (index >= 0 && static_cast<std::size_t>(index) < size && sys.IsNodeUnknown(index)) {
            labels[static_cast<std::size_t>(index)] = std::format("V({})", node);
        }
    }
    for (const auto &[name, device] : compiled.ElementsByName) {
        const BranchDevice *branch_device = device->GetRoles().Branch;
        if (branch_device == nullptr) {
            continue;
        }
        const int branch = branch_device->GetBranch();
        if (branch >= 0 && static_cast<std::size_t>(branch) < size) {
            labels[static_cast<std::size_t>(branch)] = std::format("I({})", name);
        }
    }
    for (std::size_t index = 0; index < size; ++index) {
        if (labels[index].empty()) {
            labels[index] = std::format("branch {}", index);
        }
    }
    return labels;
}

/**
 * @brief   The non-zeros of a system, read entry by entry; the explain view runs on classroom-sized circuits.
 */
std::vector<ExplainEntry> CollectEntries(const MnaSystem &sys) {
    std::vector<ExplainEntry> entries;
    const int size = sys.GetSize();
    for (int row = 0; row < size; ++row) {
        for (int col = 0; col < size; ++col) {
            const double value = sys.Entry(row, col);
            if (value != 0.0) {
                entries.push_back({.Row = row, .Col = col, .Value = value});
            }
        }
    }
    return entries;
}

/**
 * @brief   The names of the devices the element table knows, by device pointer.
 */
std::map<const Device *, std::string> DeviceNames(const CompiledCircuit &compiled) {
    std::map<const Device *, std::string> names;
    for (const auto &[name, device] : compiled.ElementsByName) {
        names.emplace(device, name);
    }
    return names;
}

/**
 * @brief   The voltage of a node unknown in a read-out solution, zero for ground or an unknown no node maps to.
 */
double VoltageAtUnknown(const CompiledCircuit &compiled, const std::vector<double> &voltages, const int unknown) {
    if (unknown < 0) {
        return 0.0;
    }
    for (int node = 1; node <= compiled.CompiledNodeCount; ++node) {
        if (compiled.System->NodeIndex(node) == unknown) {
            return static_cast<std::size_t>(node) < voltages.size() ? voltages[static_cast<std::size_t>(node)] : 0.0;
        }
    }
    return 0.0;
}

} // namespace

/**
 * @brief   Compiles a circuit, finds its operating point and takes the MNA system apart at that point.
 * @param[in] circuit  Compiled immutable circuit to explain.
 * @return  The labeled system, its right-hand side, its solution and one stamp per device, or the reason the circuit
 *          cannot be simulated or has no operating point.
 */
std::expected<ExplainMatrix, std::string> ExplainOperatingPointMatrix(const Circuit &circuit) {
    std::expected<CompiledCircuit, std::string> compiled = CircuitAccess::CloneForRun(circuit);
    if (!compiled) {
        return std::unexpected(compiled.error());
    }
    const std::expected<std::vector<double>, std::string> x =
        SolveOperatingPoint(*compiled,
                            ConvergenceOptions{},
                            "The explain view needs an operating point; the circuit may have no DC path to ground",
                            nullptr);
    if (!x) {
        return std::unexpected(x.error());
    }
    ExplainMatrix matrix;
    matrix.Unknowns = LabelUnknowns(*compiled);
    matrix.Entries = CollectEntries(*compiled->System);
    matrix.Rhs = compiled->System->Rhs();
    matrix.Solution = *x;
    const std::map<const Device *, std::string> names = DeviceNames(*compiled);
    int ordinal = 0;
    for (const std::unique_ptr<Device> &device : compiled->Devices) {
        MnaSystem empty = MakeEmptySystemLike(*compiled->System);
        device->Stamp(empty, *x, TimeContext{});
        ExplainStamp stamp;
        const auto found = names.find(device.get());
        stamp.Element = found != names.end() ? found->second : std::format("device {}", ordinal);
        stamp.Entries = CollectEntries(empty);
        stamp.Rhs = empty.Rhs();
        matrix.Stamps.push_back(std::move(stamp));
        ++ordinal;
    }
    return matrix;
}

/**
 * @brief   The backward-Euler companion model of every capacitor at the first transient step, from the operating point.
 * @param[in] circuit       Compiled immutable circuit to explain.
 * @param[in] step_seconds  Length of the first transient step in seconds; must be positive.
 * @return  One companion per capacitor, in element-name order, or the reason the circuit cannot be simulated, has no
 *          operating point, or the step is not positive.
 */
std::expected<std::vector<CapacitorCompanion>, std::string> ExplainFirstStepCompanions(const Circuit &circuit,
                                                                                       const double step_seconds) {
    if (step_seconds <= 0.0) {
        return std::unexpected("The first step must be positive");
    }
    std::expected<CompiledCircuit, std::string> compiled = CircuitAccess::CloneForRun(circuit);
    if (!compiled) {
        return std::unexpected(compiled.error());
    }
    const std::expected<std::vector<double>, std::string> x =
        SolveOperatingPoint(*compiled,
                            ConvergenceOptions{},
                            "The explain view needs an operating point; the circuit may have no DC path to ground",
                            nullptr);
    if (!x) {
        return std::unexpected(x.error());
    }
    const std::vector<double> voltages = ReadNodeVoltages(*compiled, *x);
    std::vector<CapacitorCompanion> companions;
    for (const auto &[name, device] : compiled->ElementsByName) {
        const CapacitorDevice *capacitor = device->GetRoles().Capacitor;
        if (capacitor == nullptr) {
            continue;
        }
        const double voltage = VoltageAtUnknown(*compiled, voltages, capacitor->GetNodeA())
                             - VoltageAtUnknown(*compiled, voltages, capacitor->GetNodeB());
        const double conductance = capacitor->GetCapacitance() / step_seconds;
        companions.push_back({.Element = name,
                              .Capacitance = capacitor->GetCapacitance(),
                              .Voltage = voltage,
                              .Conductance = conductance,
                              .EquivalentCurrent = -conductance * voltage});
    }
    return companions;
}

} // namespace Nodalys
