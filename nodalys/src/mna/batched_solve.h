/**
 * @file    batched_solve.h
 * @brief   Solves a batch of real or complex sparse systems that share one sparsity pattern, computing the symbolic
 *          ordering once and giving each worker its own numeric factorization workspace.
 */

#ifndef NODALYS_BATCHED_SOLVE_H
#define NODALYS_BATCHED_SOLVE_H

#include "linear/sparse_lu.h"
#include "linear/sparse_matrix.h"
#include "linear/sparse_ordering.h"
#include "parallel/parallel_batch.h"
#include <complex>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace Nodalys {

class MnaSystem;

/**
 * @struct  BatchedSolveReport
 * @brief   Outcome of a batched solve: per-system success, the lowest failing index and the symbolic ordering count.
 * @details Systems that never ran because the batch was cancelled keep `Succeeded` false but do not count as failures,
 *          so `FirstFailure` names only a system that actually ran and failed, the one a serial sweep hits first.
 */
struct BatchedSolveReport {
    std::vector<bool> Succeeded;             ///< Per system, true when its factorization and solve succeeded.
    std::optional<std::size_t> FirstFailure; ///< Lowest index that ran and failed, or nothing when none failed.
    /// Orderings computed: one shared, plus a private one per worker whose pattern drifted from the shared one.
    std::uint64_t SymbolicAnalysisCount = 0;
};

/**
 * @struct  BatchedSolveWorkspace
 * @brief   Reusable per-worker storage a batched solve factors and solves in, so concurrent workers share no mutable
 *          numeric state.
 * @details The assembler fills `Matrix` and `Rhs`; the solver owns the rest. `DriftedSymbolic` caches a private
 * ordering for the worker when its matrix pattern grows away from the shared one, so a drift costs one ordering per
 *          worker rather than one per system.
 */
template <typename Scalar>
struct BatchedSolveWorkspace {
    BasicSparseMatrix<Scalar> Matrix; ///< System matrix the assembler stamps; the solver assembles and factors it.
    std::vector<Scalar> Rhs;          ///< Right-hand side the assembler sets for this system.
    BasicSparseLu<Scalar> Lu;         ///< Numeric factorization workspace, one per concurrent worker.
    std::vector<double> RowScales;    ///< Row equilibration scales, recomputed per system because values differ.
    std::vector<Scalar> Solution;     ///< Solution of the system this workspace last solved.
    SparseSymbolic DriftedSymbolic;   ///< Private ordering used when this worker's pattern drifts from the shared one.
};

/// Fills the workspace matrix with the contributions of system `index` and sets its right-hand side; the solver
/// assembles the matrix afterwards, so the assembler may leave contributions pending. It must be a pure function of
/// `index`: item 0 is assembled once up front to derive the shared ordering and again when its item runs.
template <typename Scalar>
using BatchedSystemAssembler = std::function<void(std::size_t index, BatchedSolveWorkspace<Scalar> &workspace)>;

// Batched equilibrated solves
[[nodiscard]] BatchedSolveReport SolveSparseBatch(std::size_t count,
                                                  const BatchedSystemAssembler<double> &assemble,
                                                  std::vector<std::vector<double>> &solutions,
                                                  std::size_t max_threads,
                                                  const BatchMonitor &monitor);
[[nodiscard]] BatchedSolveReport SolveSparseBatch(std::size_t count,
                                                  const BatchedSystemAssembler<std::complex<double>> &assemble,
                                                  std::vector<std::vector<std::complex<double>>> &solutions,
                                                  std::size_t max_threads,
                                                  const BatchMonitor &monitor);

// AC batched solve
bool SolveAcBatch(const MnaSystem &dc,
                  const MnaSystem &reactive,
                  const std::vector<double> &omegas,
                  std::size_t max_threads,
                  std::vector<std::vector<std::complex<double>>> &solutions,
                  BatchedSolveReport &report);

} // namespace Nodalys

#endif // NODALYS_BATCHED_SOLVE_H
