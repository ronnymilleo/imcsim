/**
 * @file    batched_solve_tests.cpp
 * @brief   Tests of the batched sparse solve: one shared ordering, bitwise parity with the one-by-one equilibrated
 *          solves, serial/parallel equivalence, pattern-drift fallback, lowest-failure reporting and cancellation.
 */

#include <catch2/catch_test_macros.hpp>

#include "linear/sparse_lu.h"
#include "linear/sparse_matrix.h"
#include "linear/sparse_ordering.h"
#include "mna/batched_solve.h"
#include "mna/mna_solve.h"

#include <algorithm>
#include <atomic>
#include <complex>
#include <cstddef>
#include <thread>
#include <vector>

namespace {

constexpr int LADDER_SIZE = 8;
constexpr int DENSE_SIZE = 3;
constexpr std::size_t SYSTEM_COUNT = 12;

/**
 * @brief Stamps a tridiagonal conductance ladder of dimension LADDER_SIZE with conductance `g`, Monte-Carlo style.
 */
void StampLadder(Nodalys::SparseMatrix &matrix, const double g) {
    for (int row = 0; row < LADDER_SIZE; ++row) {
        matrix.Add(row, row, 2.0 * g);
        if (row + 1 < LADDER_SIZE) {
            matrix.Add(row, row + 1, -g);
            matrix.Add(row + 1, row, -g);
        }
    }
}

/**
 * @brief Stamps a complex ladder whose diagonal carries a susceptance proportional to `omega`, like an AC frequency
 * point.
 */
void StampComplexLadder(Nodalys::ComplexSparseMatrix &matrix, const double g, const double omega) {
    for (int row = 0; row < LADDER_SIZE; ++row) {
        matrix.Add(row, row, std::complex<double>(2.0 * g, omega * 1e-6));
        if (row + 1 < LADDER_SIZE) {
            matrix.Add(row, row + 1, std::complex<double>(-g, 0.0));
            matrix.Add(row + 1, row, std::complex<double>(-g, 0.0));
        }
    }
}

/**
 * @brief Stamps a full 3x3 matrix so singular and non-singular systems share one pattern: all rows equal when singular.
 */
void StampDense(Nodalys::SparseMatrix &matrix, const bool is_singular) {
    for (int row = 0; row < DENSE_SIZE; ++row) {
        for (int col = 0; col < DENSE_SIZE; ++col) {
            matrix.Add(row, col, is_singular ? 1.0 : (row == col ? 4.0 : -0.1));
        }
    }
}

/**
 * @brief Stamps the complex counterpart of StampDense, singular when every row is the same complex value.
 */
void StampComplexDense(Nodalys::ComplexSparseMatrix &matrix, const bool is_singular) {
    for (int row = 0; row < DENSE_SIZE; ++row) {
        for (int col = 0; col < DENSE_SIZE; ++col) {
            matrix.Add(row,
                       col,
                       is_singular ? std::complex<double>(1.0, 1.0)
                                   : std::complex<double>(row == col ? 4.0 : -0.1, row == col ? 1.0 : 0.0));
        }
    }
}

Nodalys::SparseMatrix MakeLadder(const double g) {
    Nodalys::SparseMatrix matrix(LADDER_SIZE);
    StampLadder(matrix, g);
    matrix.Assemble();
    return matrix;
}

Nodalys::ComplexSparseMatrix MakeComplexLadder(const double g, const double omega) {
    Nodalys::ComplexSparseMatrix matrix(LADDER_SIZE);
    StampComplexLadder(matrix, g, omega);
    matrix.Assemble();
    return matrix;
}

/**
 * @brief Solves one real system the one-by-one way: its own ordering, equilibrated factorization and refinement solve.
 */
std::vector<double> SolveReference(const Nodalys::SparseMatrix &matrix, const std::vector<double> &rhs) {
    const Nodalys::SparseSymbolic symbolic = Nodalys::ComputeFillReducingOrdering(matrix.Size(),
                                                                                  matrix.ColPtr(),
                                                                                  matrix.RowIndices(),
                                                                                  matrix.PatternVersion());
    Nodalys::SparseLu lu;
    std::vector<double> row_scales;
    REQUIRE(Nodalys::FactorEquilibratedSparse(matrix, symbolic, row_scales, lu));
    std::vector<double> solution;
    REQUIRE(Nodalys::SolveSparseEquilibrated(matrix, lu, row_scales, rhs, solution));
    return solution;
}

/**
 * @brief Solves one complex system the one-by-one way, the reference the batched complex solve must match bitwise.
 */
std::vector<std::complex<double>> SolveComplexReference(const Nodalys::ComplexSparseMatrix &matrix,
                                                        const std::vector<std::complex<double>> &rhs) {
    const Nodalys::SparseSymbolic symbolic = Nodalys::ComputeFillReducingOrdering(matrix.Size(),
                                                                                  matrix.ColPtr(),
                                                                                  matrix.RowIndices(),
                                                                                  matrix.PatternVersion());
    Nodalys::ComplexSparseLu lu;
    std::vector<double> row_scales;
    REQUIRE(Nodalys::FactorEquilibratedSparse(matrix, symbolic, row_scales, lu));
    std::vector<std::complex<double>> solution;
    REQUIRE(Nodalys::SolveSparseEquilibrated(matrix, lu, row_scales, rhs, solution));
    return solution;
}

std::vector<double> UnitRhs() {
    std::vector<double> rhs(static_cast<std::size_t>(LADDER_SIZE), 0.0);
    rhs[0] = 1.0;
    return rhs;
}

std::vector<std::complex<double>> ComplexUnitRhs() {
    std::vector<std::complex<double>> rhs(static_cast<std::size_t>(LADDER_SIZE), std::complex<double>(0.0, 0.0));
    rhs[0] = std::complex<double>(1.0, 0.0);
    return rhs;
}

/**
 * @brief Perturbed conductances, one per system, so the values differ while the sparsity pattern stays the same.
 */
std::vector<double> MakeConductances() {
    std::vector<double> conductances(SYSTEM_COUNT);
    for (std::size_t index = 0; index < SYSTEM_COUNT; ++index) {
        conductances[index] = 1.0 + 0.1 * static_cast<double>(index);
    }
    return conductances;
}

/**
 * @brief An assembler that resets each worker matrix fresh, so a pattern drift never carries over to the next system.
 */
Nodalys::BatchedSystemAssembler<double> MakeLadderAssembler(const std::vector<double> &conductances,
                                                            const std::vector<double> &rhs) {
    return [&conductances, &rhs](const std::size_t index, Nodalys::BatchedSolveWorkspace<double> &workspace) {
        workspace.Matrix.Reset(LADDER_SIZE);
        StampLadder(workspace.Matrix, conductances[index]);
        workspace.Rhs = rhs;
    };
}

bool AllSucceeded(const Nodalys::BatchedSolveReport &report) {
    return std::all_of(report.Succeeded.begin(), report.Succeeded.end(), [](const bool ok) { return ok; });
}

} // namespace

