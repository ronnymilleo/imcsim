/**
 * @file    batched_solve_tests.cpp
 * @brief   Tests of the batched sparse solve: one shared ordering, bitwise parity with the one-by-one equilibrated
 *          solves, serial/parallel equivalence, the union ordering on pattern drift, lowest-failure reporting and
 *          cancellation.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "linear/sparse_lu.h"
#include "linear/sparse_matrix.h"
#include "linear/sparse_ordering.h"
#include "mna/batched_solve.h"
#include "mna/mna_solve.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstddef>
#include <thread>
#include <vector>

namespace {

using Catch::Matchers::WithinAbs;

constexpr int LADDER_SIZE = 8;
constexpr int DENSE_SIZE = 3;
constexpr std::size_t SYSTEM_COUNT = 12;
/// A drifting system factors with the union ordering instead of its own, so only the last bits may differ from the
/// one-by-one reference; the matching systems keep bitwise parity.
constexpr double DRIFT_TOLERANCE = 1e-12;

/**
 * @brief Stamps a tridiagonal conductance ladder of dimension `size` with conductance `g`, Monte-Carlo style.
 */
void StampSizedLadder(Nodalys::SparseMatrix &matrix, const int size, const double g) {
    for (int row = 0; row < size; ++row) {
        matrix.Add(row, row, 2.0 * g);
        if (row + 1 < size) {
            matrix.Add(row, row + 1, -g);
            matrix.Add(row + 1, row, -g);
        }
    }
}

/**
 * @brief Stamps a tridiagonal conductance ladder of dimension LADDER_SIZE with conductance `g`, Monte-Carlo style.
 */
