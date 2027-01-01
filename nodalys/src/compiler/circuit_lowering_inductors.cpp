/**
 * @file    circuit_lowering_inductors.cpp
 * @brief   Lowers inductors and mutual-inductance couplings into standalone or N-winding MNA devices.
 */

#include "compiler/circuit_compiler.h"

#include "devices/passive/mutual_inductor_device.h"
#include "devices/passive/passive_devices.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <map>
#include <memory>
#include <numeric>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Nodalys {

namespace {

/// Diagonal pivot tolerance below which a symmetric Schur complement pivot is treated as zero-rank.
constexpr double PSD_TOLERANCE = 1e-12;
/// Maximum off-diagonal magnitude allowed once every remaining diagonal entry is at or below `PSD_TOLERANCE`.
constexpr double OFF_DIAGONAL_TOLERANCE = 1e-9;

using InductorPair = std::pair<std::size_t, std::size_t>;
using InductorIndexMap = std::map<std::string, std::size_t, CaseInsensitiveLess>;

struct PairCoupling {
    double CouplingK = 0.0;
    std::string SourceName;
};

struct CoupledMatrices {
    std::vector<double> Coupling;
    std::vector<double> Inductance;
    std::vector<std::string> InductorNames;
    std::vector<std::string> CouplingNames;
};

class DisjointSet {
public:
    explicit DisjointSet(const std::size_t count) : m_Parent(count) {
        std::iota(m_Parent.begin(), m_Parent.end(), std::size_t{0});
    }

    std::size_t Find(std::size_t node) {
        while (m_Parent[node] != node) {
            m_Parent[node] = m_Parent[m_Parent[node]];
            node = m_Parent[node];
        }
        return node;
    }

    void Unite(const std::size_t left, const std::size_t right) {
        const std::size_t root_left = Find(left);
        const std::size_t root_right = Find(right);
        if (root_left != root_right) {
            m_Parent[root_right] = root_left;
        }
    }

private:
    std::vector<std::size_t> m_Parent;
};

using PairCouplingMap = std::map<InductorPair, PairCoupling>;

void SwapSymmetricRowsAndCols(std::vector<double> &matrix,
                              const std::size_t n,
                              const std::size_t first,
                              const std::size_t second) {
    if (first == second) {
        return;
    }
    for (std::size_t col = 0; col < n; ++col) {
        std::swap(matrix[first * n + col], matrix[second * n + col]);
    }
    for (std::size_t row = 0; row < n; ++row) {
        std::swap(matrix[row * n + first], matrix[row * n + second]);
    }
}

bool HasInvalidZeroPivotRemainder(const std::vector<double> &matrix, const std::size_t n, const std::size_t start) {
    for (std::size_t row = start; row < n; ++row) {
        for (std::size_t col = row + 1; col < n; ++col) {
            if (std::fabs(matrix[row * n + col]) > OFF_DIAGONAL_TOLERANCE) {
                return true;
            }
        }
    }
    return false;
}

/**
 * @brief   Verifies that a symmetric \f$N \times N\f$ matrix is positive semidefinite via complete-pivoted Cholesky.
 */
bool IsMatrixPositiveSemidefinite(std::vector<double> matrix, const std::size_t n) {
    for (std::size_t pivot_idx = 0; pivot_idx < n; ++pivot_idx) {
        std::size_t best_idx = pivot_idx;
        double max_diag = matrix[pivot_idx * n + pivot_idx];
        for (std::size_t i = pivot_idx; i < n; ++i) {
            const double diag = matrix[i * n + i];
            if (diag < -PSD_TOLERANCE) {
                return false;
            }
            if (diag > max_diag) {
                max_diag = diag;
                best_idx = i;
            }
        }
        if (max_diag <= PSD_TOLERANCE) {
            return !HasInvalidZeroPivotRemainder(matrix, n, pivot_idx);
        }
        SwapSymmetricRowsAndCols(matrix, n, pivot_idx, best_idx);
        const double pivot = matrix[pivot_idx * n + pivot_idx];
        for (std::size_t row = pivot_idx + 1; row < n; ++row) {
            const double factor = matrix[row * n + pivot_idx] / pivot;
            for (std::size_t col = row; col < n; ++col) {
                const double updated = matrix[row * n + col] - factor * matrix[col * n + pivot_idx];
                matrix[row * n + col] = updated;
                matrix[col * n + row] = updated;
            }
        }
    }
    return true;
}

std::string JoinNames(const std::vector<std::string> &names) {
    std::string joined;
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i > 0) {
            joined += ", ";
        }
        joined += names[i];
    }
    return joined;
}

std::vector<std::vector<std::size_t>> GroupConnectedComponents(const std::size_t count, DisjointSet &dsu) {
    std::vector<std::vector<std::size_t>> components;
    std::map<std::size_t, std::size_t> root_to_group;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t root = dsu.Find(i);
        const auto [it, inserted] = root_to_group.try_emplace(root, components.size());
        if (inserted) {
            components.emplace_back();
        }
        components[it->second].push_back(i);
    }
    return components;
}

