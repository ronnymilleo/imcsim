/**
 * @file    mna_solve.cpp
 * @brief   Row-equilibrated sparse LU factorization and single-step iterative refinement for real and complex MNA
 *          matrices.
 */

#include "mna/mna_solve.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace Nodalys {

namespace {

constexpr double SINGULAR_PIVOT_TOLERANCE = 1e-30;

/// Context forwarded from `ComplexStamper` into a `ComplexSparseMatrix` during AC assembly.
struct SparseStamperContext {
    ComplexSparseMatrix &Target;
};

void ApplyFrequencyEntry(const int row, const int col, const std::complex<double> value, void *const raw_context) {
    auto &ctx = *static_cast<SparseStamperContext *>(raw_context);
    ctx.Target.Add(row, col, value);
}

template <typename Scalar>
std::vector<double> ComputeRowScales(const BasicSparseMatrix<Scalar> &matrix) {
    const int size = matrix.Size();
    std::vector<double> row_max(static_cast<std::size_t>(size), 0.0);
    const std::vector<int> &col_ptr = matrix.ColPtr();
    const std::vector<int> &row_indices = matrix.RowIndices();
    const std::vector<Scalar> &values = matrix.Values();
    for (int col = 0; col < size; ++col) {
        const int end = col_ptr[static_cast<std::size_t>(col + 1)];
        for (int idx = col_ptr[static_cast<std::size_t>(col)]; idx < end; ++idx) {
            const int row = row_indices[static_cast<std::size_t>(idx)];
            row_max[static_cast<std::size_t>(row)] =
                std::max(row_max[static_cast<std::size_t>(row)], std::abs(values[static_cast<std::size_t>(idx)]));
        }
    }
    std::vector<double> row_scales(static_cast<std::size_t>(size), 1.0);
    for (int row = 0; row < size; ++row) {
        if (row_max[static_cast<std::size_t>(row)] > 0.0) {
            row_scales[static_cast<std::size_t>(row)] = 1.0 / row_max[static_cast<std::size_t>(row)];
        }
    }
    return row_scales;
}

template <typename Scalar>
bool IsFiniteVector(const std::vector<Scalar> &values) {
    return std::ranges::all_of(values, [](const Scalar value) { return std::isfinite(std::abs(value)); });
}

void AccumulateRealIntoComplex(const SparseMatrix &dc_matrix, ComplexSparseMatrix &target) {
    const int size = dc_matrix.Size();
    const std::vector<int> &col_ptr = dc_matrix.ColPtr();
    const std::vector<int> &row_indices = dc_matrix.RowIndices();
    const std::vector<double> &values = dc_matrix.Values();
    for (int col = 0; col < size; ++col) {
        const int end = col_ptr[static_cast<std::size_t>(col + 1)];
        for (int idx = col_ptr[static_cast<std::size_t>(col)]; idx < end; ++idx) {
            target.Add(row_indices[static_cast<std::size_t>(idx)],
                       col,
                       std::complex<double>(values[static_cast<std::size_t>(idx)], 0.0));
        }
    }
}

void AccumulateReactiveIntoComplex(const SparseMatrix &ac_matrix, const double omega, ComplexSparseMatrix &target) {
    if (omega == 0.0) {
        return;
    }
    const int size = ac_matrix.Size();
    const std::vector<int> &col_ptr = ac_matrix.ColPtr();
    const std::vector<int> &row_indices = ac_matrix.RowIndices();
    const std::vector<double> &values = ac_matrix.Values();
    for (int col = 0; col < size; ++col) {
        const int end = col_ptr[static_cast<std::size_t>(col + 1)];
        for (int idx = col_ptr[static_cast<std::size_t>(col)]; idx < end; ++idx) {
            target.Add(row_indices[static_cast<std::size_t>(idx)],
                       col,
                       std::complex<double>(0.0, omega * values[static_cast<std::size_t>(idx)]));
        }
    }
}

template <typename Scalar>
bool FactorEquilibratedImpl(const BasicSparseMatrix<Scalar> &matrix,
                            const SparseSymbolic &symbolic,
                            std::vector<double> &row_scales,
                            BasicSparseLu<Scalar> &lu) {
    row_scales = ComputeRowScales(matrix);
    return lu.Factor(matrix, symbolic, row_scales, SINGULAR_PIVOT_TOLERANCE);
}

template <typename Scalar>
bool SolveEquilibratedImpl(const BasicSparseMatrix<Scalar> &matrix,
                           const BasicSparseLu<Scalar> &lu,
                           const std::vector<double> &row_scales,
                           const std::vector<Scalar> &rhs,
                           std::vector<Scalar> &solution) {
    const int size = matrix.Size();
    if (static_cast<int>(rhs.size()) != size || static_cast<int>(row_scales.size()) != size) {
        return false;
    }
    std::vector<Scalar> scaled_rhs(static_cast<std::size_t>(size), Scalar{0});
    for (int r = 0; r < size; ++r) {
        scaled_rhs[static_cast<std::size_t>(r)] =
            rhs[static_cast<std::size_t>(r)] * row_scales[static_cast<std::size_t>(r)];
    }
    if (!lu.Solve(scaled_rhs, solution)) {
        return false;
    }
    const std::vector<Scalar> ax = matrix.Multiply(solution);
    std::vector<Scalar> scaled_residual(static_cast<std::size_t>(size), Scalar{0});
    for (int r = 0; r < size; ++r) {
        scaled_residual[static_cast<std::size_t>(r)] =
            (rhs[static_cast<std::size_t>(r)] - ax[static_cast<std::size_t>(r)])
            * row_scales[static_cast<std::size_t>(r)];
    }
    std::vector<Scalar> delta;
    if (lu.Solve(scaled_residual, delta) && IsFiniteVector(delta)) {
        for (int i = 0; i < size; ++i) {
            solution[static_cast<std::size_t>(i)] += delta[static_cast<std::size_t>(i)];
        }
    }
    return true;
}

template <typename Scalar>
bool SolveTransposeEquilibratedImpl(const BasicSparseMatrix<Scalar> &matrix,
                                    const BasicSparseLu<Scalar> &lu,
                                    const std::vector<double> &row_scales,
                                    const std::vector<Scalar> &rhs,
                                    std::vector<Scalar> &solution) {
    const int size = matrix.Size();
    if (static_cast<int>(rhs.size()) != size || static_cast<int>(row_scales.size()) != size) {
        return false;
    }
    std::vector<Scalar> y;
    if (!lu.SolveTranspose(rhs, y)) {
        return false;
    }
    solution.resize(static_cast<std::size_t>(size));
    for (int i = 0; i < size; ++i) {
        solution[static_cast<std::size_t>(i)] =
            y[static_cast<std::size_t>(i)] * row_scales[static_cast<std::size_t>(i)];
    }
    const std::vector<Scalar> a_t_x = matrix.MultiplyTranspose(solution);
    std::vector<Scalar> residual(static_cast<std::size_t>(size), Scalar{0});
    for (int i = 0; i < size; ++i) {
        residual[static_cast<std::size_t>(i)] = rhs[static_cast<std::size_t>(i)] - a_t_x[static_cast<std::size_t>(i)];
    }
    std::vector<Scalar> delta_y;
    if (lu.SolveTranspose(residual, delta_y) && IsFiniteVector(delta_y)) {
        for (int i = 0; i < size; ++i) {
            solution[static_cast<std::size_t>(i)] +=
                delta_y[static_cast<std::size_t>(i)] * row_scales[static_cast<std::size_t>(i)];
        }
    }
    return true;
}

void AccumulateRowResidualBounds(const SparseMatrix &matrix,
                                 const std::vector<double> &x,
                                 std::vector<double> &sum,
                                 std::vector<double> &sum_abs) {
    const int size = matrix.Size();
    const std::vector<int> &col_ptr = matrix.ColPtr();
    const std::vector<int> &row_indices = matrix.RowIndices();
    const std::vector<double> &values = matrix.Values();
    for (int col = 0; col < size; ++col) {
        const double x_col = x[static_cast<std::size_t>(col)];
        const int end = col_ptr[static_cast<std::size_t>(col + 1)];
        for (int idx = col_ptr[static_cast<std::size_t>(col)]; idx < end; ++idx) {
            const std::size_t row = static_cast<std::size_t>(row_indices[static_cast<std::size_t>(idx)]);
            const double term = values[static_cast<std::size_t>(idx)] * x_col;
            sum[row] += term;
            sum_abs[row] += std::fabs(term);
        }
    }
}

} // namespace

