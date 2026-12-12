/**
 * @file    ac_analysis_tests.cpp
 * @brief   Tests that the parallel AC sweep reproduces the serial one bitwise, since every frequency is an
 *          independent solve written back by index.
 */

#include <catch2/catch_test_macros.hpp>

#include "analyses/analyses.h"
#include "api/circuit_impl.h"
#include "mna/batched_solve.h"
#include "mna/mna_system.h"

#include <nodalys/nodalys.h>

#include <complex>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace {

/// A series RLC low-pass driven by a unit AC source; the resonance makes the phasors vary sharply across the sweep.
const std::string RLC_PARTS = "V1 in 0 DC 0 AC 1\n"
                              "R1 in a 10\n"
                              "L1 a b 1m\n"
                              "C1 b 0 100n\n";

/// An RC ladder with several nodes, so the per-node result vectors are exercised too.
const std::string LADDER_PARTS = "V1 in 0 DC 0 AC 1\n"
                                 "R1 in n1 1k\n"
                                 "C1 n1 0 10n\n"
                                 "R2 n1 n2 1k\n"
                                 "C2 n2 0 10n\n"
                                 "R3 n2 n3 1k\n"
                                 "C3 n3 0 10n\n";

Nodalys::Circuit ParseCircuit(const std::string &parts, const std::string &directive) {
    auto parsed = Nodalys::ParseNetlist("ac_equiv\n" + parts + directive + "\n.end\n");
    REQUIRE(parsed.has_value());
    return std::move(parsed->CircuitInstance);
}

Nodalys::AcSweepResult
RunSweep(const Nodalys::Circuit &circuit, const Nodalys::AcSweepConfig &config, const std::size_t max_threads) {
    auto run = Nodalys::CircuitAccess::CloneForRun(circuit);
    REQUIRE(run.has_value());
    auto result = Nodalys::ComputeACSweep(*run, config, Nodalys::ConvergenceOptions{}, nullptr, max_threads);
    REQUIRE(result.has_value());
    return std::move(*result);
}

void CheckSameSweep(const Nodalys::AcSweepResult &serial, const Nodalys::AcSweepResult &parallel) {
    REQUIRE(serial.Frequencies == parallel.Frequencies);
    REQUIRE(serial.NodeMagnitudesDecibels == parallel.NodeMagnitudesDecibels);
    REQUIRE(serial.NodePhasesDegrees == parallel.NodePhasesDegrees);
    REQUIRE(serial.CurrentMagnitudesDecibels.size() == parallel.CurrentMagnitudesDecibels.size());
    REQUIRE(serial.CurrentPhasesDegrees.size() == parallel.CurrentPhasesDegrees.size());
    for (std::size_t index = 0; index < serial.CurrentMagnitudesDecibels.size(); ++index) {
        CHECK(serial.CurrentMagnitudesDecibels[index].Name == parallel.CurrentMagnitudesDecibels[index].Name);
        CHECK(serial.CurrentMagnitudesDecibels[index].Values == parallel.CurrentMagnitudesDecibels[index].Values);
        CHECK(serial.CurrentPhasesDegrees[index].Name == parallel.CurrentPhasesDegrees[index].Name);
        CHECK(serial.CurrentPhasesDegrees[index].Values == parallel.CurrentPhasesDegrees[index].Values);
    }
}

/// Above this angular frequency the stamp opens a slot the shared pattern lacks, drifting the sparsity pattern.
constexpr double DRIFT_OMEGA_THRESHOLD = 1e5;

/**
 * @brief A frequency stamp coupling the ends of the ladder above the threshold, as a dispersive device would.
 */
void StampDriftSlot(const void * /*context*/, const Nodalys::ComplexStamper &stamper, const double omega) {
    if (omega > DRIFT_OMEGA_THRESHOLD) {
        stamper.Add(0, 2, std::complex<double>(-1e-4, 0.0));
        stamper.Add(2, 0, std::complex<double>(-1e-4, 0.0));
    }
}

/**
 * @brief A three-node RC ladder: resistive DC matrix, capacitive reactive matrix, unit AC excitation at node 0.
 */
Nodalys::MnaSystem MakeLadderDc() {
    Nodalys::MnaSystem dc(3, 0);
    dc.AddA(0, 0, 2.0);
    dc.AddA(0, 1, -1.0);
    dc.AddA(1, 0, -1.0);
    dc.AddA(1, 1, 2.0);
    dc.AddA(1, 2, -1.0);
    dc.AddA(2, 1, -1.0);
    dc.AddA(2, 2, 2.0);
    return dc;
}

/**
 * @brief The reactive counterpart of MakeLadderDc, with the unit AC excitation.
 */
Nodalys::MnaSystem MakeLadderReactive() {
    Nodalys::MnaSystem reactive(3, 0);
    for (int node = 0; node < 3; ++node) {
        reactive.AddA(node, node, 1e-6);
    }
    reactive.AddRhs(0, 1.0);
    return reactive;
}

} // namespace