void StampLadder(Nodalys::SparseMatrix &matrix, const double g) {
    StampSizedLadder(matrix, LADDER_SIZE, g);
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

Nodalys::SparseMatrix MakeSizedLadder(const int size, const double g) {
    Nodalys::SparseMatrix matrix(size);
    StampSizedLadder(matrix, size, g);
    matrix.Assemble();
    return matrix;
}

Nodalys::SparseMatrix MakeLadder(const double g) {
    return MakeSizedLadder(LADDER_SIZE, g);
}

Nodalys::ComplexSparseMatrix MakeComplexLadder(const double g, const double omega) {
    Nodalys::ComplexSparseMatrix matrix(LADDER_SIZE);
    StampComplexLadder(matrix, g, omega);
    matrix.Assemble();
    return matrix;
}

/**
 * @brief Stamps corner slots the shared ladder pattern lacks, as a frequency stamp opening a slot at some omega does.
 */
void StampCornerDrift(Nodalys::SparseMatrix &matrix) {
    matrix.Add(0, LADDER_SIZE - 1, -0.05);
    matrix.Add(LADDER_SIZE - 1, 0, -0.05);
}

/**
 * @brief The complex counterpart of StampCornerDrift.
 */
void StampComplexCornerDrift(Nodalys::ComplexSparseMatrix &matrix) {
    matrix.Add(0, LADDER_SIZE - 1, std::complex<double>(-0.05, 0.0));
    matrix.Add(LADDER_SIZE - 1, 0, std::complex<double>(-0.05, 0.0));
}

/**
 * @brief A second, different drift, so the union of two drifting patterns is wider than either of them.
 */
void StampMiddleDrift(Nodalys::SparseMatrix &matrix) {
    matrix.Add(0, 4, -0.03);
    matrix.Add(4, 0, -0.03);
}

/**
 * @brief The complex counterpart of StampMiddleDrift.
 */
void StampComplexMiddleDrift(Nodalys::ComplexSparseMatrix &matrix) {
    matrix.Add(0, 4, std::complex<double>(-0.03, 0.0));
    matrix.Add(4, 0, std::complex<double>(-0.03, 0.0));
}

/**
 * @brief Checks a drifting system against its own-ordering reference within the stated tight tolerance.
 */
void CheckDriftSolution(const std::vector<double> &actual, const std::vector<double> &expected) {
    REQUIRE(actual.size() == expected.size());
    for (std::size_t row = 0; row < expected.size(); ++row) {
        CHECK_THAT(actual[row], WithinAbs(expected[row], DRIFT_TOLERANCE * std::max(1.0, std::abs(expected[row]))));
    }
}

/**
 * @brief Checks a drifting complex system against its own-ordering reference within the stated tight tolerance.
 */
void CheckComplexDriftSolution(const std::vector<std::complex<double>> &actual,
                               const std::vector<std::complex<double>> &expected) {
    REQUIRE(actual.size() == expected.size());
    for (std::size_t row = 0; row < expected.size(); ++row) {
        const double tolerance = DRIFT_TOLERANCE * std::max(1.0, std::abs(expected[row]));
        CHECK_THAT(actual[row].real(), WithinAbs(expected[row].real(), tolerance));
        CHECK_THAT(actual[row].imag(), WithinAbs(expected[row].imag(), tolerance));
    }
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

TEST_CASE("An assembler written for pattern reuse still solves bitwise when the batch resets each matrix",
          "[nodalys][batched_solve]") {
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

TEST_CASE("A real system whose pattern drifts from the shared one falls back to the union ordering and still solves",
          "[nodalys][batched_solve]") {
    constexpr std::size_t DRIFT_INDEX = 3;
    const std::vector<double> conductances = MakeConductances();
    const std::vector<double> rhs = UnitRhs();
    const Nodalys::BatchedSystemAssembler<double> assemble = [&](const std::size_t index,
                                                                 Nodalys::BatchedSolveWorkspace<double> &workspace) {
        workspace.Matrix.Reset(LADDER_SIZE);
        StampLadder(workspace.Matrix, conductances[index]);
        if (index == DRIFT_INDEX) {
            StampCornerDrift(workspace.Matrix);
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
            StampCornerDrift(reference);
            reference.Assemble();
            CheckDriftSolution(solutions[index], SolveReference(reference, rhs));
        } else {
            CHECK(solutions[index] == SolveReference(reference, rhs));
        }
    }
}

TEST_CASE("A real batch with pattern drift is bitwise identical on any team size", "[nodalys][batched_solve]") {
    const std::vector<double> conductances = MakeConductances();
    const std::vector<double> rhs = UnitRhs();
    const auto stamp = [&](Nodalys::SparseMatrix &matrix, const std::size_t index) {
        StampLadder(matrix, conductances[index]);
        if (index == 3) {
            StampCornerDrift(matrix);
        }
        if (index == 7) {
            StampMiddleDrift(matrix);
        }
    };
    const Nodalys::BatchedSystemAssembler<double> assemble = [&](const std::size_t index,
                                                                 Nodalys::BatchedSolveWorkspace<double> &workspace) {
        workspace.Matrix.Reset(LADDER_SIZE);
        stamp(workspace.Matrix, index);
        workspace.Rhs = rhs;
    };
    std::vector<std::vector<double>> serial;
    const Nodalys::BatchedSolveReport serial_report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, serial, 1, Nodalys::BatchMonitor{});
    REQUIRE(AllSucceeded(serial_report));
    CHECK(serial_report.SymbolicAnalysisCount == 2);

    for (const std::size_t max_threads : {std::size_t{2}, std::size_t{4}, std::size_t{0}}) {
        std::vector<std::vector<double>> solutions;
        const Nodalys::BatchedSolveReport report =
            Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, solutions, max_threads, Nodalys::BatchMonitor{});
        CHECK(AllSucceeded(report));
        CHECK(report.SymbolicAnalysisCount == 2);
        CHECK(solutions == serial);
    }
    for (std::size_t index = 0; index < SYSTEM_COUNT; ++index) {
        Nodalys::SparseMatrix reference(LADDER_SIZE);
        stamp(reference, index);
        reference.Assemble();
        if (index == 3 || index == 7) {
            CheckDriftSolution(serial[index], SolveReference(reference, rhs));
        } else {
            CHECK(serial[index] == SolveReference(reference, rhs));
        }
    }
}

TEST_CASE("A drift never leaks into the next system, so later matching systems stay bitwise",
          "[nodalys][batched_solve]") {
    constexpr std::size_t DRIFT_INDEX = 3;
    const std::vector<double> conductances = MakeConductances();
    const std::vector<double> rhs = UnitRhs();
    // An assembler written for pattern reuse: the batch resets each matrix, so the drift at index 3 must not leave
    // its corner slots in the systems that follow on the same worker.
    const Nodalys::BatchedSystemAssembler<double> assemble = [&](const std::size_t index,
                                                                 Nodalys::BatchedSolveWorkspace<double> &workspace) {
        if (workspace.Matrix.Size() != LADDER_SIZE) {
            workspace.Matrix.Reset(LADDER_SIZE);
        } else {
            workspace.Matrix.ZeroValues();
        }
        StampLadder(workspace.Matrix, conductances[index]);
        if (index == DRIFT_INDEX) {
            StampCornerDrift(workspace.Matrix);
        }
        workspace.Rhs = rhs;
    };
    std::vector<std::vector<double>> serial;
    std::vector<std::vector<double>> parallel;
    const Nodalys::BatchedSolveReport serial_report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, serial, 1, Nodalys::BatchMonitor{});
    const Nodalys::BatchedSolveReport parallel_report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, parallel, 4, Nodalys::BatchMonitor{});

    CHECK(AllSucceeded(serial_report));
    CHECK(AllSucceeded(parallel_report));
    CHECK(serial_report.SymbolicAnalysisCount == 2);
    CHECK(parallel_report.SymbolicAnalysisCount == 2);
    CHECK(serial == parallel);
    for (std::size_t index = 0; index < SYSTEM_COUNT; ++index) {
        Nodalys::SparseMatrix reference = MakeLadder(conductances[index]);
        if (index == DRIFT_INDEX) {
            StampCornerDrift(reference);
            reference.Assemble();
            CheckDriftSolution(serial[index], SolveReference(reference, rhs));
        } else {
            CHECK(serial[index] == SolveReference(reference, rhs));
        }
    }
}