TEST_CASE("A batch of real systems sharing one pattern solves bitwise like the one-by-one equilibrated solves",
          "[nodalys][batched_solve]") {
    const std::vector<double> conductances = MakeConductances();
    const std::vector<double> rhs = UnitRhs();
    std::vector<std::vector<double>> solutions;
    const Nodalys::BatchedSolveReport report = Nodalys::SolveSparseBatch(SYSTEM_COUNT,
                                                                         MakeLadderAssembler(conductances, rhs),
                                                                         solutions,
                                                                         4,
                                                                         Nodalys::BatchMonitor{});

    REQUIRE(report.Succeeded.size() == SYSTEM_COUNT);
    CHECK(AllSucceeded(report));
    CHECK_FALSE(report.FirstFailure.has_value());
    CHECK(report.SymbolicAnalysisCount == 1);
    for (std::size_t index = 0; index < SYSTEM_COUNT; ++index) {
        const std::vector<double> expected = SolveReference(MakeLadder(conductances[index]), rhs);
        REQUIRE(solutions[index].size() == expected.size());
        for (std::size_t row = 0; row < expected.size(); ++row) {
            CHECK(solutions[index][row] == expected[row]);
        }
    }
}

TEST_CASE("A serial real batch, a parallel one and an auto-sized one produce identical solutions",
          "[nodalys][batched_solve]") {
    const std::vector<double> conductances = MakeConductances();
    const std::vector<double> rhs = UnitRhs();
    const Nodalys::BatchedSystemAssembler<double> assemble = MakeLadderAssembler(conductances, rhs);
    std::vector<std::vector<double>> serial;
    std::vector<std::vector<double>> parallel;
    std::vector<std::vector<double>> auto_team;
    const Nodalys::BatchedSolveReport serial_report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, serial, 1, Nodalys::BatchMonitor{});
    const Nodalys::BatchedSolveReport parallel_report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, parallel, 4, Nodalys::BatchMonitor{});
    const Nodalys::BatchedSolveReport auto_report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, auto_team, 0, Nodalys::BatchMonitor{});

    CHECK(serial == parallel);
    CHECK(serial == auto_team);
    CHECK(serial_report.SymbolicAnalysisCount == 1);
    CHECK(parallel_report.SymbolicAnalysisCount == 1);
    CHECK(auto_report.SymbolicAnalysisCount == 1);
}

