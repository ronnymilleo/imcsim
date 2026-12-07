/**
 * @file    sparse_matrix.cpp
 * @brief   Compressed sparse column (CSC) matrix with incremental pattern locking for MNA assembly and solves.
 */

#include "linear/sparse_matrix.h"

#include <algorithm>
#include <cstddef>
#include <utility>

namespace Nodalys {

namespace {

template <typename Scalar>
std::vector<Scalar> MultiplyColumnRange(const int size,
                                        const std::vector<int> &col_ptr,
                                        const std::vector<int> &row_indices,
                                        const std::vector<Scalar> &values,
                                        const std::vector<Scalar> &x) {
    std::vector<Scalar> y(static_cast<std::size_t>(size), Scalar{0});
    for (int col = 0; col < size; ++col) {
        const Scalar x_col = x[static_cast<std::size_t>(col)];
        if (x_col == Scalar{0}) {
            continue;
        }
        const int end = col_ptr[static_cast<std::size_t>(col + 1)];
        for (int idx = col_ptr[static_cast<std::size_t>(col)]; idx < end; ++idx) {
            y[static_cast<std::size_t>(row_indices[static_cast<std::size_t>(idx)])] +=
                values[static_cast<std::size_t>(idx)] * x_col;
        }
    }
    return y;
}

template <typename Scalar>
std::vector<Scalar> MultiplyTransposeColumnRange(const int size,
                                                 const std::vector<int> &col_ptr,
                                                 const std::vector<int> &row_indices,
                                                 const std::vector<Scalar> &values,
                                                 const std::vector<Scalar> &x) {
    std::vector<Scalar> y(static_cast<std::size_t>(size), Scalar{0});
    for (int col = 0; col < size; ++col) {
        Scalar sum{0};
        const int end = col_ptr[static_cast<std::size_t>(col + 1)];
        for (int idx = col_ptr[static_cast<std::size_t>(col)]; idx < end; ++idx) {
            sum += values[static_cast<std::size_t>(idx)]
                 * x[static_cast<std::size_t>(row_indices[static_cast<std::size_t>(idx)])];
        }
        y[static_cast<std::size_t>(col)] = sum;
    }
    return y;
}

} // namespace

/**
 * @brief   Constructs a sparse square matrix of dimension `size`.
 * @param[in] size  Number of rows and columns.
 */
template <typename Scalar>
BasicSparseMatrix<Scalar>::BasicSparseMatrix(const int size) {
    Reset(size);
}

/**
 * @brief   Resizes the matrix, discarding any previously locked CSC sparsity pattern.
 * @param[in] size  New row and column dimension.
 */
template <typename Scalar>
void BasicSparseMatrix<Scalar>::Reset(const int size) {
    m_Size = std::max(size, 0);
    m_ColPtr.assign(static_cast<std::size_t>(m_Size + 1), 0);
    m_RowIndices.clear();
    m_Values.clear();
    m_PendingTriplets.clear();
    m_IsPatternDirty = false;
    ++m_PatternVersion;
}

/**
 * @brief   Zeros all stored values while keeping the assembled CSC sparsity pattern and pattern version intact.
 */
template <typename Scalar>
void BasicSparseMatrix<Scalar>::ZeroValues() {
    std::ranges::fill(m_Values, Scalar{0});
    m_PendingTriplets.clear();
}

/**
 * @brief   Accumulates `value` into `(row, col)`, using direct binary search in CSC once assembled or buffering a
 *          triplet when a new coordinate appears.
 * @param[in] row    Zero-based row index (ignored when out of bounds).
 * @param[in] col    Zero-based column index (ignored when out of bounds).
 * @param[in] value  Scalar contribution (exact zero is ignored).
 */
template <typename Scalar>
void BasicSparseMatrix<Scalar>::Add(const int row, const int col, const Scalar value) {
    if (row < 0 || col < 0 || row >= m_Size || col >= m_Size || value == Scalar{0}) {
        return;
    }
    if (!m_IsPatternDirty && !m_RowIndices.empty()) {
        const int slot = FindSlot(row, col);
        if (slot >= 0) {
            m_Values[static_cast<std::size_t>(slot)] += value;
            return;
        }
    }
    m_PendingTriplets.push_back({.Row = row, .Col = col, .Value = value});
    m_IsPatternDirty = true;
}

/**
 * @brief   Finalizes sorted Compressed Sparse Column storage, merging any pending triplets and advancing the pattern
 *          version if the sparsity structure changed.
 */
template <typename Scalar>
void BasicSparseMatrix<Scalar>::Assemble() {
    if (!m_IsPatternDirty) {
        return;
    }
    std::vector<Triplet> triplets;
    CollectSortedTriplets(triplets);
    BuildCscFromSorted(triplets);
    m_PendingTriplets.clear();
    m_IsPatternDirty = false;
    ++m_PatternVersion;
}

/**
 * @brief   Returns the square dimension of the matrix.
 * @return  Number of rows (and columns).
 */
template <typename Scalar>
int BasicSparseMatrix<Scalar>::Size() const {
    return m_Size;
}

/**
 * @brief   Returns the number of structurally stored CSC slots.
 * @return  Number of entries in `RowIndices()`.
 */
template <typename Scalar>
int BasicSparseMatrix<Scalar>::NonZeroCount() const {
    return static_cast<int>(m_RowIndices.size());
}

/**
 * @brief   Returns a monotonically increasing version token that changes only when the CSC sparsity pattern changes.
 * @return  Current pattern version identifier.
 */
template <typename Scalar>
std::uint64_t BasicSparseMatrix<Scalar>::PatternVersion() const {
    return m_PatternVersion;
}

/**
 * @brief   Reports whether buffered triplets require re-assembly into CSC form.
 * @return  True when `Assemble()` must run before accessing CSC arrays.
 */
template <typename Scalar>
bool BasicSparseMatrix<Scalar>::IsPatternDirty() const {
    return m_IsPatternDirty;
}

/**
 * @brief   Returns the CSC column pointer array of length `Size() + 1`.
 * @return  Const reference to column start offsets.
 */
template <typename Scalar>
const std::vector<int> &BasicSparseMatrix<Scalar>::ColPtr() const {
    return m_ColPtr;
}

/**
 * @brief   Returns the CSC row index array matching `Values()`.
 * @return  Const reference to sorted row indices within each column.
 */
template <typename Scalar>
const std::vector<int> &BasicSparseMatrix<Scalar>::RowIndices() const {
    return m_RowIndices;
}

/**
 * @brief   Returns the CSC numerical value array.
 * @return  Const reference to non-zero slot values.
 */
template <typename Scalar>
const std::vector<Scalar> &BasicSparseMatrix<Scalar>::Values() const {
    return m_Values;
}

/**
 * @brief   Returns entry `(row, col)`, including any pending unassembled contributions.
 * @param[in] row  Zero-based row index.
 * @param[in] col  Zero-based column index.
 * @return  Accumulated value, or zero when absent or out of bounds.
 */
template <typename Scalar>
Scalar BasicSparseMatrix<Scalar>::Entry(const int row, const int col) const {
    if (row < 0 || col < 0 || row >= m_Size || col >= m_Size) {
        return Scalar{0};
    }
    Scalar total{0};
    const int slot = FindSlot(row, col);
    if (slot >= 0) {
        total += m_Values[static_cast<std::size_t>(slot)];
    }
    for (const Triplet &triplet : m_PendingTriplets) {
        if (triplet.Row == row && triplet.Col == col) {
            total += triplet.Value;
        }
    }
    return total;
}

/**
 * @brief   Invokes `callback(row, col, value)` for every non-zero entry in deterministic row-major order.
 * @param[in] callback  Visitor invoked on each entry whose value is non-zero.
 */
template <typename Scalar>
void BasicSparseMatrix<Scalar>::ForEachNonZeroRowMajor(const std::function<void(int, int, Scalar)> &callback) const {
    std::vector<Triplet> all_entries;
    CollectSortedTriplets(all_entries);
    std::ranges::sort(all_entries, [](const Triplet &a, const Triplet &b) {
        return a.Row != b.Row ? a.Row < b.Row : a.Col < b.Col;
    });
    std::size_t index = 0;
    while (index < all_entries.size()) {
        const int row = all_entries[index].Row;
        const int col = all_entries[index].Col;
        Scalar sum{0};
        while (index < all_entries.size() && all_entries[index].Row == row && all_entries[index].Col == col) {
            sum += all_entries[index].Value;
            ++index;
        }
        if (sum != Scalar{0}) {
            callback(row, col, sum);
        }
    }
}

/**
 * @brief   Computes the sparse matrix-vector product \f$y = A \cdot x\f$.
 * @param[in] x  Input vector of length `Size()`.
 * @return  Result vector of length `Size()`.
 */
template <typename Scalar>
std::vector<Scalar> BasicSparseMatrix<Scalar>::Multiply(const std::vector<Scalar> &x) const {
    if (static_cast<int>(x.size()) != m_Size) {
        return {};
    }
    std::vector<Scalar> y = MultiplyColumnRange(m_Size, m_ColPtr, m_RowIndices, m_Values, x);
    for (const Triplet &triplet : m_PendingTriplets) {
        y[static_cast<std::size_t>(triplet.Row)] += triplet.Value * x[static_cast<std::size_t>(triplet.Col)];
    }
    return y;
}

/**
 * @brief   Computes the transposed sparse matrix-vector product \f$y = A^T \cdot x\f$.
 * @param[in] x  Input vector of length `Size()`.
 * @return  Result vector of length `Size()`.
 */
template <typename Scalar>
std::vector<Scalar> BasicSparseMatrix<Scalar>::MultiplyTranspose(const std::vector<Scalar> &x) const {
    if (static_cast<int>(x.size()) != m_Size) {
        return {};
    }
    std::vector<Scalar> y = MultiplyTransposeColumnRange(m_Size, m_ColPtr, m_RowIndices, m_Values, x);
    for (const Triplet &triplet : m_PendingTriplets) {
        y[static_cast<std::size_t>(triplet.Col)] += triplet.Value * x[static_cast<std::size_t>(triplet.Row)];
    }
    return y;
}

template <typename Scalar>
int BasicSparseMatrix<Scalar>::FindSlot(const int row, const int col) const {
    if (col < 0 || col + 1 >= static_cast<int>(m_ColPtr.size())) {
        return -1;
    }
    const auto begin = m_RowIndices.begin() + m_ColPtr[static_cast<std::size_t>(col)];
    const auto end = m_RowIndices.begin() + m_ColPtr[static_cast<std::size_t>(col + 1)];
    const auto it = std::lower_bound(begin, end, row);
    if (it != end && *it == row) {
        return static_cast<int>(it - m_RowIndices.begin());
    }
    return -1;
}

template <typename Scalar>
void BasicSparseMatrix<Scalar>::CollectSortedTriplets(std::vector<Triplet> &triplets) const {
    triplets.clear();
    triplets.reserve(m_RowIndices.size() + m_PendingTriplets.size());
    for (int col = 0; col < m_Size; ++col) {
        const int end = m_ColPtr[static_cast<std::size_t>(col + 1)];
        for (int idx = m_ColPtr[static_cast<std::size_t>(col)]; idx < end; ++idx) {
            triplets.push_back({.Row = m_RowIndices[static_cast<std::size_t>(idx)],
                                .Col = col,
                                .Value = m_Values[static_cast<std::size_t>(idx)]});
        }
    }
    triplets.insert(triplets.end(), m_PendingTriplets.begin(), m_PendingTriplets.end());
    std::ranges::sort(triplets, [](const Triplet &a, const Triplet &b) {
        return a.Col != b.Col ? a.Col < b.Col : a.Row < b.Row;
    });
}

template <typename Scalar>
void BasicSparseMatrix<Scalar>::BuildCscFromSorted(const std::vector<Triplet> &sorted_triplets) {
    m_ColPtr.assign(static_cast<std::size_t>(m_Size + 1), 0);
    m_RowIndices.clear();
    m_Values.clear();
    m_RowIndices.reserve(sorted_triplets.size());
    m_Values.reserve(sorted_triplets.size());
    std::size_t index = 0;
    int current_col = 0;
    while (index < sorted_triplets.size()) {
        const int col = sorted_triplets[index].Col;
        const int row = sorted_triplets[index].Row;
        while (current_col < col) {
            m_ColPtr[static_cast<std::size_t>(++current_col)] = static_cast<int>(m_RowIndices.size());
        }
        Scalar sum{0};
        while (index < sorted_triplets.size() && sorted_triplets[index].Col == col
               && sorted_triplets[index].Row == row) {
            sum += sorted_triplets[index].Value;
            ++index;
        }
        m_RowIndices.push_back(row);
        m_Values.push_back(sum);
    }
    while (current_col < m_Size) {
        m_ColPtr[static_cast<std::size_t>(++current_col)] = static_cast<int>(m_RowIndices.size());
    }
}

template class BasicSparseMatrix<double>;
template class BasicSparseMatrix<std::complex<double>>;

} // namespace Nodalys