TEST_CASE("A system whose size differs from the shared one gets its own ordering and still solves",
          "[nodalys][batched_solve]") {
    constexpr std::size_t SIZE_DRIFT_INDEX = 5;
    constexpr int SMALL_SIZE = 6;
    const std::vector<double> conductances = MakeConductances();
    const std::vector<double> rhs = UnitRhs();
    std::vector<double> small_rhs(static_cast<std::size_t>(SMALL_SIZE), 0.0);
    small_rhs[0] = 1.0;
    const Nodalys::BatchedSystemAssembler<double> assemble = [&](const std::size_t index,
                                                                 Nodalys::BatchedSolveWorkspace<double> &workspace) {
        if (index == SIZE_DRIFT_INDEX) {
            workspace.Matrix.Reset(SMALL_SIZE);
            StampSizedLadder(workspace.Matrix, SMALL_SIZE, conductances[index]);
            workspace.Rhs = small_rhs;
        } else {
            workspace.Matrix.Reset(LADDER_SIZE);
            StampLadder(workspace.Matrix, conductances[index]);
            workspace.Rhs = rhs;
        }
    };
    std::vector<std::vector<double>> serial;
    const Nodalys::BatchedSolveReport serial_report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, serial, 1, Nodalys::BatchMonitor{});
    REQUIRE(AllSucceeded(serial_report));
    CHECK(serial_report.SymbolicAnalysisCount == 2);

    std::vector<std::vector<double>> parallel;
    const Nodalys::BatchedSolveReport parallel_report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, parallel, 4, Nodalys::BatchMonitor{});
    CHECK(AllSucceeded(parallel_report));
    CHECK(parallel_report.SymbolicAnalysisCount == 2);
    CHECK(serial == parallel);
    for (std::size_t index = 0; index < SYSTEM_COUNT; ++index) {
        // The size-drifting system factors with its own pattern's ordering, so it stays bitwise too.
        const Nodalys::SparseMatrix reference = index == SIZE_DRIFT_INDEX
                                                  ? MakeSizedLadder(SMALL_SIZE, conductances[index])
                                                  : MakeLadder(conductances[index]);
        const std::vector<double> &expected_rhs = index == SIZE_DRIFT_INDEX ? small_rhs : rhs;
        CHECK(serial[index] == SolveReference(reference, expected_rhs));
    }
}

