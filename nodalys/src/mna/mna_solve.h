/**
 * @file    mna_solve.h
 * @brief   Row-equilibrated sparse LU factorization and single-step iterative refinement for real and complex MNA
 *          matrices.
 */

#ifndef NODALYS_MNA_SOLVE_H
#define NODALYS_MNA_SOLVE_H

#include "linear/sparse_lu.h"
#include "linear/sparse_matrix.h"
#include "linear/sparse_ordering.h"
#include "mna/mna_system.h"
#include <complex>
#include <cstdint>
#include <vector>

namespace Nodalys {

/**
 * @struct  RealSparseCache
 * @brief   Cached real CSC matrix, symbolic ordering, row equilibration scales, and sparse LU factor.
 */
struct RealSparseCache {
    SparseMatrix Matrix;
    SparseSymbolic Symbolic;
    SparseLu Lu;
    std::vector<double> RowScales;
    bool HasFactor = false;
    std::uint64_t SymbolicAnalysisCount = 0;

    /**
     * @brief   Allocates a real sparse cache with a matrix of dimension `size`.
     * @param[in] size  Number of rows and columns.
     */
    explicit RealSparseCache(int size = 0) : Matrix(size) {}
};

/**
 * @struct  AcSparseCache
 * @brief   Cached complex AC CSC matrix, symbolic ordering, row scales, and sparse LU factor reused across frequencies.
 */
struct AcSparseCache {
    ComplexSparseMatrix Matrix;
    SparseSymbolic Symbolic;
    ComplexSparseLu Lu;
    std::vector<double> RowScales;
    std::uint64_t GPatternVersion = 0;
    std::uint64_t CPatternVersion = 0;
    int ReactiveSize = -1;
    std::uint64_t SymbolicAnalysisCount = 0;
};

// Matrix assembly & cache management
void AssembleAcSparseMatrix(const SparseMatrix &dc_matrix,
                            const SparseMatrix &ac_matrix,
                            double omega,
                            const std::vector<FrequencyStamp> &frequency_stamps,
                            ComplexSparseMatrix &target,
                            bool can_reuse_pattern);
[[nodiscard]] bool EnsureRealSparseFactored(RealSparseCache &cache);
[[nodiscard]] bool EnsureAcSparseFactored(AcSparseCache &ac_cache,
                                          RealSparseCache &dc_cache,
                                          RealSparseCache &reactive_cache,
                                          double omega,
                                          const std::vector<FrequencyStamp> &frequency_stamps);

// Equilibrated sparse factorization & solves
[[nodiscard]] bool FactorEquilibratedSparse(const SparseMatrix &matrix,
                                            const SparseSymbolic &symbolic,
                                            std::vector<double> &row_scales,
                                            SparseLu &lu);
[[nodiscard]] bool FactorEquilibratedSparse(const ComplexSparseMatrix &matrix,
                                            const SparseSymbolic &symbolic,
                                            std::vector<double> &row_scales,
                                            ComplexSparseLu &lu);

[[nodiscard]] bool SolveSparseEquilibrated(const SparseMatrix &matrix,
                                           const SparseLu &lu,
                                           const std::vector<double> &row_scales,
                                           const std::vector<double> &rhs,
                                           std::vector<double> &solution);
[[nodiscard]] bool SolveSparseEquilibrated(const ComplexSparseMatrix &matrix,
                                           const ComplexSparseLu &lu,
                                           const std::vector<double> &row_scales,
                                           const std::vector<std::complex<double>> &rhs,
                                           std::vector<std::complex<double>> &solution);

[[nodiscard]] bool SolveSparseTransposeEquilibrated(const SparseMatrix &matrix,
                                                    const SparseLu &lu,
                                                    const std::vector<double> &row_scales,
                                                    const std::vector<double> &rhs,
                                                    std::vector<double> &solution);
[[nodiscard]] bool SolveSparseTransposeEquilibrated(const ComplexSparseMatrix &matrix,
                                                    const ComplexSparseLu &lu,
                                                    const std::vector<double> &row_scales,
                                                    const std::vector<std::complex<double>> &rhs,
                                                    std::vector<std::complex<double>> &solution);
[[nodiscard]] double SparseResidualNorm(SparseMatrix &matrix,
                                        const std::vector<double> &rhs,
                                        const std::vector<bool> &is_node_unknown,
                                        const std::vector<double> &x,
                                        double voltage_abstol,
                                        double current_abstol,
                                        double reltol);
[[nodiscard]] ResidualPeak SparseResidualWorst(SparseMatrix &matrix,
                                               const std::vector<double> &rhs,
                                               const std::vector<bool> &is_node_unknown,
                                               const std::vector<double> &x,
                                               double voltage_abstol,
                                               double current_abstol,
                                               double reltol);
[[nodiscard]] bool CheckSparseResidual(SparseMatrix &matrix,
                                       const std::vector<double> &rhs,
                                       const std::vector<bool> &is_node_unknown,
                                       const std::vector<double> &x,
                                       double voltage_abstol,
                                       double current_abstol,
                                       double reltol);

} // namespace Nodalys

#endif // NODALYS_MNA_SOLVE_H