/**
 * @brief   Assembles the complex sparse AC matrix \f$Y(j\omega) = A_{\text{DC}} + j\omega C_{\text{AC}} +
 *          \Delta Y_{\text{freq}}(\omega)\f$, reusing the locked CSC pattern when `can_reuse_pattern` is true.
 * @param[in]     dc_matrix          Assembled real DC conductance/Jacobian sparse matrix.
 * @param[in]     ac_matrix          Assembled real reactive coefficient sparse matrix.
 * @param[in]     omega              Angular frequency \f$\omega = 2\pi f\f$ in rad/s.
 * @param[in]     frequency_stamps   Distributed/dispersive callbacks contributing frequency-dependent deltas.
 * @param[in,out] target             Destination complex sparse matrix.
 * @param[in]     can_reuse_pattern  True to zero values in place instead of resetting the CSC sparsity structure.
 */
void AssembleAcSparseMatrix(const SparseMatrix &dc_matrix,
                            const SparseMatrix &ac_matrix,
                            const double omega,
                            const std::vector<FrequencyStamp> &frequency_stamps,
                            ComplexSparseMatrix &target,
                            const bool can_reuse_pattern) {
    if (can_reuse_pattern && target.Size() == dc_matrix.Size()) {
        target.ZeroValues();
    } else {
        target.Reset(dc_matrix.Size());
    }
    AccumulateRealIntoComplex(dc_matrix, target);
    AccumulateReactiveIntoComplex(ac_matrix, omega, target);
    if (omega > 0.0 && !frequency_stamps.empty()) {
        SparseStamperContext ctx{.Target = target};
        const ComplexStamper stamper{.Apply = ApplyFrequencyEntry, .Context = &ctx};
        for (const FrequencyStamp &stamp : frequency_stamps) {
            stamp.Apply(stamper, omega);
        }
    }
    target.Assemble();
}

