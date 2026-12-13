/**
 * @file    batched_solve.h
 * @brief   Solves a batch of real or complex sparse systems with one shared symbolic ordering, a union ordering for
 *          pattern drift, and per-worker numeric factorization workspaces.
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
    /// Orderings computed: one shared, one from the union of all patterns when a system of the shared size drifts,
    /// and one per system whose size differs from the shared one; independent of the worker partition.
    std::uint64_t SymbolicAnalysisCount = 0;
};

/**
 * @struct  BatchedSolveWorkspace
 * @brief   Reusable per-worker storage a batched solve factors and solves in, so concurrent workers share no mutable
 *          numeric state.
 * @details The assembler fills `Matrix` and `Rhs`; the solver owns the rest. The matrix is reset before every system
 *          so no pattern leaks from one system to the next, while the numeric workspaces are reused across the
 *          systems a worker owns.
 */
template <typename Scalar>
struct BatchedSolveWorkspace {
    BasicSparseMatrix<Scalar> Matrix; ///< System matrix the assembler stamps; the solver assembles and factors it.
    std::vector<Scalar> Rhs;          ///< Right-hand side the assembler sets for this system.
    BasicSparseLu<Scalar> Lu;         ///< Numeric factorization workspace, one per concurrent worker.
    std::vector<double> RowScales;    ///< Row equilibration scales, recomputed per system because values differ.
    std::vector<Scalar> Solution;     ///< Solution of the system this workspace last solved.
};

/**
 * @struct  BatchedSolveControl
 * @brief   Thread bound, cancellation/progress hooks and the per-system completion callback of a batched solve.
 */
struct BatchedSolveControl {
    std::size_t MaxThreads = 0; ///< Upper bound on the worker team, or 0 for the hardware concurrency; 1 is serial.
    BatchMonitor Monitor;       ///< Cancellation and progress of the solve pass; the pattern pass always completes.
    /// Receives the index of each system that solved, on the worker that solved it, possibly concurrently; a caller
    /// publishing ordered results serializes them itself. Empty when nobody watches.
    std::function<void(std::size_t index)> OnSolved = nullptr;
};

/// Fills the workspace matrix with the contributions of system `index` and sets its right-hand side; the solver
/// assembles the matrix afterwards, so the assembler may leave contributions pending. It must be a pure function of
/// `index`: every system is assembled twice, once to record its sparsity pattern and once to solve, each time into a
/// matrix reset to size 0.
template <typename Scalar>
using BatchedSystemAssembler = std::function<void(std::size_t index, BatchedSolveWorkspace<Scalar> &workspace)>;

// Batched equilibrated solves
[[nodiscard]] BatchedSolveReport SolveSparseBatch(std::size_t count,
                                                  const BatchedSystemAssembler<double> &assemble,
                                                  std::vector<std::vector<double>> &solutions,
                                                  const BatchedSolveControl &control = {});
[[nodiscard]] BatchedSolveReport SolveSparseBatch(std::size_t count,
                                                  const BatchedSystemAssembler<std::complex<double>> &assemble,
                                                  std::vector<std::vector<std::complex<double>>> &solutions,
                                                  const BatchedSolveControl &control = {});

// AC batched solve
bool SolveAcBatch(const MnaSystem &dc,
                  const MnaSystem &reactive,
                  const std::vector<double> &omegas,
                  const BatchedSolveControl &control,
                  std::vector<std::vector<std::complex<double>>> &solutions,
                  BatchedSolveReport &report);

} // namespace Nodalys

#endif // NODALYS_BATCHED_SOLVE_H