TEST_CASE("A parallel AC sweep of an RLC filter is bitwise identical to the serial one", "[nodalys][ac_analysis]") {
    const Nodalys::Circuit circuit = ParseCircuit(RLC_PARTS, ".ac dec 25 10 1e6");
    const Nodalys::AcSweepConfig config{.StartFrequency = 10.0,
                                        .StopFrequency = 1e6,
                                        .PointsPerDecade = 25,
                                        .SweepType = Nodalys::FrequencySweepType::DECADE};
    const Nodalys::AcSweepResult serial = RunSweep(circuit, config, 1);
    REQUIRE(serial.Frequencies.size() > 100);
    CheckSameSweep(serial, RunSweep(circuit, config, 4));
    CheckSameSweep(serial, RunSweep(circuit, config, 0));
}

TEST_CASE("A parallel AC sweep of an RC ladder is bitwise identical to the serial one", "[nodalys][ac_analysis]") {
    const Nodalys::Circuit circuit = ParseCircuit(LADDER_PARTS, ".ac dec 20 1 1e6");
    const Nodalys::AcSweepConfig config{.StartFrequency = 1.0,
                                        .StopFrequency = 1e6,
                                        .PointsPerDecade = 20,
                                        .SweepType = Nodalys::FrequencySweepType::DECADE};
    const Nodalys::AcSweepResult serial = RunSweep(circuit, config, 1);
    REQUIRE(serial.Frequencies.size() > 100);
    CheckSameSweep(serial, RunSweep(circuit, config, 4));
}

TEST_CASE("A single-frequency AC sweep runs serially and matches itself", "[nodalys][ac_analysis]") {
    const Nodalys::Circuit circuit = ParseCircuit(RLC_PARTS, ".ac lin 1 1k 1k");
    const Nodalys::AcSweepConfig config{.StartFrequency = 1e3,
                                        .StopFrequency = 1e3,
                                        .PointsPerDecade = 1,
                                        .SweepType = Nodalys::FrequencySweepType::LINEAR};
    const Nodalys::AcSweepResult serial = RunSweep(circuit, config, 1);
    REQUIRE(serial.Frequencies.size() == 1);
    CheckSameSweep(serial, RunSweep(circuit, config, 0));
}

TEST_CASE("The batched AC solve computes one symbolic ordering for the whole frequency sweep",
          "[nodalys][ac_analysis]") {
    const Nodalys::MnaSystem dc = MakeLadderDc();
    const Nodalys::MnaSystem reactive = MakeLadderReactive();
    const std::vector<double> omegas = {1e3, 1e4, 1e5, 1e6, 1e7, 1e8};

    for (const std::size_t max_threads : {std::size_t{1}, std::size_t{4}, std::size_t{0}}) {
        std::vector<std::vector<std::complex<double>>> solutions;
        Nodalys::BatchedSolveReport report;
        REQUIRE(Nodalys::SolveAcBatch(dc, reactive, omegas, {.MaxThreads = max_threads}, solutions, report));
        CHECK(report.SymbolicAnalysisCount == 1);
        CHECK_FALSE(report.FirstFailure.has_value());
        for (std::size_t point = 0; point < omegas.size(); ++point) {
            std::vector<std::complex<double>> serial;
            REQUIRE(dc.SolveAc(reactive, omegas[point], serial));
            CHECK(solutions[point] == serial);
        }
    }
}

TEST_CASE("An AC sweep whose frequency stamp drifts the pattern is bitwise identical on any team size",
          "[nodalys][ac_analysis]") {
    const Nodalys::MnaSystem dc = MakeLadderDc();
    Nodalys::MnaSystem reactive = MakeLadderReactive();
    reactive.AddFrequencyStamp({.Stamp = StampDriftSlot, .Context = nullptr});
    const std::vector<double> omegas = {1e3, 1e4, 1e5, 1e6, 1e7, 1e8};

    std::vector<std::vector<std::complex<double>>> serial;
    Nodalys::BatchedSolveReport serial_report;
    REQUIRE(Nodalys::SolveAcBatch(dc, reactive, omegas, {.MaxThreads = 1}, serial, serial_report));
    CHECK(serial_report.SymbolicAnalysisCount == 2);
    CHECK_FALSE(serial_report.FirstFailure.has_value());

    for (const std::size_t max_threads : {std::size_t{2}, std::size_t{4}, std::size_t{0}}) {
        std::vector<std::vector<std::complex<double>>> solutions;
        Nodalys::BatchedSolveReport report;
        REQUIRE(Nodalys::SolveAcBatch(dc, reactive, omegas, {.MaxThreads = max_threads}, solutions, report));
        CHECK(report.SymbolicAnalysisCount == 2);
        CHECK(solutions == serial);
    }
    // Every drifting frequency opens the same slot, so the union pattern equals each drifted pattern and the union
    // ordering equals the one the per-frequency solve derives: the whole sweep stays bitwise, drift included.
    for (std::size_t point = 0; point < omegas.size(); ++point) {
        std::vector<std::complex<double>> reference;
        REQUIRE(dc.SolveAc(reactive, omegas[point], reference));
        CHECK(serial[point] == reference);
    }
}