/**
 * @brief   Assembles `cache.Matrix`, refreshes symbolic ordering when the sparsity pattern changes, and updates `Lu`.
 * @param[in,out] cache  Real sparse matrix and cached factorization state.
 * @return  True when a non-singular real factorization is available.
 */
bool EnsureRealSparseFactored(RealSparseCache &cache) {
    cache.Matrix.Assemble();
    const int size = cache.Matrix.Size();
    if (cache.Symbolic.Size != size || cache.Symbolic.PatternVersion != cache.Matrix.PatternVersion()) {
        cache.Symbolic = ComputeFillReducingOrdering(size,
                                                     cache.Matrix.ColPtr(),
                                                     cache.Matrix.RowIndices(),
                                                     cache.Matrix.PatternVersion());
        ++cache.SymbolicAnalysisCount;
        cache.HasFactor = false;
    }
    if (!cache.HasFactor) {
        cache.HasFactor = FactorEquilibratedSparse(cache.Matrix, cache.Symbolic, cache.RowScales, cache.Lu);
    }
    return cache.HasFactor;
}

/**
 * @brief   Assembles and factors \f$A_{\text{DC}} + j\omega C_{\text{AC}}\f$, reusing the AC sparsity pattern and
 *          symbolic ordering across frequency points.
 * @param[in,out] ac_cache          Cached complex AC sparse matrix and symbolic ordering.
 * @param[in,out] dc_cache          Real DC conductance sparse matrix cache.
 * @param[in,out] reactive_cache    Reactive capacitance/inductance sparse matrix cache.
 * @param[in]     omega             Angular frequency in rad/s.
 * @param[in]     frequency_stamps  Distributed frequency-dependent callbacks.
 * @return  True when the complex AC factorization succeeded.
 */
