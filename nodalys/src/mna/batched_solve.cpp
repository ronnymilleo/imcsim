/**
 * @file    batched_solve.cpp
 * @brief   Solves a batch of real or complex sparse systems that share one sparsity pattern, computing the symbolic
 *          ordering once and giving each worker its own numeric factorization workspace.
 */

#include "mna/batched_solve.h"

#include "mna/mna_solve.h"
#include "mna/mna_system.h"
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace Nodalys {

namespace {

/// The CSC sparsity structure the shared ordering was derived from, captured once before the batch runs.
struct SharedPattern {
    int Size = 0;
    std::vector<int> ColPtr;
    std::vector<int> RowIndices;
};

/// The ordering state every worker reads: the shared ordering, the pattern it belongs to, and how many orderings the
/// batch has computed (one shared plus a private one per worker whose pattern drifted).
struct BatchSymbolics {
    SparseSymbolic Shared;
    SharedPattern Pattern;
    std::atomic<std::uint64_t> AnalysisCount{1};
};

/**
 * @brief   Maps each item index to the worker that owns it under the runner's static partition.
 * @details Every worker then touches only its own workspace, so the workspaces need no locking.
 * @param[in] count  Number of items.
 * @param[in] team   Number of workers in the team.
 * @return  A vector of size `count` whose entry `i` is the index of the worker that owns item `i`.
 */
std::vector<std::size_t> MakeWorkerOf(const std::size_t count, const std::size_t team) {
    std::vector<std::size_t> worker_of(count);
    for (std::size_t worker = 0; worker < team; ++worker) {
        const BatchRange range = GetBatchRange(count, team, worker);
        for (std::size_t index = range.Begin; index < range.End; ++index) {
            worker_of[index] = worker;
        }
    }
    return worker_of;
}

/**
 * @brief   Derives the shared ordering and captures the pattern it belongs to from the first assembled system.
 * @param[in]     matrix     Assembled matrix of system 0, whose pattern every other system is expected to share.
 * @param[in,out] symbolics  Receives the shared ordering and its pattern; its analysis count already starts at one.
 */
template <typename Scalar>
void DeriveSharedSymbolics(const BasicSparseMatrix<Scalar> &matrix, BatchSymbolics &symbolics) {
    symbolics.Shared =
        ComputeFillReducingOrdering(matrix.Size(), matrix.ColPtr(), matrix.RowIndices(), matrix.PatternVersion());
    symbolics.Pattern = {.Size = matrix.Size(), .ColPtr = matrix.ColPtr(), .RowIndices = matrix.RowIndices()};
}

template <typename Scalar>
bool MatchesSharedPattern(const BasicSparseMatrix<Scalar> &matrix, const SharedPattern &pattern) {
    return matrix.Size() == pattern.Size && matrix.ColPtr() == pattern.ColPtr
        && matrix.RowIndices() == pattern.RowIndices;
}

/**
 * @brief   Picks the ordering a system factors with: the shared one when its pattern matches, else a private ordering
 *          cached on the worker.
 * @details The pattern is compared structurally rather than by `PatternVersion()` alone, because each matrix instance
 *          counts its own resets and assemblies, so two instances with the same pattern can carry different tokens. A
 *          drift (a frequency stamp opening a new slot at some omega, say) falls back to a private ordering keyed by
 *          this workspace's own pattern version, which is meaningful within one instance, so the drift costs one
 *          ordering per worker and the batch still solves every system, exactly as the per-cache flow does.
 * @param[in,out] workspace  Worker workspace whose matrix is assembled; its private ordering is refreshed on a drift.
 * @param[in,out] symbolics  Shared ordering and the running analysis count, incremented on a fresh private ordering.
 * @return  The ordering to factor with, owned by `symbolics` or `workspace` and valid for this call.
 */
template <typename Scalar>
const SparseSymbolic *SelectSymbolic(BatchedSolveWorkspace<Scalar> &workspace, BatchSymbolics &symbolics) {
    if (MatchesSharedPattern(workspace.Matrix, symbolics.Pattern)) {
        return &symbolics.Shared;
    }
    SparseSymbolic &drifted = workspace.DriftedSymbolic;
    if (drifted.Size != workspace.Matrix.Size() || drifted.PatternVersion != workspace.Matrix.PatternVersion()) {
        drifted = ComputeFillReducingOrdering(workspace.Matrix.Size(),
                                              workspace.Matrix.ColPtr(),
                                              workspace.Matrix.RowIndices(),
                                              workspace.Matrix.PatternVersion());
        symbolics.AnalysisCount.fetch_add(1, std::memory_order_relaxed);
    }
    return &drifted;
}

template <typename Scalar>
bool FactorAndSolve(BatchedSolveWorkspace<Scalar> &workspace, const SparseSymbolic &symbolic) {
    return FactorEquilibratedSparse(workspace.Matrix, symbolic, workspace.RowScales, workspace.Lu)
        && SolveSparseEquilibrated(workspace.Matrix,
                                   workspace.Lu,
                                   workspace.RowScales,
                                   workspace.Rhs,
                                   workspace.Solution);
}

/**
 * @brief   Records `index` as the lowest failing index seen so far, without locking.
 * @details The batch keeps running after a failure so the lowest index is found even when a later worker fails first,
 *          which is the failure a serial sweep hits first.
 * @param[in,out] lowest  Running lowest failing index, initialized to the item count.
 * @param[in]     index   Index of the system that just failed.
 */
void NoteLowestFailure(std::atomic<std::size_t> &lowest, const std::size_t index) {
    std::size_t expected = lowest.load(std::memory_order_relaxed);
    while (index < expected && !lowest.compare_exchange_weak(expected, index, std::memory_order_relaxed)) {
    }
}

/**
 * @brief   Assembles, factors and solves one system in its worker workspace, picking the shared or a private ordering.
 * @param[in,out] workspace  Worker workspace reused across the systems this worker owns.
 * @param[in]     assemble   Fills the workspace matrix and right-hand side of system `index`.
 * @param[in]     index      Index of the system to solve.
 * @param[in,out] symbolics  Shared ordering and the running analysis count, refreshed on a pattern drift.
 * @return  True when the system factored and solved; its solution is left in `workspace.Solution`.
 */
template <typename Scalar>
bool SolveBatchItem(BatchedSolveWorkspace<Scalar> &workspace,
                    const BatchedSystemAssembler<Scalar> &assemble,
                    const std::size_t index,
                    BatchSymbolics &symbolics) {
    assemble(index, workspace);
    workspace.Matrix.Assemble();
    const SparseSymbolic *symbolic = SelectSymbolic(workspace, symbolics);
    return FactorAndSolve(workspace, *symbolic);
}

/**
 * @brief   Builds the batch report from the per-system success bytes, the ordering count and the lowest failure.
 * @details Success is gathered into a byte per system during the run because `std::vector<bool>` packs bits, so
 *          concurrent writes to distinct indices sharing a storage word would race; the packed report is filled here,
 *          serially, once every worker has finished.
 * @param[in] succeeded       Per-system success bytes written by the workers, one distinct byte per index.
 * @param[in] symbolic_count  Number of orderings the batch computed.
 * @param[in] first_failure   Running lowest failing index, equal to `count` when none failed.
 * @param[in] count           Number of systems.
 * @return  The per-system success, lowest failing index and symbolic ordering count.
 */
BatchedSolveReport MakeBatchReport(const std::vector<std::uint8_t> &succeeded,
                                   const std::uint64_t symbolic_count,
                                   const std::atomic<std::size_t> &first_failure,
                                   const std::size_t count) {
    BatchedSolveReport report;
    report.Succeeded.resize(count);
    for (std::size_t index = 0; index < count; ++index) {
        report.Succeeded[index] = succeeded[index] != 0;
    }
    report.SymbolicAnalysisCount = symbolic_count;
    const std::size_t failed = first_failure.load(std::memory_order_relaxed);
    if (failed < count) {
        report.FirstFailure = failed;
    }
    return report;
}

/**
 * @brief   Runs a batch of systems that share one pattern: one shared ordering, per-worker numeric workspaces.
 * @param[in]     count        Number of systems.
 * @param[in]     assemble     Fills the workspace matrix and right-hand side of each system; pure in `index`.
 * @param[out]    solutions    Resized to `count`; entry `i` receives the solution of system `i` when it solved.
 * @param[in]     max_threads  Upper bound on the worker team, or 0 for the hardware concurrency; 1 runs serially.
 * @param[in]     monitor      Optional cancellation and progress hooks.
 * @return  Per-system success, the lowest failing index and the symbolic ordering count.
 */
template <typename Scalar>
BatchedSolveReport SolveBatchImpl(const std::size_t count,
                                  const BatchedSystemAssembler<Scalar> &assemble,
                                  std::vector<std::vector<Scalar>> &solutions,
                                  const std::size_t max_threads,
                                  const BatchMonitor &monitor) {
    solutions.resize(count);
    if (count == 0) {
        return BatchedSolveReport{};
    }

    const std::size_t team = GetBatchThreadCount(count, max_threads);
    std::vector<BatchedSolveWorkspace<Scalar>> workspaces(team);
    assemble(0, workspaces[0]);
    workspaces[0].Matrix.Assemble();
    BatchSymbolics symbolics;
    DeriveSharedSymbolics(workspaces[0].Matrix, symbolics);
    const std::vector<std::size_t> worker_of = MakeWorkerOf(count, team);

    std::vector<std::uint8_t> succeeded(count, 0);
    std::atomic<std::size_t> first_failure = count;
    RunBatch(count, max_threads, monitor, [&](const std::size_t index) {
        BatchedSolveWorkspace<Scalar> &workspace = workspaces[worker_of[index]];
        if (SolveBatchItem(workspace, assemble, index, symbolics)) {
            solutions[index] = workspace.Solution;
            succeeded[index] = 1;
        } else {
            NoteLowestFailure(first_failure, index);
        }
        return true;
    });

    return MakeBatchReport(succeeded, symbolics.AnalysisCount.load(std::memory_order_relaxed), first_failure, count);
}

} // namespace

/**
 * @brief   Solves `count` real sparse systems that share one sparsity pattern, computing the symbolic ordering once.
 * @details System 0 is assembled serially to derive the shared ordering; the batch then runs on a worker team (see
 *          RunBatch), each worker factoring and solving its systems in its own workspace with row equilibration and one
 *          iterative refinement pass, exactly as FactorEquilibratedSparse and SolveSparseEquilibrated do one by one. A
 *          system whose pattern drifts from the shared one falls back to a private ordering per worker and still
 * solves. A singular system is recorded per index and the lowest failing index is reported, the one a serial sweep hits
 *          first; the remaining systems still run so that lowest index is found even when a later worker fails first.
 * @param[in]     count        Number of systems; an empty batch returns without calling `assemble`.
 * @param[in]     assemble     Fills the workspace matrix and right-hand side of system `index`; pure in `index`.
 * @param[out]    solutions    Resized to `count`; entry `i` receives the solution of system `i` when it solved.
 * @param[in]     max_threads  Upper bound on the worker team, or 0 for the hardware concurrency; 1 runs serially on the
 *                             calling thread.
 * @param[in]     monitor      Optional cancellation and progress hooks; cancelled systems keep `Succeeded` false.
 * @return  Per-system success, the lowest failing index and the symbolic ordering count.
 */
BatchedSolveReport SolveSparseBatch(const std::size_t count,
                                    const BatchedSystemAssembler<double> &assemble,
                                    std::vector<std::vector<double>> &solutions,
                                    const std::size_t max_threads,
                                    const BatchMonitor &monitor) {
    return SolveBatchImpl<double>(count, assemble, solutions, max_threads, monitor);
}

/**
 * @brief   Solves `count` complex sparse systems that share one sparsity pattern, computing the symbolic ordering once.
 * @details The complex counterpart of the real batched solve, used by the AC sweep where each frequency is one system
 *          \f$Y(j\omega)\f$ assembled from the same DC and reactive matrices. The semantics match the real overload:
 *          one shared ordering, per-worker numeric workspaces, a private ordering on a pattern drift, and the lowest
 *          failing index reported while the remaining systems still run.
 * @param[in]     count        Number of systems; an empty batch returns without calling `assemble`.
 * @param[in]     assemble     Fills the workspace complex matrix and right-hand side of system `index`; pure in
 * `index`.
 * @param[out]    solutions    Resized to `count`; entry `i` receives the solution of system `i` when it solved.
 * @param[in]     max_threads  Upper bound on the worker team, or 0 for the hardware concurrency; 1 runs serially on the
 *                             calling thread.
 * @param[in]     monitor      Optional cancellation and progress hooks; cancelled systems keep `Succeeded` false.
 * @return  Per-system success, the lowest failing index and the symbolic ordering count.
 */
BatchedSolveReport SolveSparseBatch(const std::size_t count,
                                    const BatchedSystemAssembler<std::complex<double>> &assemble,
                                    std::vector<std::vector<std::complex<double>>> &solutions,
                                    const std::size_t max_threads,
                                    const BatchMonitor &monitor) {
    return SolveBatchImpl<std::complex<double>>(count, assemble, solutions, max_threads, monitor);
}

/**
 * @brief   Solves the small-signal complex AC system at many frequencies that share one sparsity pattern, computing the
 *          symbolic ordering once for the whole batch.
 * @details The DC and reactive matrices are assembled once and shared read-only; each frequency assembles
 *          \f$Y(j\omega) = A_{\text{DC}} + j\omega C_{\text{AC}} + \Delta Y_{\text{freq}}(\omega)\f$ into its own
 * worker workspace and factors and solves with the shared ordering (see SolveSparseBatch). This is distinct from
 *          MnaSystem::SolveAcMultiple, which solves many right-hand sides at one omega with a single factorization;
 * here each frequency is its own system with its own factorization.
 * @param[in]     dc           System whose assembled real matrix holds the DC conductance/Jacobian.
 * @param[in]     reactive     Reactive system holding the reactive coefficients, the AC excitation and frequency
 * stamps.
 * @param[in]     omegas       Angular frequencies \f$\omega = 2\pi f\f$ in rad/s, one per system.
 * @param[in]     max_threads  Upper bound on the worker team, or 0 for the hardware concurrency; 1 runs serially.
 * @param[out]    solutions    Resized to `omegas.size()`; entry `k` receives the phasor solution at `omegas[k]`.
 * @param[out]    report       Per-frequency success, the lowest failing index and the symbolic ordering count.
 * @return  True when every frequency solved; false on a size mismatch or a singular matrix (see `report.FirstFailure`).
 */
bool SolveAcBatch(const MnaSystem &dc,
                  const MnaSystem &reactive,
                  const std::vector<double> &omegas,
                  const std::size_t max_threads,
                  std::vector<std::vector<std::complex<double>>> &solutions,
                  BatchedSolveReport &report) {
    const std::size_t count = omegas.size();
    if (reactive.GetSize() != dc.GetSize()) {
        solutions.assign(count, std::vector<std::complex<double>>{});
        report.Succeeded.assign(count, false);
        if (count > 0) {
            report.FirstFailure = 0;
        }
        return false;
    }
    const SparseMatrix &dc_matrix = dc.AssembledRealMatrix();
    const SparseMatrix &reactive_matrix = reactive.AssembledRealMatrix();
    const std::size_t size = static_cast<std::size_t>(dc.GetSize());
    std::vector<std::complex<double>> rhs(size);
    for (std::size_t row = 0; row < size; ++row) {
        rhs[row] = std::complex<double>(reactive.Rhs()[row], 0.0);
    }
    const std::vector<FrequencyStamp> &stamps = reactive.FrequencyStamps();
    const BatchedSystemAssembler<std::complex<double>> assemble =
        [&](const std::size_t index, BatchedSolveWorkspace<std::complex<double>> &workspace) {
            AssembleAcSparseMatrix(dc_matrix, reactive_matrix, omegas[index], stamps, workspace.Matrix, true);
            workspace.Rhs = rhs;
        };
    report = SolveSparseBatch(count, assemble, solutions, max_threads, BatchMonitor{});
    return !report.FirstFailure.has_value();
}

} // namespace Nodalys