TEST_CASE("A real batch with a team of one runs every system on the calling thread", "[nodalys][batched_solve]") {
    const std::vector<double> conductances = MakeConductances();
    const std::vector<double> rhs = UnitRhs();
    const std::thread::id caller = std::this_thread::get_id();
    bool all_on_caller = true;
    const Nodalys::BatchedSystemAssembler<double> assemble = [&](const std::size_t index,
                                                                 Nodalys::BatchedSolveWorkspace<double> &workspace) {
        all_on_caller = all_on_caller && std::this_thread::get_id() == caller;
        workspace.Matrix.Reset(LADDER_SIZE);
        StampLadder(workspace.Matrix, conductances[index]);
        workspace.Rhs = rhs;
    };
    std::vector<std::vector<double>> solutions;
    const Nodalys::BatchedSolveReport report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, solutions, 1, Nodalys::BatchMonitor{});
    CHECK(all_on_caller);
    CHECK(AllSucceeded(report));
}

TEST_CASE("A batch reusing each worker's locked pattern still computes the ordering once", "[nodalys][batched_solve]") {
    const std::vector<double> conductances = MakeConductances();
    const std::vector<double> rhs = UnitRhs();
    const Nodalys::BatchedSystemAssembler<double> assemble = [&](const std::size_t index,
                                                                 Nodalys::BatchedSolveWorkspace<double> &workspace) {
        if (workspace.Matrix.Size() != LADDER_SIZE) {
            workspace.Matrix.Reset(LADDER_SIZE);
        } else {
            workspace.Matrix.ZeroValues();
        }
        StampLadder(workspace.Matrix, conductances[index]);
        workspace.Rhs = rhs;
    };
    std::vector<std::vector<double>> solutions;
    const Nodalys::BatchedSolveReport report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, solutions, 4, Nodalys::BatchMonitor{});
    CHECK(report.SymbolicAnalysisCount == 1);
    CHECK(AllSucceeded(report));
    for (std::size_t index = 0; index < SYSTEM_COUNT; ++index) {
        CHECK(solutions[index] == SolveReference(MakeLadder(conductances[index]), rhs));
    }
}