bool EnsureAcSparseFactored(AcSparseCache &ac_cache,
                            RealSparseCache &dc_cache,
                            RealSparseCache &reactive_cache,
                            const double omega,
                            const std::vector<FrequencyStamp> &frequency_stamps) {
    dc_cache.Matrix.Assemble();
    reactive_cache.Matrix.Assemble();
    const int size = dc_cache.Matrix.Size();
    if (reactive_cache.Matrix.Size() != size) {
        return false;
    }
    const bool same_inputs = ac_cache.ReactiveSize == size
                          && ac_cache.GPatternVersion == dc_cache.Matrix.PatternVersion()
                          && ac_cache.CPatternVersion == reactive_cache.Matrix.PatternVersion();
    AssembleAcSparseMatrix(dc_cache.Matrix,
                           reactive_cache.Matrix,
                           omega,
                           frequency_stamps,
                           ac_cache.Matrix,
                           same_inputs);
    ac_cache.ReactiveSize = size;
    ac_cache.GPatternVersion = dc_cache.Matrix.PatternVersion();
    ac_cache.CPatternVersion = reactive_cache.Matrix.PatternVersion();
    if (ac_cache.Symbolic.Size != size || ac_cache.Symbolic.PatternVersion != ac_cache.Matrix.PatternVersion()) {
        ac_cache.Symbolic = ComputeFillReducingOrdering(size,
                                                        ac_cache.Matrix.ColPtr(),
                                                        ac_cache.Matrix.RowIndices(),
                                                        ac_cache.Matrix.PatternVersion());
        ++ac_cache.SymbolicAnalysisCount;
    }
    return FactorEquilibratedSparse(ac_cache.Matrix, ac_cache.Symbolic, ac_cache.RowScales, ac_cache.Lu);
}

/**
 * @brief   Computes row equilibration factors and factors a real sparse matrix into `lu` using `symbolic`.
 * @param[in]  matrix      Assembled real CSC matrix.
 * @param[in]  symbolic    Cached fill-reducing column ordering.
 * @param[out] row_scales  Computed row equilibration factors.
 * @param[out] lu          Factorized sparse LU solver object.
 * @return  True when factorization succeeded without encountering a singular pivot.
 */
bool FactorEquilibratedSparse(const SparseMatrix &matrix,
                              const SparseSymbolic &symbolic,
                              std::vector<double> &row_scales,
                              SparseLu &lu) {
    return FactorEquilibratedImpl(matrix, symbolic, row_scales, lu);
}

/**
 * @brief   Computes row equilibration factors and factors a complex sparse matrix into `lu` using `symbolic`.
 * @param[in]  matrix      Assembled complex CSC matrix.
 * @param[in]  symbolic    Cached fill-reducing column ordering.
 * @param[out] row_scales  Computed row equilibration factors.
 * @param[out] lu          Factorized complex sparse LU solver object.
 * @return  True when factorization succeeded without encountering a singular pivot.
 */
bool FactorEquilibratedSparse(const ComplexSparseMatrix &matrix,
                              const SparseSymbolic &symbolic,
                              std::vector<double> &row_scales,
                              ComplexSparseLu &lu) {
    return FactorEquilibratedImpl(matrix, symbolic, row_scales, lu);
}

/**
 * @brief   Solves \f$A x = \text{rhs}\f$ using a real equilibrated LU factor and one iterative refinement pass.
 * @param[in]  matrix      Original assembled real CSC matrix \f$A\f$.
 * @param[in]  lu          Factorized \f$D_r A\f$ sparse LU object.
 * @param[in]  row_scales  Row equilibration factors \f$D_r\f$.
 * @param[in]  rhs         Unscaled right-hand side vector.
 * @param[out] solution    Computed solution vector.
 * @return  True when the forward solve succeeded.
 */
