/**
 * @file    result_store_tests.cpp
 * @brief   Tests for the store of the simulation results: versions, chunks of a transient, steps and what a change of
 *          the circuit drops.
 */

#include "results/result_store.h"
#include "test_printers.h"
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <string>
#include <vector>

TEST_CASE("Each analysis has its own results version", "[result_store]") {
    GUI::ResultStore results;
    const std::size_t transient_version = results.GetTransientVersion();
    const std::size_t sweep_version = results.GetACSweepVersion();

    results.SetTransient(Core::Transient{});
    CHECK(results.GetTransientVersion() != transient_version);
    CHECK(results.GetACSweepVersion() == sweep_version);

    results.SetACSweep(Core::ACSweep{});
    results.SetOperatingPoint(Core::OperatingPoint{});
    CHECK(results.GetACSweepVersion() != sweep_version);
}

TEST_CASE("Chunks of a transient make the result grow, and only the first counts as a new result", "[result_store]") {
    GUI::ResultStore results;
    const auto make_chunk = [](const std::vector<double> &times) {
        Core::Transient chunk;
        chunk.Times = times;
        chunk.NodeVoltages = {std::vector<double>(times.size(), 0.0), times};
        chunk.Currents = {{"R1", times}};
        return chunk;
    };

    results.AppendTransient(make_chunk({0.0, 1.0}));
    REQUIRE(results.GetTransient().has_value());
    // A transient that is still being made is not complete
    CHECK_FALSE(results.GetTransient()->IsComplete);
    const std::size_t result_version = results.GetTransientVersion();
    const std::size_t data_version = results.GetTransientDataVersion();

    results.AppendTransient(make_chunk({2.0, 3.0}));
    CHECK(results.GetTransient()->Times == std::vector<double>{0.0, 1.0, 2.0, 3.0});
    CHECK(results.GetTransient()->NodeVoltages[1] == std::vector<double>{0.0, 1.0, 2.0, 3.0});
    CHECK(results.GetTransient()->Currents[0].Values == std::vector<double>{0.0, 1.0, 2.0, 3.0});
    CHECK(results.GetTransientVersion() == result_version);
    CHECK(results.GetTransientDataVersion() == data_version + 1);

    // A chunk made for another circuit, with other nodes or other currents, is dropped
    Core::Transient other = make_chunk({4.0});
    other.NodeVoltages.push_back({4.0});
    results.AppendTransient(other);
    other = make_chunk({4.0});
    other.Currents[0].Name = "R2";
    results.AppendTransient(other);
    CHECK(results.GetTransient()->Times.size() == 4);
    CHECK(results.GetTransientDataVersion() == data_version + 1);

    // The whole run replaces what the chunks made, as a new result
    results.SetTransient(make_chunk({0.0, 5.0}));
    CHECK(results.GetTransient()->IsComplete);
    CHECK(results.GetTransientVersion() == result_version + 1);
    CHECK(results.GetTransientDataVersion() == data_version + 2);
}

TEST_CASE("A change of the circuit drops every result, and each drop is kept apart from a new result",
          "[result_store]") {
    GUI::ResultStore results;
    results.SetOperatingPoint(Core::OperatingPoint{{0.0, 5.0}});
    results.SetTransient(Core::Transient{});
    results.SetACSweep(Core::ACSweep{});
    results.SetDCSweep(Core::DCSweep{});
    results.SetNoise(Core::Noise{});
    results.SetTransferFunction(Core::TransferFunction{});
    results.SetSensitivity(Core::Sensitivity{});
    results.SetPoleZero(Core::PoleZero{});
    results.SetSParameters(Core::SParameters{});
    results.SetTruthTable(Core::TruthTable{});
    results.SetHarmonicBalance(Core::HarmonicBalance{});
    results.SetMonteCarlo(GUI::MonteCarloTable{});

    results.OnCircuitChanged();

    CHECK_FALSE(results.GetOperatingPoint());
    CHECK_FALSE(results.GetTransient());
    CHECK_FALSE(results.GetACSweep());
    CHECK_FALSE(results.GetDCSweep());
    CHECK_FALSE(results.GetNoise());
    CHECK_FALSE(results.GetTransferFunction());
    CHECK_FALSE(results.GetSensitivity());
    CHECK_FALSE(results.GetPoleZero());
    CHECK_FALSE(results.GetSParameters());
    CHECK_FALSE(results.GetTruthTable());
    CHECK_FALSE(results.GetHarmonicBalance());
    CHECK_FALSE(results.GetMonteCarlo());
}