bool ResolveStatementInductors(const MutualInductanceSpec &coupling,
                               const InductorIndexMap &inductor_indices,
                               const DevicesByName &elements_by_name,
                               std::vector<std::size_t> &resolved_indices,
                               std::vector<std::string> &errors) {
    std::set<std::size_t> seen_in_statement;
    for (const std::string &inductor_name : coupling.Inductors) {
        const auto found = inductor_indices.find(inductor_name);
        if (found == inductor_indices.end()) {
            if (elements_by_name.contains(inductor_name)) {
                errors.push_back(std::format("{}: '{}' is not an inductor", coupling.Name, inductor_name));
            } else {
                errors.push_back(std::format("{}: unknown inductor '{}'", coupling.Name, inductor_name));
            }
            return false;
        }
        if (!seen_in_statement.insert(found->second).second) {
            errors.push_back(
                std::format("{}: duplicate inductor '{}' in coupling statement", coupling.Name, inductor_name));
            return false;
        }
        resolved_indices.push_back(found->second);
    }
    return true;
}

void RegisterCouplingPairs(const MutualInductanceSpec &coupling,
                           const std::vector<std::size_t> &resolved_indices,
                           const std::vector<InductorSpec> &specs,
                           PairCouplingMap &pair_couplings,
                           DisjointSet &dsu,
                           std::vector<std::string> &errors) {
    for (std::size_t i = 0; i < resolved_indices.size(); ++i) {
        for (std::size_t j = i + 1; j < resolved_indices.size(); ++j) {
            const auto [u, v] = std::minmax(resolved_indices[i], resolved_indices[j]);
            const auto [it, inserted] =
                pair_couplings.try_emplace({u, v},
                                           PairCoupling{.CouplingK = coupling.CouplingK, .SourceName = coupling.Name});
            if (!inserted) {
                errors.push_back(std::format("{}: pair ({}, {}) is already coupled by {}",
                                             coupling.Name,
                                             specs[u].Name,
                                             specs[v].Name,
                                             it->second.SourceName));
                continue;
            }
            dsu.Unite(u, v);
        }
    }
}

void CollectCouplings(const std::vector<MutualInductanceSpec> &couplings,
                      const InductorIndexMap &inductor_indices,
                      const DevicesByName &elements_by_name,
                      const std::vector<InductorSpec> &specs,
                      PairCouplingMap &pair_couplings,
                      DisjointSet &dsu,
                      std::vector<std::string> &errors) {
    for (const MutualInductanceSpec &coupling : couplings) {
        if (coupling.Inductors.size() < 2) {
            errors.push_back(std::format("{}: mutual inductance requires at least 2 inductors", coupling.Name));
            continue;
        }
        if (!std::isfinite(coupling.CouplingK) || std::fabs(coupling.CouplingK) > 1.0) {
            errors.push_back(std::format("{}: coupling factor {} must be finite and satisfy |k| <= 1",
                                         coupling.Name,
                                         coupling.CouplingK));
            continue;
        }
        std::vector<std::size_t> resolved_indices;
        if (ResolveStatementInductors(coupling, inductor_indices, elements_by_name, resolved_indices, errors)) {
            RegisterCouplingPairs(coupling, resolved_indices, specs, pair_couplings, dsu, errors);
        }
    }
}

bool PopulateMutualEntries(const std::vector<std::size_t> &component,
                           const std::vector<InductorSpec> &specs,
                           const PairCouplingMap &pair_couplings,
                           CoupledMatrices &matrices) {
    const std::size_t n = component.size();
    for (std::size_t row = 0; row < n; ++row) {
        for (std::size_t col = row + 1; col < n; ++col) {
            const auto found = pair_couplings.find(std::minmax(component[row], component[col]));
            if (found == pair_couplings.end()) {
                continue;
            }
            if (!std::ranges::contains(matrices.CouplingNames, found->second.SourceName)) {
                matrices.CouplingNames.push_back(found->second.SourceName);
            }
            const double k = found->second.CouplingK;
            const double mutual = k * std::sqrt(specs[component[row]].Inductance * specs[component[col]].Inductance);
            matrices.Coupling[row * n + col] = k;
            matrices.Coupling[col * n + row] = k;
            matrices.Inductance[row * n + col] = mutual;
            matrices.Inductance[col * n + row] = mutual;
        }
    }
    return true;
}