bool SolveSparseEquilibrated(const SparseMatrix &matrix,
                             const SparseLu &lu,
                             const std::vector<double> &row_scales,
                             const std::vector<double> &rhs,
                             std::vector<double> &solution) {
    return SolveEquilibratedImpl(matrix, lu, row_scales, rhs, solution);
}

/**
 * @brief   Solves \f$Y x = \text{rhs}\f$ using a complex equilibrated LU factor and one iterative refinement pass.
 * @param[in]  matrix      Original assembled complex CSC matrix \f$Y\f$.
 * @param[in]  lu          Factorized \f$D_r Y\f$ complex sparse LU object.
 * @param[in]  row_scales  Row equilibration factors \f$D_r\f$.
 * @param[in]  rhs         Unscaled complex right-hand side vector.
 * @param[out] solution    Computed complex solution vector.
 * @return  True when the forward solve succeeded.
 */
bool SolveSparseEquilibrated(const ComplexSparseMatrix &matrix,
                             const ComplexSparseLu &lu,
                             const std::vector<double> &row_scales,
                             const std::vector<std::complex<double>> &rhs,
                             std::vector<std::complex<double>> &solution) {
    return SolveEquilibratedImpl(matrix, lu, row_scales, rhs, solution);
}

/**
 * @brief   Solves \f$A^T x = \text{rhs}\f$ using a real equilibrated LU factor and one iterative refinement pass.
 * @param[in]  matrix      Original assembled real CSC matrix \f$A\f$.
 * @param[in]  lu          Factorized \f$D_r A\f$ sparse LU object.
 * @param[in]  row_scales  Row equilibration factors \f$D_r\f$.
 * @param[in]  rhs         Right-hand side vector.
 * @param[out] solution    Computed transposed solution vector.
 * @return  True when the transposed solve succeeded.
 */
bool SolveSparseTransposeEquilibrated(const SparseMatrix &matrix,
                                      const SparseLu &lu,
                                      const std::vector<double> &row_scales,
                                      const std::vector<double> &rhs,
                                      std::vector<double> &solution) {
    return SolveTransposeEquilibratedImpl(matrix, lu, row_scales, rhs, solution);
}

/**
 * @brief   Solves \f$Y^T x = \text{rhs}\f$ using a complex equilibrated LU factor and one iterative refinement pass.
 * @param[in]  matrix      Original assembled complex CSC matrix \f$Y\f$.
 * @param[in]  lu          Factorized \f$D_r Y\f$ complex sparse LU object.
 * @param[in]  row_scales  Row equilibration factors \f$D_r\f$.
 * @param[in]  rhs         Complex right-hand side vector.
 * @param[out] solution    Computed complex transposed solution vector.
 * @return  True when the transposed solve succeeded.
 */
bool SolveSparseTransposeEquilibrated(const ComplexSparseMatrix &matrix,
                                      const ComplexSparseLu &lu,
                                      const std::vector<double> &row_scales,
                                      const std::vector<std::complex<double>> &rhs,
                                      std::vector<std::complex<double>> &solution) {
    return SolveTransposeEquilibratedImpl(matrix, lu, row_scales, rhs, solution);
}

/**
 * @brief   Verifies that every equation row satisfies KCL/branch residual tolerances \f$|A x - \text{rhs}|\f$.
 * @param[in,out] matrix           System sparse matrix (assembled if still carrying buffered triplets).
 * @param[in]     rhs              Right-hand side vector.
 * @param[in]     is_node_unknown  Flags distinguishing KCL node rows (`true`) from branch voltage rows (`false`).
 * @param[in]     x                Candidate solution vector.
 * @param[in]     voltage_abstol   Absolute tolerance for branch equations in Volts.
 * @param[in]     current_abstol   Absolute tolerance for node KCL equations in Amperes.
 * @param[in]     reltol           Relative tolerance applied to the largest row term magnitude or RHS entry.
 * @return  The worst normalized mismatch over every row; 1 or less means every row satisfies its bound.
 */
