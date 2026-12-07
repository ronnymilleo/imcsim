/**
 * @file    sparse_lu.h
 * @brief   Gilbert-Peierls left-looking sparse LU factorization and triangular solves with reusable workspaces.
 */

#ifndef NODALYS_SPARSE_LU_H
#define NODALYS_SPARSE_LU_H

#include "linear/sparse_matrix.h"
#include "linear/sparse_ordering.h"
#include <complex>
#include <vector>

namespace Nodalys {

/**
 * @class   BasicSparseLu
 * @brief   Sparse LU factorization \f$P D_r A Q = L U\f$ for real and complex CSC matrices using partial pivoting and
 *          reusable workspaces across Newton, transient, and AC solve iterations.
 */
template <typename Scalar>
class BasicSparseLu {
public:
    BasicSparseLu() = default;

    // Factorization & Solves
    [[nodiscard]] bool Factor(const BasicSparseMatrix<Scalar> &matrix,
                              const SparseSymbolic &symbolic,
                              const std::vector<double> &row_scales,
                              double pivot_tolerance = 1e-30);
    [[nodiscard]] bool Solve(const std::vector<Scalar> &rhs, std::vector<Scalar> &solution) const;
    [[nodiscard]] bool SolveTranspose(const std::vector<Scalar> &rhs, std::vector<Scalar> &solution) const;

    // Diagnostics
    int FactorNonZeroCount() const;

private:
    int m_Size = 0;
    bool m_IsFactored = false;
    std::vector<int> m_ColPerm;
    std::vector<int> m_RowPerm;
    std::vector<int> m_PivotRow;
    std::vector<Scalar> m_UDiag;
    std::vector<int> m_LColPtr;
    std::vector<int> m_LRowIndices;
    std::vector<Scalar> m_LValues;
    std::vector<int> m_UColPtr;
    std::vector<int> m_URowIndices;
    std::vector<Scalar> m_UValues;

    // Reusable factorization workspaces
    std::vector<Scalar> m_Work;
    std::vector<int> m_VisitMark;
    int m_MarkCounter = 0;
    std::vector<int> m_DfsStack;
    std::vector<int> m_DfsEdgePos;
    std::vector<int> m_ReachPivots;
    std::vector<int> m_TouchedUnpivoted;

    void PrepareFactorStorage(int size, const SparseSymbolic &symbolic);
    void AdvanceVisitMark();
    void VisitSeedRow(int row);
    void TraverseReachable();
    void ApplyLowerReachable();
    void ExtractUpperColumn();
    [[nodiscard]] int SelectPivotRow(double pivot_tolerance) const;
    void StoreLowerAndClearUnpivoted(int step, int pivot_row, Scalar pivot_value);
    void FactorColumnStep(const BasicSparseMatrix<Scalar> &matrix, const std::vector<double> &row_scales, int step);
};

/// Double-precision real sparse LU solver alias.
using SparseLu = BasicSparseLu<double>;
/// Double-precision complex sparse LU solver alias.
using ComplexSparseLu = BasicSparseLu<std::complex<double>>;

} // namespace Nodalys

#endif // NODALYS_SPARSE_LU_H