bool BuildCoupledMatrices(const std::vector<std::size_t> &component,
                          const std::vector<InductorSpec> &specs,
                          const PairCouplingMap &pair_couplings,
                          CoupledMatrices &matrices,
                          std::vector<std::string> &errors) {
    const std::size_t n = component.size();
    matrices.Coupling.assign(n * n, 0.0);
    matrices.Inductance.assign(n * n, 0.0);
    matrices.InductorNames.reserve(n);
    bool valid_inductance = true;
    for (std::size_t row = 0; row < n; ++row) {
        const InductorSpec &spec = specs[component[row]];
        if (!std::isfinite(spec.Inductance) || spec.Inductance <= 0.0) {
            errors.push_back(std::format("{}: coupled inductor inductance must be positive", spec.Name));
            valid_inductance = false;
        }
        matrices.InductorNames.push_back(spec.Name);
        matrices.Coupling[row * n + row] = 1.0;
        matrices.Inductance[row * n + row] = spec.Inductance;
    }
    if (!valid_inductance || !PopulateMutualEntries(component, specs, pair_couplings, matrices)) {
        return false;
    }
    if (!IsMatrixPositiveSemidefinite(matrices.Coupling, n)) {
        errors.push_back(std::format("{}: coupling matrix for inductors ({}) is not positive semidefinite",
                                     JoinNames(matrices.CouplingNames),
                                     JoinNames(matrices.InductorNames)));
        return false;
    }
    return true;
}

} // namespace

void CircuitCompiler::Lower(const InductorSpec &spec) {
    const std::size_t index = m_Inductors.size();
    if (!m_InductorIndices.try_emplace(spec.Name, index).second) {
        m_Errors.push_back(std::format("{}: another inductor of the circuit has the same name", spec.Name));
        return;
    }
    const std::size_t current_index = m_Compiled.Currents.size();
    m_Compiled.Currents.push_back({spec.Name, {}});
    m_Inductors.push_back({.Spec = spec, .CurrentIndex = current_index});
}

void CircuitCompiler::Lower(const MutualInductanceSpec &spec) {
    m_MutualCouplings.push_back(spec);
}

void CircuitCompiler::EmitStandaloneInductor(const PendingInductor &inductor) {
    const bool has_ic = (inductor.Spec.InitialCurrent != 0.0);
    if (has_ic) {
        m_Compiled.HasInitialConditions = true;
    }
    Device *dev = AddDevice(std::make_unique<InductorDevice>(MapNode(inductor.Spec.N1),
                                                             MapNode(inductor.Spec.N2),
                                                             AllocateInductorBranch(),
                                                             inductor.Spec.Inductance,
                                                             inductor.Spec.InitialCurrent,
                                                             has_ic));
    m_Compiled.ElementsByName[inductor.Spec.Name] = dev;
    m_Compiled.Currents[inductor.CurrentIndex].Contributions = {{dev, 0}};
}

void CircuitCompiler::EmitCoupledInductor(const std::vector<std::size_t> &component,
                                          std::vector<double> inductance_matrix) {
    std::vector<MutualWinding> windings;
    windings.reserve(component.size());
    for (const std::size_t idx : component) {
        const InductorSpec &spec = m_Inductors[idx].Spec;
        const bool has_ic = (spec.InitialCurrent != 0.0);
        if (has_ic) {
            m_Compiled.HasInitialConditions = true;
        }
        windings.push_back({.NodeA = MapNode(spec.N1),
                            .NodeB = MapNode(spec.N2),
                            .Branch = AllocateInductorBranch(),
                            .InitialCurrent = spec.InitialCurrent,
                            .HasInitial = has_ic});
    }

    Device *dev = AddDevice(std::make_unique<MutualInductorDevice>(std::move(windings), std::move(inductance_matrix)));
    for (std::size_t row = 0; row < component.size(); ++row) {
        const PendingInductor &ind = m_Inductors[component[row]];
        m_Compiled.ElementsByName[ind.Spec.Name] = dev;
        m_Compiled.Currents[ind.CurrentIndex].Contributions = {{dev, static_cast<int>(row)}};
    }
}

void CircuitCompiler::BuildInductors() {
    if (m_Inductors.empty() && m_MutualCouplings.empty()) {
        return;
    }
    std::vector<InductorSpec> specs;
    specs.reserve(m_Inductors.size());
    for (const PendingInductor &ind : m_Inductors) {
        specs.push_back(ind.Spec);
    }
    PairCouplingMap pair_couplings;
    DisjointSet dsu(m_Inductors.size());
    CollectCouplings(m_MutualCouplings,
                     m_InductorIndices,
                     m_Compiled.ElementsByName,
                     specs,
                     pair_couplings,
                     dsu,
                     m_Errors);
    if (m_Errors.empty()) {
        for (const std::vector<std::size_t> &component : GroupConnectedComponents(m_Inductors.size(), dsu)) {
            if (component.size() == 1) {
                EmitStandaloneInductor(m_Inductors[component.front()]);
                continue;
            }
            CoupledMatrices matrices;
            if (!BuildCoupledMatrices(component, specs, pair_couplings, matrices, m_Errors)) {
                continue;
            }
            EmitCoupledInductor(component, std::move(matrices.Inductance));
        }
    }
    m_Inductors.clear();
    m_InductorIndices.clear();
    m_MutualCouplings.clear();
}

} // namespace Nodalys
