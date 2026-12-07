/**
 * @file    sparse_lu.cpp
 * @brief   Gilbert-Peierls left-looking sparse LU factorization and triangular solves with reusable workspaces.
 */

#include "linear/sparse_lu.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>
#include <utility>

namespace Nodalys {

namespace {

template <typename Scalar>
void ForwardSolveLower(const int size,
                       const std::vector<int> &pivot_row,
                       const std::vector<int> &l_col_ptr,
                       const std::vector<int> &l_row_indices,
                       const std::vector<Scalar> &l_values,
                       std::vector<Scalar> &w,
                       std::vector<Scalar> &u_rhs) {
    u_rhs.resize(static_cast<std::size_t>(size));
    for (int k = 0; k < size; ++k) {
        const Scalar yk = w[static_cast<std::size_t>(pivot_row[static_cast<std::size_t>(k)])];
        u_rhs[static_cast<std::size_t>(k)] = yk;
        if (yk == Scalar{0}) {
            continue;
        }
        const int end = l_col_ptr[static_cast<std::size_t>(k + 1)];
        for (int idx = l_col_ptr[static_cast<std::size_t>(k)]; idx < end; ++idx) {
            w[static_cast<std::size_t>(l_row_indices[static_cast<std::size_t>(idx)])] -=
                l_values[static_cast<std::size_t>(idx)] * yk;
        }
    }
}

template <typename Scalar>
void BackwardSolveUpper(const int size,
                        const std::vector<int> &u_col_ptr,
                        const std::vector<int> &u_row_indices,
                        const std::vector<Scalar> &u_values,
                        const std::vector<Scalar> &u_diag,
                        std::vector<Scalar> &u_rhs) {
    for (int k = size - 1; k >= 0; --k) {
        const Scalar xk = u_rhs[static_cast<std::size_t>(k)] / u_diag[static_cast<std::size_t>(k)];
        u_rhs[static_cast<std::size_t>(k)] = xk;
        if (xk == Scalar{0}) {
            continue;
        }
        const int end = u_col_ptr[static_cast<std::size_t>(k + 1)];
        for (int idx = u_col_ptr[static_cast<std::size_t>(k)]; idx < end; ++idx) {
            u_rhs[static_cast<std::size_t>(u_row_indices[static_cast<std::size_t>(idx)])] -=
                u_values[static_cast<std::size_t>(idx)] * xk;
        }
    }
}

} // namespace

/**
 * @brief   Computes the left-looking sparse LU factorization \f$P D_r A Q = L U\f$ with partial pivoting.
 * @param[in] matrix           Assembled CSC matrix \f$A\f$.
 * @param[in] symbolic         Fill-reducing column permutation \f$Q\f$ matching `matrix`.
 * @param[in] row_scales       Row equilibration scale factors \f$D_r\f$ of length `matrix.Size()`.
 * @param[in] pivot_tolerance  Minimum accepted pivot magnitude.
 * @return  True when factorization succeeded without encountering a singular pivot.
 */
template <typename Scalar>
bool BasicSparseLu<Scalar>::Factor(const BasicSparseMatrix<Scalar> &matrix,
                                   const SparseSymbolic &symbolic,
                                   const std::vector<double> &row_scales,
                                   const double pivot_tolerance) {
    const int size = matrix.Size();
    m_IsFactored = false;
    if (size == 0 || static_cast<int>(row_scales.size()) != size || matrix.IsPatternDirty()) {
        return false;
    }
    PrepareFactorStorage(size, symbolic);
    for (int k = 0; k < size; ++k) {
        FactorColumnStep(matrix, row_scales, k);
        const int pivot_row = SelectPivotRow(pivot_tolerance);
        if (pivot_row < 0) {
            for (const int row : m_TouchedUnpivoted) {
                m_Work[static_cast<std::size_t>(row)] = Scalar{0};
            }
            return false;
        }
        const Scalar pivot = m_Work[static_cast<std::size_t>(pivot_row)];
        m_RowPerm[static_cast<std::size_t>(pivot_row)] = k;
        m_PivotRow[static_cast<std::size_t>(k)] = pivot_row;
        m_UDiag[static_cast<std::size_t>(k)] = pivot;
        StoreLowerAndClearUnpivoted(k, pivot_row, pivot);
        m_LColPtr[static_cast<std::size_t>(k + 1)] = static_cast<int>(m_LRowIndices.size());
    }
    m_IsFactored = true;
    return true;
}

/**
 * @brief   Solves \f$(D_r A) x = \text{rhs}\f$ using the cached \f$L\f$ and \f$U\f$ factors.
 * @param[in]  rhs       Row-equilibrated right-hand side vector.
 * @param[out] solution  Computed solution vector.
 * @return  True when factored and dimensions match.
 */
template <typename Scalar>
bool BasicSparseLu<Scalar>::Solve(const std::vector<Scalar> &rhs, std::vector<Scalar> &solution) const {
    if (!m_IsFactored || static_cast<int>(rhs.size()) != m_Size) {
        return false;
    }
    std::vector<Scalar> w = rhs;
    std::vector<Scalar> u_rhs;
    ForwardSolveLower(m_Size, m_PivotRow, m_LColPtr, m_LRowIndices, m_LValues, w, u_rhs);
    BackwardSolveUpper(m_Size, m_UColPtr, m_URowIndices, m_UValues, m_UDiag, u_rhs);
    solution.assign(static_cast<std::size_t>(m_Size), Scalar{0});
    for (int k = 0; k < m_Size; ++k) {
        solution[static_cast<std::size_t>(m_ColPerm[static_cast<std::size_t>(k)])] = u_rhs[static_cast<std::size_t>(k)];
    }
    return true;
}

/**
 * @brief   Solves the transposed system \f$(D_r A)^T y = \text{rhs}\f$ using the cached \f$L\f$ and \f$U\f$ factors.
 * @param[in]  rhs       Right-hand side vector.
 * @param[out] solution  Computed transposed solution vector \f$y\f$.
 * @return  True when factored and dimensions match.
 */
template <typename Scalar>
bool BasicSparseLu<Scalar>::SolveTranspose(const std::vector<Scalar> &rhs, std::vector<Scalar> &solution) const {
    if (!m_IsFactored || static_cast<int>(rhs.size()) != m_Size) {
        return false;
    }
    std::vector<Scalar> z(static_cast<std::size_t>(m_Size), Scalar{0});
    for (int k = 0; k < m_Size; ++k) {
        Scalar sum = rhs[static_cast<std::size_t>(m_ColPerm[static_cast<std::size_t>(k)])];
        const int end = m_UColPtr[static_cast<std::size_t>(k + 1)];
        for (int idx = m_UColPtr[static_cast<std::size_t>(k)]; idx < end; ++idx) {
            sum -= m_UValues[static_cast<std::size_t>(idx)]
                 * z[static_cast<std::size_t>(m_URowIndices[static_cast<std::size_t>(idx)])];
        }
        z[static_cast<std::size_t>(k)] = sum / m_UDiag[static_cast<std::size_t>(k)];
    }
    solution.assign(static_cast<std::size_t>(m_Size), Scalar{0});
    for (int k = m_Size - 1; k >= 0; --k) {
        Scalar sum = z[static_cast<std::size_t>(k)];
        const int end = m_LColPtr[static_cast<std::size_t>(k + 1)];
        for (int idx = m_LColPtr[static_cast<std::size_t>(k)]; idx < end; ++idx) {
            sum -= m_LValues[static_cast<std::size_t>(idx)]
                 * solution[static_cast<std::size_t>(m_LRowIndices[static_cast<std::size_t>(idx)])];
        }
        solution[static_cast<std::size_t>(m_PivotRow[static_cast<std::size_t>(k)])] = sum;
    }
    return true;
}

/**
 * @brief   Returns total stored entries in \f$L\f$ (off-diagonal) and \f$U\f$ (diagonal plus upper entries).
 * @return  Combined factor non-zero count.
 */
template <typename Scalar>
int BasicSparseLu<Scalar>::FactorNonZeroCount() const {
    return static_cast<int>(m_LValues.size() + m_UValues.size() + m_UDiag.size());
}

template <typename Scalar>
void BasicSparseLu<Scalar>::PrepareFactorStorage(const int size, const SparseSymbolic &symbolic) {
    m_Size = size;
    if (static_cast<int>(symbolic.ColPerm.size()) == size) {
        m_ColPerm = symbolic.ColPerm;
    } else {
        m_ColPerm.resize(static_cast<std::size_t>(size));
        std::iota(m_ColPerm.begin(), m_ColPerm.end(), 0);
    }
    m_RowPerm.assign(static_cast<std::size_t>(size), -1);
    m_PivotRow.assign(static_cast<std::size_t>(size), -1);
    m_UDiag.assign(static_cast<std::size_t>(size), Scalar{0});
    m_LColPtr.assign(static_cast<std::size_t>(size + 1), 0);
    m_UColPtr.assign(static_cast<std::size_t>(size + 1), 0);
    m_LRowIndices.clear();
    m_LValues.clear();
    m_URowIndices.clear();
    m_UValues.clear();
    m_Work.assign(static_cast<std::size_t>(size), Scalar{0});
    m_VisitMark.assign(static_cast<std::size_t>(size), 0);
    m_MarkCounter = 0;
}

template <typename Scalar>
void BasicSparseLu<Scalar>::AdvanceVisitMark() {
    if (m_MarkCounter >= std::numeric_limits<int>::max() - 1) {
        std::ranges::fill(m_VisitMark, 0);
        m_MarkCounter = 0;
    }
    ++m_MarkCounter;
}

template <typename Scalar>
void BasicSparseLu<Scalar>::VisitSeedRow(const int row) {
    if (m_VisitMark[static_cast<std::size_t>(row)] == m_MarkCounter) {
        return;
    }
    m_VisitMark[static_cast<std::size_t>(row)] = m_MarkCounter;
    const int pivot_col = m_RowPerm[static_cast<std::size_t>(row)];
    if (pivot_col < 0) {
        m_TouchedUnpivoted.push_back(row);
    } else {
        m_DfsStack.push_back(pivot_col);
        m_DfsEdgePos.push_back(m_LColPtr[static_cast<std::size_t>(pivot_col)]);
    }
}

template <typename Scalar>
void BasicSparseLu<Scalar>::TraverseReachable() {
    while (!m_DfsStack.empty()) {
        const int col = m_DfsStack.back();
        const int end = m_LColPtr[static_cast<std::size_t>(col + 1)];
        int &pos = m_DfsEdgePos.back();
        if (pos >= end) {
            m_DfsStack.pop_back();
            m_DfsEdgePos.pop_back();
            m_ReachPivots.push_back(col);
            continue;
        }
        const int next_row = m_LRowIndices[static_cast<std::size_t>(pos++)];
        VisitSeedRow(next_row);
    }
}

template <typename Scalar>
void BasicSparseLu<Scalar>::ApplyLowerReachable() {
    for (const int col : m_ReachPivots) {
        const Scalar xj = m_Work[static_cast<std::size_t>(m_PivotRow[static_cast<std::size_t>(col)])];
        if (xj == Scalar{0}) {
            continue;
        }
        const int end = m_LColPtr[static_cast<std::size_t>(col + 1)];
        for (int idx = m_LColPtr[static_cast<std::size_t>(col)]; idx < end; ++idx) {
            m_Work[static_cast<std::size_t>(m_LRowIndices[static_cast<std::size_t>(idx)])] -=
                m_LValues[static_cast<std::size_t>(idx)] * xj;
        }
    }
}

template <typename Scalar>
void BasicSparseLu<Scalar>::ExtractUpperColumn() {
    for (const int col : m_ReachPivots) {
        const int row = m_PivotRow[static_cast<std::size_t>(col)];
        const Scalar val = m_Work[static_cast<std::size_t>(row)];
        m_Work[static_cast<std::size_t>(row)] = Scalar{0};
        if (val != Scalar{0}) {
            m_URowIndices.push_back(col);
            m_UValues.push_back(val);
        }
    }
}

template <typename Scalar>
int BasicSparseLu<Scalar>::SelectPivotRow(const double pivot_tolerance) const {
    int best_row = -1;
    double best_mag = -1.0;
    for (const int row : m_TouchedUnpivoted) {
        const double mag = std::abs(m_Work[static_cast<std::size_t>(row)]);
        if (std::isfinite(mag) && mag > best_mag) {
            best_mag = mag;
            best_row = row;
        }
    }
    if (best_row < 0 || !std::isfinite(best_mag) || best_mag <= pivot_tolerance) {
        return -1;
    }
    return best_row;
}

template <typename Scalar>
void BasicSparseLu<Scalar>::StoreLowerAndClearUnpivoted(const int /*step*/,
                                                        const int pivot_row,
                                                        const Scalar pivot_value) {
    for (const int row : m_TouchedUnpivoted) {
        const Scalar val = m_Work[static_cast<std::size_t>(row)];
        m_Work[static_cast<std::size_t>(row)] = Scalar{0};
        if (row != pivot_row && val != Scalar{0}) {
            m_LRowIndices.push_back(row);
            m_LValues.push_back(val / pivot_value);
        }
    }
}

template <typename Scalar>
void BasicSparseLu<Scalar>::FactorColumnStep(const BasicSparseMatrix<Scalar> &matrix,
                                             const std::vector<double> &row_scales,
                                             const int step) {
    AdvanceVisitMark();
    m_DfsStack.clear();
    m_DfsEdgePos.clear();
    m_ReachPivots.clear();
    m_TouchedUnpivoted.clear();

    const int orig_col = m_ColPerm[static_cast<std::size_t>(step)];
    const std::vector<int> &col_ptr = matrix.ColPtr();
    const std::vector<int> &row_indices = matrix.RowIndices();
    const std::vector<Scalar> &values = matrix.Values();
    const int start = col_ptr[static_cast<std::size_t>(orig_col)];
    const int end = col_ptr[static_cast<std::size_t>(orig_col + 1)];
    for (int idx = start; idx < end; ++idx) {
        const int row = row_indices[static_cast<std::size_t>(idx)];
        m_Work[static_cast<std::size_t>(row)] +=
            values[static_cast<std::size_t>(idx)] * row_scales[static_cast<std::size_t>(row)];
    }
    for (int idx = start; idx < end; ++idx) {
        VisitSeedRow(row_indices[static_cast<std::size_t>(idx)]);
        TraverseReachable();
    }
    std::ranges::reverse(m_ReachPivots);
    ApplyLowerReachable();
    ExtractUpperColumn();
    m_UColPtr[static_cast<std::size_t>(step + 1)] = static_cast<int>(m_URowIndices.size());
}

template class BasicSparseLu<double>;
template class BasicSparseLu<std::complex<double>>;

} // namespace Nodalys