TEST_CASE("A change in a live run keeps the transient and drops the other results", "[result_store]") {
    GUI::ResultStore results;
    results.SetTransient(Core::Transient{.Times = {0.0}, .NodeVoltages = {}, .Currents = {}, .Warnings = {}});
    results.SetOperatingPoint(Core::OperatingPoint{});
    results.SetMonteCarlo(GUI::MonteCarloTable{});
    const std::size_t transient_version = results.GetTransientVersion();
    const std::size_t monte_carlo_version = results.GetMonteCarloVersion();

    results.OnLiveChanged();

    CHECK(results.GetTransient().has_value());
    CHECK(results.GetTransientVersion() == transient_version);
    CHECK_FALSE(results.GetOperatingPoint().has_value());
    CHECK_FALSE(results.GetMonteCarlo().has_value());
    // Dropping the table is a change the windows see
    CHECK(results.GetMonteCarloVersion() != monte_carlo_version);
}

TEST_CASE("A stepped transient shows the selected step and a single run replaces the steps", "[result_store]") {
    GUI::ResultStore results;
    GUI::StepFamily<Core::Transient> steps{
        .Parameter = "R1",
        .Unit = "Ohm",
        .Values = {1e3, 2e3},
        .Results = {Core::Transient{.Times = {0.0}}, Core::Transient{.Times = {0.0, 1.0}}},
        .Selected = 0};
    results.SetTransientSteps(steps);
    REQUIRE(results.GetTransient().has_value());
    CHECK(results.GetTransient()->Times.size() == 1);

    const std::size_t data_version = results.GetTransientDataVersion();
    results.SelectTransientStep(1);
    CHECK(results.GetTransient()->Times.size() == 2);
    CHECK(results.GetTransientSteps()->Selected == 1);
    CHECK(results.GetTransientDataVersion() != data_version);
    // A step out of range is ignored
    results.SelectTransientStep(9);
    CHECK(results.GetTransientSteps()->Selected == 1);

    results.SetTransient(Core::Transient{});
    CHECK_FALSE(results.GetTransientSteps().has_value());
}

TEST_CASE("A stepped AC sweep shows the selected step", "[result_store]") {
    GUI::ResultStore results;
    Core::ACSweep first;
    first.Frequencies = {1.0};
    Core::ACSweep second;
    second.Frequencies = {1.0, 2.0};
    results.SetACSweepSteps({.Parameter = "C1", .Unit = "F", .Values = {1e-9, 2e-9}, .Results = {first, second}});
    REQUIRE(results.GetACSweep().has_value());
    CHECK(results.GetACSweep()->Frequencies.size() == 1);

    const std::size_t version = results.GetACSweepVersion();
    results.SelectACSweepStep(1);
    CHECK(results.GetACSweep()->Frequencies.size() == 2);
    CHECK(results.GetACSweepVersion() != version);
}

TEST_CASE("Storing a trace drops the table of an earlier Monte Carlo analysis", "[result_store]") {
    GUI::ResultStore results;
    results.SetMonteCarlo(GUI::MonteCarloTable{});
    REQUIRE(results.GetMonteCarlo().has_value());

    results.SetDCSweep(Core::DCSweep{});

    CHECK_FALSE(results.GetMonteCarlo().has_value());
}

TEST_CASE("A DC and an AC sensitivity replace each other, and the AC one is read at its -3 dB point at first",
          "[result_store]") {
    GUI::ResultStore results;
    const std::size_t version = results.GetSensitivityVersion();

    results.SetSensitivity(Core::Sensitivity{});
    CHECK(results.GetSensitivity().has_value());
    CHECK(results.GetSensitivityVersion() == version + 1);

    // A low-pass response of 1, 0.9, 0.5 and 0.1 falls under 1/sqrt(2) between the second and the third frequency
    Core::ACSensitivity ac;
    ac.Frequencies = {10.0, 100.0, 1e3, 1e4};
    ac.Output = {1.0, 0.9, 0.5, 0.1};
    results.SetACSensitivity(ac);
    CHECK_FALSE(results.GetSensitivity().has_value());
    REQUIRE(results.GetACSensitivity().has_value());
    CHECK(results.GetSensitivityVersion() == version + 2);
    CHECK(results.GetACSensitivityFrequency() == 1);

    results.SetACSensitivityFrequency(3);
    CHECK(results.GetACSensitivityFrequency() == 3);

    results.SetSensitivity(Core::Sensitivity{});
    CHECK_FALSE(results.GetACSensitivity().has_value());
    CHECK(results.GetSensitivityVersion() == version + 3);
}