TEST_CASE("Drifts whose union adds no slot to the shared pattern reuse the shared ordering",
          "[nodalys][batched_solve]") {
    const std::vector<double> conductances = MakeConductances();
    const std::vector<double> rhs = UnitRhs();
    // System 0 carries the corner slots; the drifting systems are plain ladders, subsets of the shared pattern, so
    // their union adds nothing and no second ordering is computed.
    const Nodalys::BatchedSystemAssembler<double> assemble = [&](const std::size_t index,
                                                                 Nodalys::BatchedSolveWorkspace<double> &workspace) {
        workspace.Matrix.Reset(LADDER_SIZE);
        StampLadder(workspace.Matrix, conductances[index]);
        if (index == 0) {
            StampCornerDrift(workspace.Matrix);
        }
        workspace.Rhs = rhs;
    };
    std::vector<std::vector<double>> serial;
    const Nodalys::BatchedSolveReport serial_report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, serial, 1, Nodalys::BatchMonitor{});
    REQUIRE(AllSucceeded(serial_report));
    CHECK(serial_report.SymbolicAnalysisCount == 1);

    for (const std::size_t max_threads : {std::size_t{2}, std::size_t{4}, std::size_t{0}}) {
        std::vector<std::vector<double>> solutions;
        const Nodalys::BatchedSolveReport report =
            Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, solutions, max_threads, Nodalys::BatchMonitor{});
        CHECK(AllSucceeded(report));
        CHECK(report.SymbolicAnalysisCount == 1);
        CHECK(solutions == serial);
    }
    for (std::size_t index = 0; index < SYSTEM_COUNT; ++index) {
        Nodalys::SparseMatrix reference = MakeLadder(conductances[index]);
        if (index == 0) {
            StampCornerDrift(reference);
            reference.Assemble();
            CHECK(serial[index] == SolveReference(reference, rhs));
        } else {
            CheckDriftSolution(serial[index], SolveReference(reference, rhs));
        }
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

TEST_CASE("A complex system whose pattern drifts from the shared one falls back to the union ordering and still solves",
          "[nodalys][batched_solve]") {
    constexpr std::size_t DRIFT_INDEX = 5;
    const std::vector<double> conductances = MakeConductances();
    const std::vector<std::complex<double>> rhs = ComplexUnitRhs();
    const auto stamp = [&](Nodalys::ComplexSparseMatrix &matrix, const std::size_t index) {
        StampComplexLadder(matrix, conductances[index], 1000.0 * static_cast<double>(index + 1));
        if (index == DRIFT_INDEX) {
            StampComplexCornerDrift(matrix);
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
        if (index == DRIFT_INDEX) {
            CheckComplexDriftSolution(solutions[index], SolveComplexReference(reference, rhs));
        } else {
            CHECK(solutions[index] == SolveComplexReference(reference, rhs));
        }
    }
}

TEST_CASE("A complex batch with pattern drift is bitwise identical on any team size", "[nodalys][batched_solve]") {
    const std::vector<double> conductances = MakeConductances();
    const std::vector<std::complex<double>> rhs = ComplexUnitRhs();
    const auto stamp = [&](Nodalys::ComplexSparseMatrix &matrix, const std::size_t index) {
        StampComplexLadder(matrix, conductances[index], 1000.0 * static_cast<double>(index + 1));
        if (index == 3) {
            StampComplexCornerDrift(matrix);
        }
        if (index == 7) {
            StampComplexMiddleDrift(matrix);
        }
    };
    const Nodalys::BatchedSystemAssembler<std::complex<double>> assemble =
        [&](const std::size_t index, Nodalys::BatchedSolveWorkspace<std::complex<double>> &workspace) {
            workspace.Matrix.Reset(LADDER_SIZE);
            stamp(workspace.Matrix, index);
            workspace.Rhs = rhs;
        };
    std::vector<std::vector<std::complex<double>>> serial;
    const Nodalys::BatchedSolveReport serial_report =
        Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, serial, 1, Nodalys::BatchMonitor{});
    REQUIRE(AllSucceeded(serial_report));
    CHECK(serial_report.SymbolicAnalysisCount == 2);

    for (const std::size_t max_threads : {std::size_t{2}, std::size_t{4}, std::size_t{0}}) {
        std::vector<std::vector<std::complex<double>>> solutions;
        const Nodalys::BatchedSolveReport report =
            Nodalys::SolveSparseBatch(SYSTEM_COUNT, assemble, solutions, max_threads, Nodalys::BatchMonitor{});
        CHECK(AllSucceeded(report));
        CHECK(report.SymbolicAnalysisCount == 2);
        CHECK(solutions == serial);
    }
    for (std::size_t index = 0; index < SYSTEM_COUNT; ++index) {
        Nodalys::ComplexSparseMatrix reference(LADDER_SIZE);
        stamp(reference, index);
        reference.Assemble();
        if (index == 3 || index == 7) {
            CheckComplexDriftSolution(serial[index], SolveComplexReference(reference, rhs));
        } else {
            CHECK(serial[index] == SolveComplexReference(reference, rhs));
        }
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