double SparseResidualNorm(SparseMatrix &matrix,
                          const std::vector<double> &rhs,
                          const std::vector<bool> &is_node_unknown,
                          const std::vector<double> &x,
                          const double voltage_abstol,
                          const double current_abstol,
                          const double reltol) {
    return SparseResidualWorst(matrix, rhs, is_node_unknown, x, voltage_abstol, current_abstol, reltol).Norm;
}

/**
 * @brief   Finds the equation row with the largest normalized KCL/branch residual \f$|A x - \text{rhs}|\f$.
 * @param[in,out] matrix           System sparse matrix (assembled if still carrying buffered triplets).
 * @param[in]     rhs              Right-hand side vector.
 * @param[in]     is_node_unknown  Flags distinguishing KCL node rows (`true`) from branch voltage rows (`false`).
 * @param[in]     x                Candidate solution vector.
 * @param[in]     voltage_abstol   Absolute tolerance for branch equations in Volts.
 * @param[in]     current_abstol   Absolute tolerance for node KCL equations in Amperes.
 * @param[in]     reltol           Relative tolerance applied to the largest row term magnitude or RHS entry.
 * @return  The worst normalized mismatch and its zero-based row index (-1 when the matrix is empty).
 */
ResidualPeak SparseResidualWorst(SparseMatrix &matrix,
                                 const std::vector<double> &rhs,
                                 const std::vector<bool> &is_node_unknown,
                                 const std::vector<double> &x,
                                 const double voltage_abstol,
                                 const double current_abstol,
                                 const double reltol) {
    matrix.Assemble();
    const int size = matrix.Size();
    std::vector<double> sum(static_cast<std::size_t>(size), 0.0);
    std::vector<double> sum_abs(static_cast<std::size_t>(size), 0.0);
    AccumulateRowResidualBounds(matrix, x, sum, sum_abs);
    ResidualPeak peak;
    for (int row = 0; row < size; ++row) {
        const std::size_t r = static_cast<std::size_t>(row);
        const double rhs_val = rhs[r];
        const double abstol = is_node_unknown[r] ? current_abstol : voltage_abstol;
        const double tol = abstol + reltol * std::max(sum_abs[r], std::fabs(rhs_val));
        const double normalized = std::fabs(sum[r] - rhs_val) / tol;
        if (peak.Row < 0 || !std::isfinite(normalized) || normalized > peak.Norm) {
            peak = {.Norm = normalized, .Row = row};
            if (!std::isfinite(normalized)) {
                break;
            }
        }
    }
    return peak;
}

/**
 * @brief   Whether every equation row satisfies its residual bound at the candidate.
 * @param[in,out] matrix           Assembled system matrix.
 * @param[in]     rhs              Right-hand side of the system.
 * @param[in]     is_node_unknown  Flags distinguishing KCL node rows (`true`) from branch voltage rows (`false`).
 * @param[in]     x                Candidate solution vector.
 * @param[in]     voltage_abstol   Absolute tolerance for branch equations in Volts.
 * @param[in]     current_abstol   Absolute tolerance for node KCL equations in Amperes.
 * @param[in]     reltol           Relative tolerance applied to the largest row term magnitude or RHS entry.
 * @return  True when every equation row satisfies its residual bound.
 */
bool CheckSparseResidual(SparseMatrix &matrix,
                         const std::vector<double> &rhs,
                         const std::vector<bool> &is_node_unknown,
                         const std::vector<double> &x,
                         const double voltage_abstol,
                         const double current_abstol,
                         const double reltol) {
    return SparseResidualNorm(matrix, rhs, is_node_unknown, x, voltage_abstol, current_abstol, reltol) <= 1.0;
}

} // namespace Nodalys
