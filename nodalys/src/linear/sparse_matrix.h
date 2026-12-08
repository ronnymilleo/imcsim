/**
 * @file    sparse_matrix.h
 * @brief   Compressed sparse column (CSC) matrix with incremental pattern locking for MNA assembly and solves.
 */

#ifndef NODALYS_SPARSE_MATRIX_H
#define NODALYS_SPARSE_MATRIX_H

#include <complex>
#include <cstdint>
#include <functional>
#include <vector>

namespace Nodalys {

/**
 * @class   BasicSparseMatrix
 * @brief   Square sparse matrix in Compressed Sparse Column (CSC) form supporting incremental assembly and pattern
 *          locking across Newton iterations, time steps, and frequency sweeps.
 */
template <typename Scalar>
class BasicSparseMatrix {
public:
    /**
     * @struct  Triplet
     * @brief   Pending `(row, col, value)` contribution buffered before the CSC sparsity pattern is locked.
     */
    struct Triplet {
        int Row = 0;
        int Col = 0;
        Scalar Value = Scalar{0};
    };

    explicit BasicSparseMatrix(int size = 0);

    // Lifecycle & Modification
    void Reset(int size);
    void ZeroValues();
    void Add(int row, int col, Scalar value);
    void Assemble();

    // Accessors
    int Size() const;
    int NonZeroCount() const;
    std::uint64_t PatternVersion() const;
    bool IsPatternDirty() const;
    const std::vector<int> &ColPtr() const;
    const std::vector<int> &RowIndices() const;
    const std::vector<Scalar> &Values() const;
    [[nodiscard]] Scalar Entry(int row, int col) const;
    void ForEachNonZeroRowMajor(const std::function<void(int, int, Scalar)> &callback) const;

    // Matrix-Vector Products
    [[nodiscard]] std::vector<Scalar> Multiply(const std::vector<Scalar> &x) const;
    [[nodiscard]] std::vector<Scalar> MultiplyTranspose(const std::vector<Scalar> &x) const;

private:
    int m_Size = 0;
    std::vector<int> m_ColPtr;
    std::vector<int> m_RowIndices;
    std::vector<Scalar> m_Values;
    std::vector<Triplet> m_PendingTriplets;
    bool m_IsPatternDirty = false;
    std::uint64_t m_PatternVersion = 1;

    int FindSlot(int row, int col) const;
    void CollectSortedTriplets(std::vector<Triplet> &triplets) const;
    void BuildCscFromSorted(const std::vector<Triplet> &sorted_triplets);
};

/// Double-precision real sparse matrix alias.
using SparseMatrix = BasicSparseMatrix<double>;
/// Double-precision complex sparse matrix alias.
using ComplexSparseMatrix = BasicSparseMatrix<std::complex<double>>;

} // namespace Nodalys

#endif // NODALYS_SPARSE_MATRIX_H
