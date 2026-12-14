/**
 * @file    explain_tests.cpp
 * @brief   Tests for the classroom introspection of a native solve: the labeled MNA matrix with each part's stamp and
 *          the backward-Euler companion of a capacitor at the first transient step.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "api/circuit_impl.h"

#include <nodalys/explain.h>
#include <nodalys/nodalys.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace {

Nodalys::Circuit ParseCircuit(const std::string &parts) {
    auto parsed = Nodalys::ParseNetlist("explain\n" + parts + ".end\n");
    REQUIRE(parsed.has_value());
    return std::move(parsed->CircuitInstance);
}

/// A 5 V source across two 1k resistors in series: nodes 1 and 2 plus the source branch.
const std::string DIVIDER_PARTS = "V1 in 0 DC 5\n"
                                  "R1 in out 1k\n"
                                  "R2 out 0 1k\n";

const Nodalys::ExplainEntry *
FindEntry(const std::vector<Nodalys::ExplainEntry> &entries, const int row, const int col) {
    const auto found = std::ranges::find_if(entries, [row, col](const Nodalys::ExplainEntry &entry) {
        return entry.Row == row && entry.Col == col;
    });
    return found != entries.end() ? &*found : nullptr;
}

} // namespace

TEST_CASE("The explain matrix labels the unknowns and holds the stamps of the parts", "[nodalys][explain]") {
    const Nodalys::Circuit circuit = ParseCircuit(DIVIDER_PARTS);
    const auto matrix = Nodalys::ExplainOperatingPointMatrix(circuit);
    REQUIRE(matrix.has_value());
    REQUIRE(matrix->Unknowns.size() == 3);
    CHECK(matrix->Unknowns[0] == "V(1)");
    CHECK(matrix->Unknowns[1] == "V(2)");
    CHECK(matrix->Unknowns[2] == "I(V1)");
    REQUIRE(matrix->Solution.size() == 3);
    CHECK_THAT(matrix->Solution[0], Catch::Matchers::WithinAbs(5.0, 1e-7));
    CHECK_THAT(matrix->Solution[1], Catch::Matchers::WithinAbs(2.5, 1e-7));
    CHECK_THAT(std::abs(matrix->Solution[2]), Catch::Matchers::WithinAbs(2.5e-3, 1e-7));

    // R1 couples the two nodes with 1 mS; R2 loads node 2; the source fixes node 1 through its branch
    const Nodalys::ExplainEntry *r1_diagonal = FindEntry(matrix->Entries, 0, 0);
    REQUIRE(r1_diagonal != nullptr);
    CHECK_THAT(r1_diagonal->Value, Catch::Matchers::WithinAbs(1e-3, 1e-7));
    const Nodalys::ExplainEntry *r1_coupling = FindEntry(matrix->Entries, 0, 1);
    REQUIRE(r1_coupling != nullptr);
    CHECK_THAT(r1_coupling->Value, Catch::Matchers::WithinAbs(-1e-3, 1e-7));
    REQUIRE(matrix->Rhs.size() == 3);
    CHECK_THAT(matrix->Rhs[2], Catch::Matchers::WithinAbs(5.0, 1e-7));

    // One stamp per device, in circuit order, and the resistors stamp only their own conductances
    REQUIRE(matrix->Stamps.size() == 3);
    CHECK(matrix->Stamps[0].Element == "V1");
    CHECK(matrix->Stamps[1].Element == "R1");
    CHECK(matrix->Stamps[2].Element == "R2");
    CHECK(matrix->Stamps[1].Entries.size() == 4);
    CHECK(matrix->Stamps[2].Entries.size() == 1);
    const Nodalys::ExplainEntry *r2 = FindEntry(matrix->Stamps[2].Entries, 1, 1);
    REQUIRE(r2 != nullptr);
    CHECK_THAT(r2->Value, Catch::Matchers::WithinAbs(1e-3, 1e-7));
}

TEST_CASE("The capacitor companion is the backward-Euler model of the first step", "[nodalys][explain]") {
    const Nodalys::Circuit circuit = ParseCircuit("V1 in 0 DC 5\nR1 in out 1k\nC1 out 0 1u\n");
    const auto companions = Nodalys::ExplainFirstStepCompanions(circuit, 1e-6);
    REQUIRE(companions.has_value());
    REQUIRE(companions->size() == 1);
    const Nodalys::CapacitorCompanion &cap = companions->front();
    CHECK(cap.Element == "C1");
    CHECK_THAT(cap.Capacitance, Catch::Matchers::WithinAbs(1e-6, 1e-12));
    // No DC current flows, so the capacitor starts at the full source voltage
    CHECK_THAT(cap.Voltage, Catch::Matchers::WithinAbs(5.0, 1e-7));
    CHECK_THAT(cap.Conductance, Catch::Matchers::WithinAbs(1.0, 1e-7));
    CHECK_THAT(cap.EquivalentCurrent, Catch::Matchers::WithinAbs(-5.0, 1e-7));
}

TEST_CASE("The explain refuses a non-positive step and a circuit without an operating point", "[nodalys][explain]") {
    const Nodalys::Circuit circuit = ParseCircuit(DIVIDER_PARTS);
    CHECK_FALSE(Nodalys::ExplainFirstStepCompanions(circuit, 0.0).has_value());
    CHECK_FALSE(Nodalys::ExplainFirstStepCompanions(circuit, -1e-6).has_value());

    // An empty circuit has nothing to compile, so there is no system to explain
    const Nodalys::Circuit empty = ParseCircuit("");
    CHECK_FALSE(Nodalys::ExplainOperatingPointMatrix(empty).has_value());
}
