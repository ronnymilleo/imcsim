/**
 * @file    sparse_ordering.h
 * @brief   Fill-reducing column permutation (Minimum Degree on the symmetrized graph) for sparse LU factorization.
 */

#ifndef NODALYS_SPARSE_ORDERING_H
#define NODALYS_SPARSE_ORDERING_H

#include <cstdint>
#include <vector>

namespace Nodalys {

/**
 * @struct  SparseSymbolic
 * @brief   Cached fill-reducing column ordering tied to a specific matrix sparsity pattern version.
 */
struct SparseSymbolic {
    int Size = 0;                     ///< Matrix dimension for which this ordering was built.
    std::uint64_t PatternVersion = 0; ///< Pattern version token matching `BasicSparseMatrix::PatternVersion()`.
    std::vector<int> ColPerm;         ///< Column permutation mapping elimination step `k` to original column.
    std::vector<int> InvColPerm;      ///< Inverse permutation mapping original column to step `k`.
};

// Symbolic ordering
[[nodiscard]] SparseSymbolic ComputeFillReducingOrdering(int size,
                                                         const std::vector<int> &col_ptr,
                                                         const std::vector<int> &row_indices,
                                                         std::uint64_t pattern_version);

} // namespace Nodalys

#endif // NODALYS_SPARSE_ORDERING_H