TEST_CASE("A singular system in a real batch reports the lowest failing index, serially and in parallel",
          "[nodalys][batched_solve]") {
    constexpr std::size_t COUNT = 8;
    const std::vector<bool> is_singular = {false, false, false, true, false, true, false, false};
    const std::vector<double> rhs = {1.0, 2.0, 3.0};
    const Nodalys::BatchedSystemAssembler<double> assemble = [&](const std::size_t index,
                                                                 Nodalys::BatchedSolveWorkspace<double> &workspace) {
        workspace.Matrix.Reset(DENSE_SIZE);
        StampDense(workspace.Matrix, is_singular[index]);
        workspace.Rhs = rhs;
    };
    for (const std::size_t max_threads : {std::size_t{1}, std::size_t{4}}) {
        std::vector<std::vector<double>> solutions;
        const Nodalys::BatchedSolveReport report =
            Nodalys::SolveSparseBatch(COUNT, assemble, solutions, max_threads, Nodalys::BatchMonitor{});
        REQUIRE(report.FirstFailure.has_value());
        CHECK(*report.FirstFailure == 3);
        for (std::size_t index = 0; index < COUNT; ++index) {
            CHECK(report.Succeeded[index] == !is_singular[index]);
        }
    }
}

TEST_CASE("A real system whose pattern drifts from the shared one falls back to a private ordering and still solves",
          "[nodalys][batched_solve]") {
    constexpr std::size_t DRIFT_INDEX = 3;
    const std::vector<double> conductances = MakeConductances();
    const std::vector<double> rhs = UnitRhs();
    const Nodalys::BatchedSystemAssembler<double> assemble = [&](const std::size_t index,
                                                                 Nodalys::BatchedSolveWorkspace<double> &workspace) {
        workspace.Matrix.Reset(LADDER_SIZE);
        StampLadder(workspace.Matrix, conductances[index]);
        if (index == DRIFT_INDEX) {
            workspace.Matrix.Add(0, LADDER_SIZE - 1, -0.05);
            workspace.Matrix.Add(LADDER_SIZE - 1, 0, -0.05);
        }
        workspace.Rhs = rhs;
    };
    std::vector<std::vector<double>> solutions;
    const Nodalys::BatchedSolveReport report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, solutions, 4, Nodalys::BatchMonitor{});

    CHECK(AllSucceeded(report));
    CHECK_FALSE(report.FirstFailure.has_value());
    CHECK(report.SymbolicAnalysisCount == 2);
    for (std::size_t index = 0; index < SYSTEM_COUNT; ++index) {
        Nodalys::SparseMatrix reference = MakeLadder(conductances[index]);
        if (index == DRIFT_INDEX) {
            reference.Add(0, LADDER_SIZE - 1, -0.05);
            reference.Add(LADDER_SIZE - 1, 0, -0.05);
            reference.Assemble();
        }
        CHECK(solutions[index] == SolveReference(reference, rhs));
    }
}

TEST_CASE("Cancelling a serial real batch leaves the remaining systems unsolved and reports no failure",
          "[nodalys][batched_solve]") {
    constexpr std::size_t COUNT = 10;
    constexpr std::size_t STOP_AFTER = 3;
    const std::vector<double> conductances = MakeConductances();
    const std::vector<double> rhs = UnitRhs();
    std::atomic<std::size_t> stop_checks{0};
    Nodalys::BatchMonitor monitor;
    monitor.ShouldStop = [&stop_checks]() { return stop_checks.fetch_add(1) >= STOP_AFTER; };
    std::vector<std::vector<double>> solutions;
    const Nodalys::BatchedSolveReport report =
        Nodalys::SolveSparseBatch(COUNT, MakeLadderAssembler(conductances, rhs), solutions, 1, monitor);

    CHECK_FALSE(report.FirstFailure.has_value());
    CHECK(report.SymbolicAnalysisCount == 1);
    for (std::size_t index = 0; index < COUNT; ++index) {
        CHECK(report.Succeeded[index] == (index < STOP_AFTER));
    }
}