TEST_CASE("A change of the circuit drops the AC sensitivity too", "[result_store]") {
    GUI::ResultStore results;
    Core::ACSensitivity ac;
    ac.Frequencies = {1.0};
    ac.Output = {1.0};
    results.SetACSensitivity(ac);

    results.OnCircuitChanged();

    CHECK_FALSE(results.GetACSensitivity().has_value());
}

TEST_CASE("Any analysis tells whether it has a result, and the sensitivity has one with either kind",
          "[result_store]") {
    GUI::ResultStore results;
    CHECK_FALSE(results.HasResult(GUI::Analysis::TRANSIENT));
    results.SetTransient(Core::Transient{});
    CHECK(results.HasResult(GUI::Analysis::TRANSIENT));
    CHECK_FALSE(results.HasResult(GUI::Analysis::AC_SWEEP));

    CHECK_FALSE(results.HasResult(GUI::Analysis::SENSITIVITY));
    results.SetSensitivity(Core::Sensitivity{});
    CHECK(results.HasResult(GUI::Analysis::SENSITIVITY));
    Core::ACSensitivity ac;
    ac.Frequencies = {1.0};
    ac.Output = {1.0};
    results.SetACSensitivity(ac);
    CHECK(results.HasResult(GUI::Analysis::SENSITIVITY));
}

TEST_CASE("Clearing an analysis drops only its result, as storing none would", "[result_store]") {
    GUI::ResultStore results;
    results.SetTransient(Core::Transient{});
    results.SetACSweep(Core::ACSweep{});
    const std::size_t version = results.GetTransientVersion();

    results.Clear(GUI::Analysis::TRANSIENT);
    CHECK_FALSE(results.GetTransient().has_value());
    CHECK(results.GetTransientVersion() != version);
    CHECK(results.GetACSweep().has_value());

    // The sensitivity drops both kinds, each of which counts as a new result
    results.SetSensitivity(Core::Sensitivity{});
    const std::size_t sensitivity_version = results.GetSensitivityVersion();
    results.Clear(GUI::Analysis::SENSITIVITY);
    CHECK_FALSE(results.HasResult(GUI::Analysis::SENSITIVITY));
    CHECK(results.GetSensitivityVersion() == sensitivity_version + 2);
}

TEST_CASE("The warnings of an analysis are those of its result, and the sensitivity reads its AC kind",
          "[result_store]") {
    GUI::ResultStore results;
    CHECK(results.GetWarnings(GUI::Analysis::TRANSIENT).empty());

    Core::Transient transient;
    transient.Warnings = {"Q1 past its maximum voltage"};
    results.SetTransient(transient);
    CHECK(results.GetWarnings(GUI::Analysis::TRANSIENT) == std::vector<std::string>{"Q1 past its maximum voltage"});
    CHECK(results.GetWarnings(GUI::Analysis::OPERATING_POINT).empty());

    Core::ACSensitivity ac;
    ac.Frequencies = {1.0};
    ac.Output = {1.0};
    ac.Warnings = {"No response at the output"};
    results.SetACSensitivity(ac);
    CHECK(results.GetWarnings(GUI::Analysis::SENSITIVITY) == std::vector<std::string>{"No response at the output"});

    // A DC sensitivity carries no warnings, and replaces the AC one
    results.SetSensitivity(Core::Sensitivity{});
    CHECK(results.GetWarnings(GUI::Analysis::SENSITIVITY).empty());
}

