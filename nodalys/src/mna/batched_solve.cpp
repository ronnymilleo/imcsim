/**
 * @file    batched_solve.cpp
 * @brief   Solves a batch of real or complex sparse systems with one shared symbolic ordering, a union ordering for
 *          pattern drift, and per-worker numeric factorization workspaces.
 */

#include "mna/batched_solve.h"

#include "mna/mna_solve.h"
#include "mna/mna_system.h"
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <utility>
#include <vector>

namespace Nodalys {

namespace {

/// The CSC sparsity structure the shared ordering was derived from, captured once before the batch runs.
struct SharedPattern {
    int Size = 0;
    std::vector<int> ColPtr;
    std::vector<int> RowIndices;

    bool operator==(const SharedPattern &) const = default;
};

/// One system whose pattern differs from the shared one, recorded by the pattern pass.
struct DriftedSystem {
    std::size_t Index = 0;
    SharedPattern Pattern;
};

/// The read-only ordering state every worker reads, and how many orderings the batch computed.
struct BatchSymbolics {
    SparseSymbolic Shared;
    SharedPattern Pattern;
    /// Union ordering for drifting systems of the shared size; empty when no drifting system needs one.
    SparseSymbolic Drift;
    std::vector<SparseSymbolic> SizeDrift; ///< One ordering per drifting system whose size differs from the shared one.
    std::uint64_t AnalysisCount = 1;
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

template <typename Scalar>
SharedPattern CapturePattern(const BasicSparseMatrix<Scalar> &matrix) {
    return {.Size = matrix.Size(), .ColPtr = matrix.ColPtr(), .RowIndices = matrix.RowIndices()};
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
    symbolics.Pattern = CapturePattern(matrix);
}

template <typename Scalar>
bool MatchesSharedPattern(const BasicSparseMatrix<Scalar> &matrix, const SharedPattern &pattern) {
    return matrix.Size() == pattern.Size && matrix.ColPtr() == pattern.ColPtr
        && matrix.RowIndices() == pattern.RowIndices;
}

/**
 * @brief   Assembles one system into a fresh matrix and records it when its pattern drifts from the shared one.
 * @param[in,out] workspace  Worker workspace; its matrix is reset so no earlier system's slots leak in.
 * @param[in]     assemble   Fills the workspace matrix and right-hand side of system `index`.
 * @param[in]     index      Index of the system to record.
 * @param[in]     shared     Pattern of system 0, the one every other system is expected to share.
 * @param[out]    drifts     This worker's list of drifting systems, appended in index order.
 */
template <typename Scalar>
void RecordSystemPattern(BatchedSolveWorkspace<Scalar> &workspace,
                         const BatchedSystemAssembler<Scalar> &assemble,
                         const std::size_t index,
                         const SharedPattern &shared,
                         std::vector<DriftedSystem> &drifts) {
    workspace.Matrix.Reset(0);
    assemble(index, workspace);
    workspace.Matrix.Assemble();
    if (!MatchesSharedPattern(workspace.Matrix, shared)) {
        drifts.push_back({.Index = index, .Pattern = CapturePattern(workspace.Matrix)});
    }
}

/**
 * @brief   Adds the slots of one pattern to the union of all drifting patterns, keeping CSC form.
 * @details Both patterns have the same size. Each column's sorted row list is merged with the union's, so the cost
 *          is linear in the slot count and no size-by-size grid is ever allocated.
 * @param[in]     pattern        Pattern of one drifting system.
 * @param[in,out] union_pattern  Union grown so far; receives the merged slots.
 */
void MergePatternIntoUnion(const SharedPattern &pattern, SharedPattern &union_pattern) {
    const int size = union_pattern.Size;
    std::vector<int> col_ptr(static_cast<std::size_t>(size + 1), 0);
    std::vector<int> row_indices;
    row_indices.reserve(union_pattern.RowIndices.size() + pattern.RowIndices.size());
    for (int col = 0; col < size; ++col) {
        const std::size_t column = static_cast<std::size_t>(col);
        const auto union_begin = union_pattern.RowIndices.begin() + union_pattern.ColPtr[column];
        const auto union_end = union_pattern.RowIndices.begin() + union_pattern.ColPtr[column + 1];
        const auto pattern_begin = pattern.RowIndices.begin() + pattern.ColPtr[column];
        const auto pattern_end = pattern.RowIndices.begin() + pattern.ColPtr[column + 1];
        std::set_union(union_begin, union_end, pattern_begin, pattern_end, std::back_inserter(row_indices));
        col_ptr[column + 1] = static_cast<int>(row_indices.size());
    }
    union_pattern.ColPtr = std::move(col_ptr);
    union_pattern.RowIndices = std::move(row_indices);
}

/**
 * @brief   Computes the orderings the drifting systems factor with, as a pure function of the batch's patterns.
 * @details Every drifting system of the shared size factors with one ordering derived from the union of all
 *          patterns, a superset of its own: an ordering is only a column permutation, and the factorization reads
 *          the matrix's own structure, so a superset ordering stays correct while making the numbers independent
 *          of which worker owns which system. A system whose size differs cannot share that permutation and gets an
 *          ordering of its own pattern, in index order. When the union adds no slot to the shared pattern, the
 *          drifting systems reuse the shared ordering and no extra analysis is counted.
 * @param[in]     drifted      Drifting systems in index order.
 * @param[in,out] symbolics    Receives the union ordering, the other-size orderings and the analysis count.
 * @param[out]    symbolic_of  Entry `i` receives the ordering system `i` factors with; matching entries stay shared.
 */
void DeriveDriftSymbolics(const std::vector<DriftedSystem> &drifted,
                          BatchSymbolics &symbolics,
                          std::vector<const SparseSymbolic *> &symbolic_of) {
    SharedPattern union_pattern = symbolics.Pattern;
    std::vector<std::size_t> same_size;
    // Room for every drift up front, so the pointers stored in symbolic_of stay valid as SizeDrift grows.
    symbolics.SizeDrift.reserve(drifted.size());
    for (const DriftedSystem &system : drifted) {
        if (system.Pattern.Size == symbolics.Pattern.Size) {
            MergePatternIntoUnion(system.Pattern, union_pattern);
            same_size.push_back(system.Index);
        } else {
            symbolics.SizeDrift.push_back(
                ComputeFillReducingOrdering(system.Pattern.Size, system.Pattern.ColPtr, system.Pattern.RowIndices, 0));
            symbolic_of[system.Index] = &symbolics.SizeDrift.back();
        }
    }
    if (union_pattern != symbolics.Pattern) {
        symbolics.Drift =
            ComputeFillReducingOrdering(union_pattern.Size, union_pattern.ColPtr, union_pattern.RowIndices, 0);
        ++symbolics.AnalysisCount;
    }
    symbolics.AnalysisCount += symbolics.SizeDrift.size();
    const SparseSymbolic *drift_symbolic = symbolics.Drift.ColPerm.empty() ? &symbolics.Shared : &symbolics.Drift;
    for (const std::size_t index : same_size) {
        symbolic_of[index] = drift_symbolic;
    }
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
 * @brief   Assembles, factors and solves one system in its worker workspace with the ordering picked for its index.
 * @param[in,out] workspace  Worker workspace reused across the systems this worker owns.
 * @param[in]     assemble   Fills the workspace matrix and right-hand side of system `index`.
 * @param[in]     index      Index of the system to solve.
 * @param[in]     symbolic   Ordering this system factors with, shared read-only across the team.
 * @return  True when the system factored and solved; its solution is left in `workspace.Solution`.
 */
template <typename Scalar>
bool SolveBatchItem(BatchedSolveWorkspace<Scalar> &workspace,
                    const BatchedSystemAssembler<Scalar> &assemble,
                    const std::size_t index,
                    const SparseSymbolic &symbolic) {
    // A fresh matrix per system keeps a previous system's slots out of this one: extra zero slots can reorder the
    // factorization's depth-first traversal, which would make the last bits depend on the worker's history.
    workspace.Matrix.Reset(0);
    assemble(index, workspace);
    workspace.Matrix.Assemble();
    return FactorAndSolve(workspace, symbolic);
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
 * @brief   Runs the pattern pass and derives the ordering every system factors with.
 * @details The pattern pass sees every system even when the solve pass is cancelled early: the union ordering must
 *          not depend on where a stop lands. Each worker records only its own drifts, so the lists need no locking.
 * @param[in]     count        Number of systems.
 * @param[in]     max_threads  Upper bound on the worker team, or 0 for the hardware concurrency.
 * @param[in]     assemble     Fills the workspace matrix and right-hand side of each system; pure in `index`.
 * @param[in,out] workspaces   Per-worker workspaces the pattern pass assembles into.
 * @param[in]     worker_of    Worker that owns each index under the static partition.
 * @param[in,out] symbolics    Shared ordering already derived; receives the drift orderings and analysis count.
 * @return  A vector of size `count` whose entry `i` is the ordering system `i` factors with.
 */
template <typename Scalar>
std::vector<const SparseSymbolic *> PlanBatchOrderings(const std::size_t count,
                                                       const std::size_t max_threads,
                                                       const BatchedSystemAssembler<Scalar> &assemble,
                                                       std::vector<BatchedSolveWorkspace<Scalar>> &workspaces,
                                                       const std::vector<std::size_t> &worker_of,
                                                       BatchSymbolics &symbolics) {
    std::vector<std::vector<DriftedSystem>> drifts(GetBatchThreadCount(count, max_threads));
    RunBatch(count, max_threads, BatchMonitor{}, [&](const std::size_t index) {
        if (index > 0) {
            RecordSystemPattern(workspaces[worker_of[index]],
                                assemble,
                                index,
                                symbolics.Pattern,
                                drifts[worker_of[index]]);
        }
        return true;
    });
    // The static ranges tile the indices in worker order, so concatenating the per-worker lists keeps index order.
    std::vector<DriftedSystem> drifted;
    for (const std::vector<DriftedSystem> &worker_drifts : drifts) {
        drifted.insert(drifted.end(), worker_drifts.begin(), worker_drifts.end());
    }
    std::vector<const SparseSymbolic *> symbolic_of(count, &symbolics.Shared);
    DeriveDriftSymbolics(drifted, symbolics, symbolic_of);
    return symbolic_of;
}

/**
 * @brief   Runs a batch of systems: one shared ordering, a union ordering on drift, per-worker numeric workspaces.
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
    const std::vector<const SparseSymbolic *> symbolic_of =
        PlanBatchOrderings(count, max_threads, assemble, workspaces, worker_of, symbolics);

    std::vector<std::uint8_t> succeeded(count, 0);
    std::atomic<std::size_t> first_failure = count;
    RunBatch(count, max_threads, monitor, [&](const std::size_t index) {
        BatchedSolveWorkspace<Scalar> &workspace = workspaces[worker_of[index]];
        if (SolveBatchItem(workspace, assemble, index, *symbolic_of[index])) {
            solutions[index] = workspace.Solution;
            succeeded[index] = 1;
        } else {
            NoteLowestFailure(first_failure, index);
        }
        return true;
    });
    return MakeBatchReport(succeeded, symbolics.AnalysisCount, first_failure, count);
}

} // namespace

/**
 * @brief   Solves `count` real sparse systems with orderings that do not depend on the worker partition.
 * @details System 0 is assembled serially to derive the shared ordering; a pattern pass then assembles every other
 *          system once to record its sparsity pattern, and the solve pass runs on a worker team (see RunBatch) where
 *          each system is assembled again into a fresh matrix and factored and solved in its worker's numeric
 *          workspace with row equilibration and one iterative refinement pass, exactly as FactorEquilibratedSparse
 *          and SolveSparseEquilibrated do one by one. Systems matching the shared pattern use the shared ordering;
 *          drifting systems of the shared size use one ordering derived from the union of all patterns, and systems
 *          whose size differs use an ordering of their own pattern, so the numbers are bitwise identical on any core
 *          count. A singular system is recorded per index and the lowest failing index is reported, the one a serial
 *          sweep hits first; the remaining systems still run so that lowest index is found even when a later worker
 *          fails first. Cancellation skips solves only: the pattern pass always runs to completion.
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
 * @brief   Solves `count` complex sparse systems with orderings that do not depend on the worker partition.
 * @details The complex counterpart of the real batched solve, used by the AC sweep where each frequency is one system
 *          \f$Y(j\omega)\f$ assembled from the same DC and reactive matrices. The semantics match the real overload:
 *          one shared ordering, a union ordering on a pattern drift, per-worker numeric workspaces, and the lowest
 *          failing index reported while the remaining systems still run.
 * @param[in]     count        Number of systems; an empty batch returns without calling `assemble`.
 * @param[in]     assemble     Fills the workspace complex matrix and right-hand side of system `index`; pure in
 *                             `index`.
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
 * @brief   Solves the small-signal complex AC system at many frequencies with one symbolic ordering for the whole
 *          batch, plus a union ordering when a frequency stamp drifts the pattern.
 * @details The DC and reactive matrices are assembled once and shared read-only; each frequency assembles
 *          \f$Y(j\omega) = A_{\text{DC}} + j\omega C_{\text{AC}} + \Delta Y_{\text{freq}}(\omega)\f$ into its own
 * worker workspace and factors and solves with the ordering picked for its index (see SolveSparseBatch). This is
 *          distinct from MnaSystem::SolveAcMultiple, which solves many right-hand sides at one omega with a single
 *          factorization; here each frequency is its own system with its own factorization.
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
            // The batch resets the matrix per system, so there is no locked pattern to reuse here.
            AssembleAcSparseMatrix(dc_matrix, reactive_matrix, omegas[index], stamps, workspace.Matrix, false);
            workspace.Rhs = rhs;
        };
    report = SolveSparseBatch(count, assemble, solutions, max_threads, BatchMonitor{});
    return !report.FirstFailure.has_value();
}

} // namespace Nodalys
