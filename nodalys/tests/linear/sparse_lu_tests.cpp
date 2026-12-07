/**
 * @file    sparse_lu_tests.cpp
 * @brief   Unit and scaling tests for CSC sparse matrices, Minimum Degree ordering, Gilbert-Peierls LU, and MNA
 *          symbolic pattern reuse.
 */

#include "linear/sparse_lu.h"
#include "linear/sparse_matrix.h"
#include "linear/sparse_ordering.h"
#include "mna/mna_system.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <complex>
#include <nodalys/nodalys.h>
#include <vector>

namespace {

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

TEST_CASE("SparseLu solves real, complex, zero-diagonal MNA, and transposed systems accurately", "[nodalys][linear]") {
    SECTION("Zero-diagonal MNA saddle-point matrix via partial pivoting and transpose solve") {
        // 2-node + 1-voltage-source MNA system:
        // [  1/R1, -1/R1, 1 ] [v1] = [0]
        // [ -1/R1,  1/R1 + 1/R2, 0 ] [v2] = [0]
        // [   1,     0,   0 ] [j ] = [5]  (note (2,2) diagonal is zero)
        Nodalys::MnaSystem system(2, 1);
        system.AddA(0, 0, 1.0);
        system.AddA(0, 1, -1.0);
        system.AddA(1, 0, -1.0);
        system.AddA(1, 1, 2.0);
        system.AddA(0, 2, 1.0);
        system.AddA(2, 0, 1.0);
        system.AddRhs(2, 5.0);

        std::vector<double> x;
        REQUIRE(system.Solve(x));
        REQUIRE(x.size() == 3);
        CHECK_THAT(x[0], WithinRel(5.0, 1e-12));
        CHECK_THAT(x[1], WithinRel(2.5, 1e-12));
        CHECK_THAT(x[2], WithinRel(-2.5, 1e-12));
        CHECK(system.CheckResidual(x, 1e-12, 1e-12, 1e-12));

        // Transposed solve A^T * lambda = [1, 2, 0]
        // A is symmetric here? Check non-symmetric by adding G(1,0) perturbation:
        system.AddA(1, 0, 0.5); // A(1,0) = -0.5 while A(0,1) = -1.0
        const std::vector<double> rhs_t = {1.0, 2.0, 0.5};
        std::vector<double> lambda;
        REQUIRE(system.SolveTranspose(rhs_t, lambda));
        // Row 0 of A^T: [1, -0.5, 1] . lambda = 1
        // Row 1 of A^T: [-1, 2, 0]   . lambda = 2
        // Row 2 of A^T: [1,  0, 0]   . lambda = 0.5 => lambda[0]=0.5, lambda[1]=1.25, lambda[2]=1.125
        CHECK_THAT(lambda[0], WithinRel(0.5, 1e-12));
        CHECK_THAT(lambda[1], WithinRel(1.25, 1e-12));
        CHECK_THAT(lambda[2], WithinRel(1.125, 1e-12));
    }

    SECTION("Singular matrix returns false cleanly") {
        Nodalys::MnaSystem singular(2, 0);
        singular.AddA(0, 0, 1.0);
        singular.AddA(0, 1, 2.0);
        singular.AddA(1, 0, 2.0);
        singular.AddA(1, 1, 4.0);
        singular.AddRhs(0, 1.0);
        singular.AddRhs(1, 2.0);

        std::vector<double> x;
        CHECK_FALSE(singular.Solve(x));
    }

    SECTION("Complex AC and complex transpose solves agree with analytic solution") {
        Nodalys::MnaSystem g(2, 0);
        g.AddA(0, 0, 2.0);
        g.AddA(0, 1, -1.0);
        g.AddA(1, 1, 3.0);

        Nodalys::MnaSystem c(2, 0);
        c.AddA(0, 0, 1.0);
        c.AddA(1, 1, 2.0);

        // Y(j*2) = [[2+2j, -1], [0, 3+4j]]
        const std::vector<std::complex<double>> rhs = {{1.0, 1.0}, {3.0, 4.0}};
        std::vector<std::complex<double>> x;
        REQUIRE(g.SolveAcFor(c, 2.0, rhs, x));
        CHECK_THAT(x[1].real(), WithinRel(1.0, 1e-12));
        CHECK_THAT(x[1].imag(), WithinAbs(0.0, 1e-12));
        // (2+2j)*x0 - 1 = 1+j => x0 = (2+j)/(2+2j) = (6+ -2j)/8 = 0.75 - 0.25j
        CHECK_THAT(x[0].real(), WithinRel(0.75, 1e-12));
        CHECK_THAT(x[0].imag(), WithinRel(-0.25, 1e-12));

        std::vector<std::complex<double>> adjoint;
        REQUIRE(g.SolveAcTransposeFor(c, 2.0, rhs, adjoint));
        // Y^T = [[2+2j, 0], [-1, 3+4j]] => lambda0 = (1+j)/(2+2j) = 0.5
        // lambda1 = ((3+4j) + 0.5) / (3+4j) = 1 + 0.5/(3+4j) = 1 + (1.5 - 2j)/25 = 1.06 - 0.08j
        CHECK_THAT(adjoint[0].real(), WithinRel(0.5, 1e-12));
        CHECK_THAT(adjoint[0].imag(), WithinAbs(0.0, 1e-12));
        CHECK_THAT(adjoint[1].real(), WithinRel(1.06, 1e-12));
        CHECK_THAT(adjoint[1].imag(), WithinRel(-0.08, 1e-12));
    }
}

TEST_CASE("MnaSystem locks CSC sparsity pattern and reuses symbolic ordering across iterations and sweeps",
          "[nodalys][linear]") {
    Nodalys::MnaSystem system(4, 0);
    std::vector<double> x;
    for (int iter = 0; iter < 50; ++iter) {
        system.Clear();
        const double g = 1.0 + 0.05 * static_cast<double>(iter);
        for (int i = 0; i < 4; ++i) {
            system.AddA(i, i, 2.0 * g);
            if (i + 1 < 4) {
                system.AddA(i, i + 1, -g);
                system.AddA(i + 1, i, -g);
            }
        }
        system.AddRhs(0, 1.0);
        REQUIRE(system.Solve(x));
    }
    CHECK(system.GetRealSymbolicAnalysisCount() == 1);

    // Introducing a brand-new off-diagonal coordinate triggers one symbolic refresh
    system.Clear();
    for (int i = 0; i < 4; ++i) {
        system.AddA(i, i, 2.0);
        if (i + 1 < 4) {
            system.AddA(i, i + 1, -1.0);
            system.AddA(i + 1, i, -1.0);
        }
    }
    system.AddA(0, 3, -0.25);
    system.AddA(3, 0, -0.25);
    system.AddRhs(0, 1.0);
    REQUIRE(system.Solve(x));
    CHECK(system.GetRealSymbolicAnalysisCount() == 2);

    // Complex AC solves across many frequencies reuse the AC symbolic ordering
    Nodalys::MnaSystem reactive(4, 0);
    for (int i = 0; i < 4; ++i) {
        reactive.AddA(i, i, 1e-6);
    }
    std::vector<std::complex<double>> x_ac;
    const std::vector<std::complex<double>> rhs_ac(4, {1.0, 0.0});
    for (int freq_idx = 1; freq_idx <= 25; ++freq_idx) {
        const double omega = 1000.0 * static_cast<double>(freq_idx);
        REQUIRE(system.SolveAcFor(reactive, omega, rhs_ac, x_ac));
    }
    CHECK(system.GetAcSymbolicAnalysisCount() == 1);
}

TEST_CASE("Minimum Degree fill-reducing ordering prevents quadratic fill-in on an arrow matrix", "[nodalys][linear]") {
    // An arrow matrix with dense row 0 and col 0 causes O(N^2) fill under natural order 0,1,...,N-1
    // because eliminating vertex 0 immediately turns rows 1..N-1 into a dense clique.
    // Minimum Degree eliminates the degree-1 leaf nodes 1..N-1 first, keeping LU fill O(N).
    constexpr int SIZE = 120;
    Nodalys::SparseMatrix arrow(SIZE);
    arrow.Add(0, 0, 500.0);
    for (int i = 1; i < SIZE; ++i) {
        arrow.Add(i, i, 10.0);
        arrow.Add(0, i, 1.0);
        arrow.Add(i, 0, 1.0);
    }
    arrow.Assemble();

    const Nodalys::SparseSymbolic symbolic =
        Nodalys::ComputeFillReducingOrdering(SIZE, arrow.ColPtr(), arrow.RowIndices(), arrow.PatternVersion());
    Nodalys::SparseLu lu;
    const std::vector<double> unit_scales(static_cast<std::size_t>(SIZE), 1.0);
    REQUIRE(lu.Factor(arrow, symbolic, unit_scales));
    CHECK(lu.FactorNonZeroCount() < 5 * SIZE);
}

TEST_CASE("Large 20x20 resistive grid circuit solves accurately through MnaSystem and CircuitBuilder",
          "[nodalys][linear]") {
    // 20x20 grid of 1 kOhm resistors connected between corners (0,0) and (19,19)
    constexpr int ROWS = 20;
    constexpr int COLS = 20;
    constexpr int NUM_NODES = ROWS * COLS;
    Nodalys::CircuitBuilder builder(NUM_NODES);
    const auto node_of = [](const int r, const int c) { return static_cast<Nodalys::NodeId>(r * COLS + c + 1); };
    builder.AddVdc("V1", node_of(0, 0), Nodalys::GROUND_NODE, 5.0);
    builder.AddResistor("R_gnd", node_of(ROWS - 1, COLS - 1), Nodalys::GROUND_NODE, 1000.0);
    for (int r = 0; r < ROWS; ++r) {
        for (int c = 0; c < COLS; ++c) {
            if (r + 1 < ROWS) {
                builder.AddResistor("Rv_" + std::to_string(r) + "_" + std::to_string(c),
                                    node_of(r, c),
                                    node_of(r + 1, c),
                                    1000.0);
            }
            if (c + 1 < COLS) {
                builder.AddResistor("Rh_" + std::to_string(r) + "_" + std::to_string(c),
                                    node_of(r, c),
                                    node_of(r, c + 1),
                                    1000.0);
            }
        }
    }
    const auto circuit = builder.Build();
    REQUIRE(circuit.has_value());
    const auto op = Nodalys::ComputeOperatingPoint(*circuit);
    REQUIRE(op.has_value());
    CHECK_THAT(op->NodeVoltages[static_cast<std::size_t>(node_of(0, 0))], WithinRel(5.0, 1e-9));
    CHECK(op->NodeVoltages[static_cast<std::size_t>(node_of(ROWS - 1, COLS - 1))] > 0.5);
    CHECK(op->NodeVoltages[static_cast<std::size_t>(node_of(ROWS - 1, COLS - 1))] < 4.5);
}

TEST_CASE("SparseLu maintains topological DFS order across multiple dependent seed rows", "[nodalys][linear]") {
    // Asymmetric 6x6 matrix where column 5 has multiple non-zeros reaching dependent lower-triangular columns
    // in reverse index order, verifying DFS post-order precedes all transitive dependents.
    constexpr int SIZE = 6;
    Nodalys::SparseMatrix a(SIZE);
    for (int i = 0; i < SIZE; ++i) {
        a.Add(i, i, 4.0);
    }
    a.Add(3, 0, -1.5);
    a.Add(4, 3, 2.0);
    a.Add(1, 0, -0.75);
    a.Add(4, 1, 1.25);
    a.Add(5, 4, -1.0);
    a.Add(1, 5, 0.5);
    a.Add(0, 5, 1.0);
    a.Add(4, 5, -0.5);
    a.Assemble();

    const Nodalys::SparseSymbolic symbolic =
        Nodalys::ComputeFillReducingOrdering(SIZE, {}, {}, a.PatternVersion()); // identity permutation
    Nodalys::SparseLu lu;
    const std::vector<double> unit_scales(static_cast<std::size_t>(SIZE), 1.0);
    REQUIRE(lu.Factor(a, symbolic, unit_scales));

    const std::vector<double> expected = {1.0, -2.0, 3.0, -0.5, 4.0, 1.5};
    const std::vector<double> rhs = a.Multiply(expected);
    std::vector<double> solved;
    REQUIRE(lu.Solve(rhs, solved));
    const std::vector<double> check = a.Multiply(solved);
    for (std::size_t i = 0; i < static_cast<std::size_t>(SIZE); ++i) {
        CHECK_THAT(solved[i], WithinAbs(expected[i], 1e-12));
        CHECK_THAT(check[i], WithinAbs(rhs[i], 1e-12));
    }
}

} // namespace