TEST_CASE("A two-dimensional transient shows the selected pair and keeps the inner pick across outer values",
          "[result_store]") {
    GUI::ResultStore results;
    const GUI::StepFamily<Core::Transient> first_inner{
        .Parameter = "C1",
        .Unit = "F",
        .Values = {1e-9, 2e-9},
        .Results = {Core::Transient{.Times = {0.0}}, Core::Transient{.Times = {0.0, 1.0}}},
        .Selected = 0};
    GUI::StepFamily<Core::Transient> second_inner = first_inner;
    second_inner.Results = {Core::Transient{.Times = {0.0, 1.0, 2.0}}, Core::Transient{.Times = {0.0, 1.0, 2.0, 3.0}}};
    results.SetTransientGrid({.Parameter = "R1",
                              .Unit = "Ohm",
                              .Values = {1e3, 2e3},
                              .Families = {first_inner, second_inner},
                              .Selected = 0});
    REQUIRE(results.GetTransient().has_value());
    CHECK(results.GetTransient()->Times.size() == 1);
    REQUIRE(results.GetTransientGrid().has_value());
    REQUIRE(results.GetTransientSteps().has_value());
    CHECK(results.GetTransientSteps()->Parameter == "C1");

    // The inner pick travels with the outer value: switching keeps it, and the grid remembers it
    results.SelectTransientStep(1);
    CHECK(results.GetTransient()->Times.size() == 2);
    results.SelectTransientOuterStep(1);
    CHECK(results.GetTransient()->Times.size() == 4);
    CHECK(results.GetTransientSteps()->Selected == 1);
    CHECK(results.GetTransientGrid()->Families[1].Selected == 1);
    results.SelectTransientOuterStep(0);
    CHECK(results.GetTransient()->Times.size() == 2);
    // Out of range is ignored
    results.SelectTransientOuterStep(9);
    CHECK(results.GetTransientGrid()->Selected == 0);

    // A single run replaces the grid, and a change of the circuit drops it
    results.SetTransient(Core::Transient{});
    CHECK_FALSE(results.GetTransientGrid().has_value());
    CHECK_FALSE(results.GetTransientSteps().has_value());
    results.SetTransientGrid(
        {.Parameter = "R1", .Unit = "Ohm", .Values = {1e3}, .Families = {first_inner}, .Selected = 0});
    results.OnCircuitChanged();
    CHECK_FALSE(results.GetTransientGrid().has_value());
}

TEST_CASE("A two-dimensional AC sweep shows the selected pair", "[result_store]") {
    GUI::ResultStore results;
    Core::ACSweep first;
    first.Frequencies = {1.0};
    Core::ACSweep second;
    second.Frequencies = {1.0, 2.0};
    const GUI::StepFamily<Core::ACSweep> inner{.Parameter = "C1",
                                               .Unit = "F",
                                               .Values = {1e-9, 2e-9},
                                               .Results = {first, second},
                                               .Selected = 0};
    results.SetACSweepGrid(
        {.Parameter = "R1", .Unit = "Ohm", .Values = {1e3, 2e3}, .Families = {inner, inner}, .Selected = 0});
    REQUIRE(results.GetACSweep().has_value());
    CHECK(results.GetACSweep()->Frequencies.size() == 1);

    const std::size_t version = results.GetACSweepVersion();
    results.SelectACSweepStep(1);
    results.SelectACSweepOuterStep(1);
    CHECK(results.GetACSweep()->Frequencies.size() == 2);
    CHECK(results.GetACSweepVersion() != version);
    CHECK(results.GetACSweepGrid()->Families[1].Selected == 1);

    results.SetACSweep(Core::ACSweep{});
    CHECK_FALSE(results.GetACSweepGrid().has_value());
}

TEST_CASE("A two-dimensional operating point shows the selected pair", "[result_store]") {
    GUI::ResultStore results;
    const GUI::StepFamily<Core::OperatingPoint> inner{
        .Parameter = "T",
        .Unit = "degC",
        .Values = {0.0, 85.0},
        .Results = {Core::OperatingPoint{.NodeVoltages = {0.0, 1.0}}, Core::OperatingPoint{.NodeVoltages = {0.0, 2.0}}},
        .Selected = 0};
    results.SetOperatingPointGrid(
        {.Parameter = "R1", .Unit = "Ohm", .Values = {1e3, 2e3}, .Families = {inner, inner}, .Selected = 0});
    REQUIRE(results.GetOperatingPoint().has_value());
    CHECK(results.GetOperatingPoint()->NodeVoltages[1] == 1.0);
    results.SelectOperatingPointOuterStep(1);
    results.SelectOperatingPointStep(1);
    CHECK(results.GetOperatingPoint()->NodeVoltages[1] == 2.0);
    CHECK(results.GetOperatingPointGrid()->Families[1].Selected == 1);
    results.SetOperatingPoint(Core::OperatingPoint{});
    CHECK_FALSE(results.GetOperatingPointGrid().has_value());
}