TEST_CASE("An empty real batch solves nothing and reports no failure", "[nodalys][batched_solve]") {
    std::atomic<std::size_t> calls{0};
    const Nodalys::BatchedSystemAssembler<double> assemble =
        [&calls](const std::size_t, Nodalys::BatchedSolveWorkspace<double> &) { calls.fetch_add(1); };
    std::vector<std::vector<double>> solutions;
    const Nodalys::BatchedSolveReport report =
        Nodalys::SolveSparseBatch(0, assemble, solutions, 4, Nodalys::BatchMonitor{});
    CHECK(calls.load() == 0);
    CHECK(report.Succeeded.empty());
    CHECK(solutions.empty());
    CHECK_FALSE(report.FirstFailure.has_value());
    CHECK(report.SymbolicAnalysisCount == 0);
}

TEST_CASE("A batch of complex systems sharing one pattern solves bitwise like the one-by-one equilibrated solves",
          "[nodalys][batched_solve]") {
    const std::vector<double> conductances = MakeConductances();
    const std::vector<std::complex<double>> rhs = ComplexUnitRhs();
    const Nodalys::BatchedSystemAssembler<std::complex<double>> assemble =
        [&](const std::size_t index, Nodalys::BatchedSolveWorkspace<std::complex<double>> &workspace) {
            workspace.Matrix.Reset(LADDER_SIZE);
            StampComplexLadder(workspace.Matrix, conductances[index], 1000.0 * static_cast<double>(index + 1));
            workspace.Rhs = rhs;
        };
    std::vector<std::vector<std::complex<double>>> solutions;
    const Nodalys::BatchedSolveReport report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, solutions, 4, Nodalys::BatchMonitor{});

    REQUIRE(report.Succeeded.size() == SYSTEM_COUNT);
    CHECK(AllSucceeded(report));
    CHECK_FALSE(report.FirstFailure.has_value());
    CHECK(report.SymbolicAnalysisCount == 1);
    for (std::size_t index = 0; index < SYSTEM_COUNT; ++index) {
        const std::vector<std::complex<double>> expected =
            SolveComplexReference(MakeComplexLadder(conductances[index], 1000.0 * static_cast<double>(index + 1)), rhs);
        CHECK(solutions[index] == expected);
    }
}

TEST_CASE("A serial complex batch and a parallel one produce identical solutions", "[nodalys][batched_solve]") {
    const std::vector<double> conductances = MakeConductances();
    const std::vector<std::complex<double>> rhs = ComplexUnitRhs();
    const Nodalys::BatchedSystemAssembler<std::complex<double>> assemble =
        [&](const std::size_t index, Nodalys::BatchedSolveWorkspace<std::complex<double>> &workspace) {
            workspace.Matrix.Reset(LADDER_SIZE);
            StampComplexLadder(workspace.Matrix, conductances[index], 1000.0 * static_cast<double>(index + 1));
            workspace.Rhs = rhs;
        };
    std::vector<std::vector<std::complex<double>>> serial;
    std::vector<std::vector<std::complex<double>>> parallel;
    const Nodalys::BatchedSolveReport serial_report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, serial, 1, Nodalys::BatchMonitor{});
    const Nodalys::BatchedSolveReport parallel_report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, parallel, 4, Nodalys::BatchMonitor{});
    CHECK(serial == parallel);
    CHECK(serial_report.SymbolicAnalysisCount == 1);
    CHECK(parallel_report.SymbolicAnalysisCount == 1);
}

