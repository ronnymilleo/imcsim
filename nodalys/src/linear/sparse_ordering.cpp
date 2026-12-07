/**
 * @file    sparse_ordering.cpp
 * @brief   Fill-reducing column permutation (Minimum Degree on the symmetrized graph) for sparse LU factorization.
 */

#include "linear/sparse_ordering.h"

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <queue>
#include <utility>
#include <vector>

namespace Nodalys {

namespace {

using DegreeEntry = std::pair<int, int>;
using DegreeHeap = std::priority_queue<DegreeEntry, std::vector<DegreeEntry>, std::greater<>>;

std::vector<std::vector<int>>
BuildSymmetrizedGraph(const int size, const std::vector<int> &col_ptr, const std::vector<int> &row_indices) {
    std::vector<std::vector<int>> adjacency(static_cast<std::size_t>(size));
    for (int col = 0; col < size; ++col) {
        const int end = col_ptr[static_cast<std::size_t>(col + 1)];
        for (int idx = col_ptr[static_cast<std::size_t>(col)]; idx < end; ++idx) {
            const int row = row_indices[static_cast<std::size_t>(idx)];
            if (row >= 0 && row < size && row != col) {
                adjacency[static_cast<std::size_t>(col)].push_back(row);
                adjacency[static_cast<std::size_t>(row)].push_back(col);
            }
        }
    }
    for (std::vector<int> &neighbors : adjacency) {
        std::ranges::sort(neighbors);
        const auto unique_end = std::ranges::unique(neighbors);
        neighbors.erase(unique_end.begin(), neighbors.end());
    }
    return adjacency;
}

void MergeCliqueEdges(const int pivot,
                      const std::vector<int> &clique,
                      std::vector<std::vector<int>> &adjacency,
                      std::vector<int> &stamp,
                      int &stamp_id,
                      DegreeHeap &heap) {
    for (const int u : clique) {
        std::vector<int> &adj_u = adjacency[static_cast<std::size_t>(u)];
        std::erase(adj_u, pivot);
        ++stamp_id;
        stamp[static_cast<std::size_t>(u)] = stamp_id;
        for (const int existing : adj_u) {
            stamp[static_cast<std::size_t>(existing)] = stamp_id;
        }
        for (const int w : clique) {
            if (stamp[static_cast<std::size_t>(w)] != stamp_id) {
                adj_u.push_back(w);
                stamp[static_cast<std::size_t>(w)] = stamp_id;
            }
        }
        heap.emplace(static_cast<int>(adj_u.size()), u);
    }
}

std::vector<int> BuildInversePermutation(const std::vector<int> &perm) {
    std::vector<int> inverse(perm.size(), 0);
    for (std::size_t k = 0; k < perm.size(); ++k) {
        inverse[static_cast<std::size_t>(perm[k])] = static_cast<int>(k);
    }
    return inverse;
}

SparseSymbolic MakeIdentityOrdering(const int size, const std::uint64_t pattern_version) {
    SparseSymbolic symbolic{.Size = size,
                            .PatternVersion = pattern_version,
                            .ColPerm = std::vector<int>(static_cast<std::size_t>(size)),
                            .InvColPerm = {}};
    std::iota(symbolic.ColPerm.begin(), symbolic.ColPerm.end(), 0);
    symbolic.InvColPerm = symbolic.ColPerm;
    return symbolic;
}

} // namespace

/**
 * @brief   Computes a Minimum Degree column permutation on the symmetrized graph \f$G(A + A^T)\f$ to reduce LU fill.
 * @param[in] size             Square matrix dimension.
 * @param[in] col_ptr          CSC column pointer array of length `size + 1`.
 * @param[in] row_indices      CSC row index array.
 * @param[in] pattern_version  Pattern version token stamped into the returned symbolic record.
 * @return  Column permutation and inverse permutation bound to `pattern_version`.
 */
SparseSymbolic ComputeFillReducingOrdering(const int size,
                                           const std::vector<int> &col_ptr,
                                           const std::vector<int> &row_indices,
                                           const std::uint64_t pattern_version) {
    if (size <= 4 || col_ptr.size() != static_cast<std::size_t>(size + 1)) {
        return MakeIdentityOrdering(std::max(size, 0), pattern_version);
    }
    std::vector<std::vector<int>> adjacency = BuildSymmetrizedGraph(size, col_ptr, row_indices);
    std::vector<bool> eliminated(static_cast<std::size_t>(size), false);
    std::vector<int> stamp(static_cast<std::size_t>(size), 0);
    int stamp_id = 0;
    DegreeHeap heap;
    for (int v = 0; v < size; ++v) {
        heap.emplace(static_cast<int>(adjacency[static_cast<std::size_t>(v)].size()), v);
    }
    std::vector<int> col_perm;
    col_perm.reserve(static_cast<std::size_t>(size));
    while (static_cast<int>(col_perm.size()) < size) {
        const auto [degree, pivot] = heap.top();
        heap.pop();
        if (eliminated[static_cast<std::size_t>(pivot)]
            || degree != static_cast<int>(adjacency[static_cast<std::size_t>(pivot)].size())) {
            continue;
        }
        eliminated[static_cast<std::size_t>(pivot)] = true;
        col_perm.push_back(pivot);
        std::vector<int> clique = std::move(adjacency[static_cast<std::size_t>(pivot)]);
        adjacency[static_cast<std::size_t>(pivot)].clear();
        MergeCliqueEdges(pivot, clique, adjacency, stamp, stamp_id, heap);
    }
    return {.Size = size,
            .PatternVersion = pattern_version,
            .ColPerm = col_perm,
            .InvColPerm = BuildInversePermutation(col_perm)};
}

} // namespace Nodalys