TEST_CASE("A singular system in a complex batch reports the lowest failing index", "[nodalys][batched_solve]") {
    constexpr std::size_t COUNT = 8;
    const std::vector<bool> is_singular = {false, false, true, false, true, false, false, false};
    const std::vector<std::complex<double>> rhs = {{1.0, 0.0}, {2.0, 1.0}, {3.0, 0.0}};
    const Nodalys::BatchedSystemAssembler<std::complex<double>> assemble =
        [&](const std::size_t index, Nodalys::BatchedSolveWorkspace<std::complex<double>> &workspace) {
            workspace.Matrix.Reset(DENSE_SIZE);
            StampComplexDense(workspace.Matrix, is_singular[index]);
            workspace.Rhs = rhs;
        };
    std::vector<std::vector<std::complex<double>>> solutions;
    const Nodalys::BatchedSolveReport report =
        Nodalys::SolveSparseBatch(COUNT, assemble, solutions, 4, Nodalys::BatchMonitor{});
    REQUIRE(report.FirstFailure.has_value());
    CHECK(*report.FirstFailure == 2);
    for (std::size_t index = 0; index < COUNT; ++index) {
        CHECK(report.Succeeded[index] == !is_singular[index]);
    }
}

TEST_CASE("A complex system whose pattern drifts from the shared one falls back to a private ordering and still solves",
          "[nodalys][batched_solve]") {
    constexpr std::size_t DRIFT_INDEX = 5;
    const std::vector<double> conductances = MakeConductances();
    const std::vector<std::complex<double>> rhs = ComplexUnitRhs();
    const auto stamp = [&](Nodalys::ComplexSparseMatrix &matrix, const std::size_t index) {
        StampComplexLadder(matrix, conductances[index], 1000.0 * static_cast<double>(index + 1));
        if (index == DRIFT_INDEX) {
            matrix.Add(0, LADDER_SIZE - 1, std::complex<double>(-0.05, 0.0));
            matrix.Add(LADDER_SIZE - 1, 0, std::complex<double>(-0.05, 0.0));
        }
    };
    const Nodalys::BatchedSystemAssembler<std::complex<double>> assemble =
        [&](const std::size_t index, Nodalys::BatchedSolveWorkspace<std::complex<double>> &workspace) {
            workspace.Matrix.Reset(LADDER_SIZE);
            stamp(workspace.Matrix, index);
            workspace.Rhs = rhs;
        };
    std::vector<std::vector<std::complex<double>>> solutions;
    const Nodalys::BatchedSolveReport report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, solutions, 4, Nodalys::BatchMonitor{});

    CHECK(AllSucceeded(report));
    CHECK(report.SymbolicAnalysisCount == 2);
    for (std::size_t index = 0; index < SYSTEM_COUNT; ++index) {
        Nodalys::ComplexSparseMatrix reference(LADDER_SIZE);
        stamp(reference, index);
        reference.Assemble();
        CHECK(solutions[index] == SolveComplexReference(reference, rhs));
    }
}

TEST_CASE("Cancelling a serial complex batch leaves the remaining systems unsolved", "[nodalys][batched_solve]") {
    constexpr std::size_t COUNT = 10;
    constexpr std::size_t STOP_AFTER = 4;
    const std::vector<double> conductances = MakeConductances();
    const std::vector<std::complex<double>> rhs = ComplexUnitRhs();
    const Nodalys::BatchedSystemAssembler<std::complex<double>> assemble =
        [&](const std::size_t index, Nodalys::BatchedSolveWorkspace<std::complex<double>> &workspace) {
            workspace.Matrix.Reset(LADDER_SIZE);
            StampComplexLadder(workspace.Matrix, conductances[index], 1000.0 * static_cast<double>(index + 1));
            workspace.Rhs = rhs;
        };
    std::atomic<std::size_t> stop_checks{0};
    Nodalys::BatchMonitor monitor;
    monitor.ShouldStop = [&stop_checks]() { return stop_checks.fetch_add(1) >= STOP_AFTER; };
    std::vector<std::vector<std::complex<double>>> solutions;
    const Nodalys::BatchedSolveReport report = Nodalys::SolveSparseBatch(COUNT, assemble, solutions, 1, monitor);
    CHECK_FALSE(report.FirstFailure.has_value());
    for (std::size_t index = 0; index < COUNT; ++index) {
        CHECK(report.Succeeded[index] == (index < STOP_AFTER));
    }
}
