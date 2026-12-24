/**
 * @file    ai_summary_tests.cpp
 * @brief   Tests for the AI circuit and results summary formatter.
 */

#include "results/ai_summary.h"

#include "circuit/components/capacitor.h"
#include "circuit/components/net_label.h"
#include "circuit/components/source.h"
#include "results/result_store.h"
#include "schematic/element_factory.h"
#include "schematic/schematic.h"
#include "schematic/simulation_settings.h"
#include "simulation/simulation_results.h"
#include "test_printers.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cmath>
#include <complex>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

namespace {

using Catch::Matchers::ContainsSubstring;

void BuildDividerSchematic(GUI::Schematic &schematic) {
    schematic.Clear();
    auto source = GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {0, 0}, GUI::Rotation::R0);
    auto resistor = GUI::CreateElement(Core::ComponentType::RESISTOR, {10, 0}, GUI::Rotation::R90);
    auto ground = GUI::CreateElement(Core::ComponentType::GROUND, {0, 6}, GUI::Rotation::R0);
    const std::vector<GUI::GridPoint> src_terms = source->GetTerminals();
    const std::vector<GUI::GridPoint> res_terms = resistor->GetTerminals();
    const GUI::GridPoint gnd_term = ground->GetTerminals().front();
    const GUI::GridPoint src_top = src_terms[0].Y < src_terms[1].Y ? src_terms[0] : src_terms[1];
    const GUI::GridPoint src_bot = src_terms[0].Y < src_terms[1].Y ? src_terms[1] : src_terms[0];
    const GUI::GridPoint res_top = res_terms[0].Y < res_terms[1].Y ? res_terms[0] : res_terms[1];
    const GUI::GridPoint res_bot = res_terms[0].Y < res_terms[1].Y ? res_terms[1] : res_terms[0];
    auto label = GUI::CreateElement(Core::ComponentType::NET_LABEL, res_top, GUI::Rotation::R0);
    static_cast<Core::NetLabel &>(label->GetComponent()).SetNet("OUT");
    schematic.AddElement(std::move(source));
    schematic.AddElement(std::move(resistor));
    schematic.AddElement(std::move(ground));
    schematic.AddElement(std::move(label));
    schematic.AddWire(src_top, res_top);
    schematic.AddWire(src_bot, gnd_term);
    schematic.AddWire(res_bot, {res_bot.X, gnd_term.Y});
    schematic.AddWire({res_bot.X, gnd_term.Y}, gnd_term);
    const std::optional<int> out_node = schematic.GetConnectivity().FindNodeOfNet("OUT");
    REQUIRE(out_node.has_value());
    REQUIRE(*out_node > 0);
    schematic.SetVoltageMeasured(*out_node, true);
    schematic.GetMeasurements().SetCurrentMeasured("R1", true);
}

void SelectAnalysis(GUI::Schematic &schematic, const GUI::Analysis analysis) {
    GUI::SimulationSettings settings = schematic.GetSimulationSettings();
    settings.Selected = analysis;
    schematic.SetSimulationSettings(settings);
}

} // namespace

TEST_CASE("Empty schematic with no results summarizes cleanly without raw vectors", "[ai_summary]") {
    const GUI::Schematic schematic;
    const GUI::ResultStore results;

    const std::string summary = GUI::BuildAiSummary(schematic, results);
    CHECK_THAT(summary, ContainsSubstring("# Circuit Summary: Untitled"));
    CHECK_THAT(summary, ContainsSubstring("Backend:"));
    CHECK_THAT(summary, ContainsSubstring("(empty circuit)"));
    CHECK_THAT(summary, ContainsSubstring("No results available yet."));
}

TEST_CASE("Operating point summary includes netlist, settings, and node/current table", "[ai_summary]") {
    GUI::Schematic schematic;
    BuildDividerSchematic(schematic);
    schematic.MarkSaved("/tmp/divider.imcsim");
    GUI::SimulationSettings settings = schematic.GetSimulationSettings();
    settings.Selected = GUI::Analysis::OPERATING_POINT;
    settings.Solver.NominalTemperatureCelsius = 50.0;
    schematic.SetSimulationSettings(settings);

    GUI::ResultStore results;
    Core::OperatingPoint op;
    op.NodeVoltages = {0.0, 5.0};
    op.Currents = {{.Name = "R1", .Current = 5e-3}};
    results.SetOperatingPoint(op);

    const std::string summary = GUI::BuildAiSummary(schematic, results);
    CHECK_THAT(summary, ContainsSubstring("# Circuit Summary: divider.imcsim"));
    CHECK_THAT(summary, ContainsSubstring("50"));
    CHECK_THAT(summary, ContainsSubstring("```spice"));
    CHECK_THAT(summary, ContainsSubstring("R1 "));
    CHECK_THAT(summary, ContainsSubstring("Analysis: Operating point"));
    CHECK_THAT(summary, ContainsSubstring("V(OUT)"));
    CHECK_THAT(summary, ContainsSubstring("5V"));
    CHECK_THAT(summary, ContainsSubstring("I(R1)"));
    CHECK_THAT(summary, ContainsSubstring("5mA"));
    // Operating point should appear once when selected, not duplicated
    const std::size_t first = summary.find("V(OUT)");
    REQUIRE(first != std::string::npos);
    CHECK(summary.find("V(OUT)", first + 1) == std::string::npos);
}

TEST_CASE("Transient summary reports statistics for measured traces without dumping raw samples", "[ai_summary]") {
    GUI::Schematic schematic;
    BuildDividerSchematic(schematic);
    SelectAnalysis(schematic, GUI::Analysis::TRANSIENT);

    GUI::ResultStore results;
    Core::Transient transient;
    constexpr std::size_t SAMPLES = 64;
    for (std::size_t idx = 0; idx < SAMPLES; ++idx) {
        const double t = static_cast<double>(idx) * 1e-4;
        const double v = 1.0 + std::sin(2.0 * std::numbers::pi * 1000.0 * t);
        transient.Times.push_back(t);
        transient.NodeVoltages.resize(2);
        transient.NodeVoltages[0].push_back(0.0);
        transient.NodeVoltages[1].push_back(v);
    }
    transient.Currents.push_back({.Name = "R1", .Values = std::vector<double>(SAMPLES, 2e-3)});
    transient.IsComplete = true;
    results.SetTransient(transient);

    const std::string summary = GUI::BuildAiSummary(schematic, results);
    CHECK_THAT(summary, ContainsSubstring("Analysis: Transient"));
    CHECK_THAT(summary, ContainsSubstring("UIC: no"));
    CHECK_THAT(summary, ContainsSubstring("64 samples, complete"));
    CHECK_THAT(summary, ContainsSubstring("V(OUT)"));
    CHECK_THAT(summary, ContainsSubstring("I(R1)"));
    CHECK_THAT(summary, ContainsSubstring("Pk-Pk"));
    CHECK_THAT(summary, ContainsSubstring("RMS"));
    // Distinct raw sample value from middle of vector must not be dumped verbatim
    CHECK(summary.find("0.0007") == std::string::npos);
}

TEST_CASE("AC sweep summary reports gain and bandwidth without raw frequency dump", "[ai_summary]") {
    GUI::Schematic schematic;
    BuildDividerSchematic(schematic);
    SelectAnalysis(schematic, GUI::Analysis::AC_SWEEP);

    GUI::ResultStore results;
    Core::ACSweep ac;
    ac.Frequencies = {10.0, 100.0, 1000.0, 10000.0, 100000.0};
    ac.NodeMagnitudesDecibels = {{}, {0.0, -0.5, -3.0, -20.0, -40.0}};
    ac.NodePhasesDegrees = {{}, {0.0, -10.0, -45.0, -84.0, -89.0}};
    ac.CurrentMagnitudesDecibels = {{.Name = "R1", .Values = {-60.0, -60.5, -63.0, -80.0, -100.0}}};
    ac.CurrentPhasesDegrees = {{.Name = "R1", .Values = {0.0, -10.0, -45.0, -84.0, -89.0}}};
    results.SetACSweep(ac);

    const std::string summary = GUI::BuildAiSummary(schematic, results);
    CHECK_THAT(summary, ContainsSubstring("Analysis: AC sweep"));
    CHECK_THAT(summary, ContainsSubstring("10Hz to 100kHz (5 points, complete)"));
    CHECK_THAT(summary, ContainsSubstring("Peak Gain"));
    CHECK_THAT(summary, ContainsSubstring("0.00 dB"));
    CHECK_THAT(summary, ContainsSubstring("-3 dB High"));
    CHECK_THAT(summary, ContainsSubstring("1kHz"));
}

TEST_CASE("DC sweep, Noise, Transfer function, Pole-Zero, and Truth table summaries format cleanly", "[ai_summary]") {
    GUI::Schematic schematic;
    BuildDividerSchematic(schematic);
    GUI::ResultStore results;

    SECTION("DC sweep") {
        Core::DCSweep dc;
        dc.SweptSource = "V1";
        dc.SweptUnit = "V";
        dc.SweptValues = {0.0, 2.5, 5.0};
        dc.SteppedSource = "I1";
        dc.SteppedUnit = "A";
        dc.Curves.push_back({.StepValue = 1e-3,
                             .NodeVoltages = {{0.0, 0.0, 0.0}, {0.0, 2.5, 5.0}},
                             .Currents = {{.Name = "R1", .Values = {0.0, 2.5e-3, 5e-3}}}});
        dc.Curves.push_back({.StepValue = 2e-3,
                             .NodeVoltages = {{0.0, 0.0, 0.0}, {0.0, 3.0, 6.0}},
                             .Currents = {{.Name = "R1", .Values = {0.0, 3e-3, 6e-3}}}});
        results.SetDCSweep(dc);

        const std::string summary = GUI::BuildAiSummary(schematic, results, GUI::Analysis::DC_SWEEP);
        CHECK_THAT(summary, ContainsSubstring("Swept: V1 from 0V to 5V (3 points, complete)"));
        CHECK_THAT(summary, ContainsSubstring("Stepped: I1 (2 curves)"));
        CHECK_THAT(summary, ContainsSubstring("V(OUT)"));
        CHECK_THAT(summary, ContainsSubstring("6V"));
    }

    SECTION("Noise") {
        Core::Noise noise;
        noise.OutputNode = 1;
        noise.InputSource = "V1";
        noise.InputUnit = "V";
        noise.Frequencies = {10.0, 1e3, 1e5};
        noise.OutputDensities = {1e-8, 1e-8, 1e-8};
        noise.InputDensities = {2e-8, 2e-8, 2e-8};
        noise.OutputTotal = 1e-5;
        noise.InputTotal = 2e-5;
        noise.Contributions = {{.Name = "R1", .OutputDensities = {8e-9, 8e-9, 8e-9}, .OutputTotal = 8e-6},
                               {.Name = "R2", .OutputDensities = {6e-9, 6e-9, 6e-9}, .OutputTotal = 6e-6}};
        results.SetNoise(noise);

        const std::string summary = GUI::BuildAiSummary(schematic, results, GUI::Analysis::NOISE);
        CHECK_THAT(summary, ContainsSubstring("Total output noise (V(OUT)): 10uV RMS"));
        CHECK_THAT(summary, ContainsSubstring("Total input-referred noise (V1): 20uV RMS"));
        CHECK_THAT(summary, ContainsSubstring("R1"));
        CHECK_THAT(summary, ContainsSubstring("64.00%"));
    }

    SECTION("Transfer function") {
        Core::TransferFunction tf;
        tf.OutputNode = 1;
        tf.InputSource = "V1";
        tf.InputUnit = "V";
        tf.Gain = 0.5;
        tf.InputImpedance = 2e3;
        tf.OutputImpedance = 500.0;
        results.SetTransferFunction(tf);

        const std::string summary = GUI::BuildAiSummary(schematic, results, GUI::Analysis::TRANSFER_FUNCTION);
        CHECK_THAT(summary, ContainsSubstring("From V1 to V(OUT)"));
        CHECK_THAT(summary, ContainsSubstring("Gain"));
        CHECK_THAT(summary, ContainsSubstring("Input impedance"));
        CHECK_THAT(summary, ContainsSubstring("Output impedance"));
    }

    SECTION("Pole-Zero") {
        Core::PoleZero pz;
        pz.OutputNode = 1;
        pz.InputSource = "V1";
        pz.InputUnit = "V";
        pz.CancelledPairs = 1;
        pz.Roots = {{.IsPole = true,
                     .Real = -1000.0,
                     .Imaginary = 0.0,
                     .NaturalFrequencyHertz = 159.15,
                     .QualityFactor = std::nullopt,
                     .DampingRatio = std::nullopt,
                     .IsRightHalfPlane = false}};
        results.SetPoleZero(pz);

        const std::string summary = GUI::BuildAiSummary(schematic, results, GUI::Analysis::POLE_ZERO);
        CHECK_THAT(summary, ContainsSubstring("1 pole-zero pair at the same place cancel"));
        CHECK_THAT(summary, ContainsSubstring("pole"));
        CHECK_THAT(summary, ContainsSubstring("LHP"));
    }

    SECTION("Truth table truncates past 32 rows") {
        Core::TruthTable tt;
        tt.InputNames = {"A", "B", "C", "D", "E", "F"};
        tt.InputLevels = {5.0, 5.0, 5.0, 5.0, 5.0, 5.0};
        tt.OutputNodes = {1};
        for (int row = 0; row < 40; ++row) {
            std::vector<bool> inputs;
            for (int bit = 5; bit >= 0; --bit) {
                inputs.push_back(((row >> bit) & 1) != 0);
            }
            tt.Rows.push_back({.InputsHigh = std::move(inputs), .OutputVoltages = {row % 2 == 0 ? 5.0 : 0.0}});
        }
        results.SetTruthTable(tt);

        const std::string summary = GUI::BuildAiSummary(schematic, results, GUI::Analysis::TRUTH_TABLE);
        CHECK_THAT(summary, ContainsSubstring("| A | B | C | D | E | F | V(OUT) |"));
        CHECK_THAT(summary, ContainsSubstring("truncated: showing 32 of 40 rows"));
    }
}

TEST_CASE("Warnings, diagnostic markers, and analysis override work together", "[ai_summary]") {
    GUI::Schematic schematic;
    BuildDividerSchematic(schematic);
    SelectAnalysis(schematic, GUI::Analysis::TRANSIENT);

    GUI::ResultStore results;
    Core::OperatingPoint op;
    op.NodeVoltages = {0.0, 5.0};
    op.Currents = {{.Name = "R1", .Current = 5e-3}};
    results.SetOperatingPoint(op);

    Core::LoopStability loop;
    loop.Probe = "V-LOOP";
    loop.Frequencies = {1.0, 1e3, 1e6};
    loop.UnityGainFrequency = 1e5;
    loop.PhaseMarginDegrees = 62.5;
    loop.PhaseCrossoverFrequency = 5e5;
    loop.GainMarginDecibels = 12.4;
    loop.Warnings = {"Loop probe warning"};
    results.SetLoopStability(loop);

    results.SetDiagnosticMarkers({{.Message = "Floating node", .IsError = true, .Node = 1, .ComponentNames = {"R1"}}});

    // Override selects Loop stability even though schematic settings select Transient
    const std::string summary = GUI::BuildAiSummary(schematic, results, GUI::Analysis::LOOP_STABILITY);
    CHECK_THAT(summary, ContainsSubstring("Analysis: Loop stability"));
    CHECK_THAT(summary, ContainsSubstring("Phase margin: 62.50 deg at 100kHz"));
    CHECK_THAT(summary, ContainsSubstring("Gain margin: 12.40 dB at 500kHz"));
    // Operating point is also included when available and target != OPERATING_POINT
    CHECK_THAT(summary, ContainsSubstring("### Operating Point"));
    CHECK_THAT(summary, ContainsSubstring("V(OUT)"));
    CHECK_THAT(summary, ContainsSubstring("## Warnings & Diagnostics"));
    CHECK_THAT(summary, ContainsSubstring("Loop probe warning"));
    CHECK_THAT(summary, ContainsSubstring("[Error] Floating node (node V(OUT)) (parts: R1)"));
}

TEST_CASE("Sensitivity, S-Parameters, Harmonic balance, and Monte Carlo summaries format cleanly", "[ai_summary]") {
    GUI::Schematic schematic;
    BuildDividerSchematic(schematic);
    GUI::ResultStore results;

    SECTION("DC sensitivity") {
        Core::Sensitivity sens;
        sens.OutputNode = 1;
        sens.Parts = {{.Name = "R1",
                       .Type = Core::ComponentType::RESISTOR,
                       .Element = "",
                       .Unit = "Ohm",
                       .Value = 1e3,
                       .Absolute = -2.5e-3,
                       .Normalized = -2.5,
                       .TolerancePercent = 5.0}};
        results.SetSensitivity(sens);

        const std::string summary = GUI::BuildAiSummary(schematic, results, GUI::Analysis::SENSITIVITY);
        CHECK_THAT(summary, ContainsSubstring("DC sensitivity of V(OUT)"));
        CHECK_THAT(summary, ContainsSubstring("R1"));
        CHECK_THAT(summary, ContainsSubstring("100.0 %"));
    }

    SECTION("S-Parameters 2-port") {
        Core::SParameters sp;
        sp.Frequencies = {1e6, 10e6, 100e6};
        sp.ReferenceOhms = {50.0, 50.0};
        for (std::size_t idx = 0; idx < 3; ++idx) {
            sp.Values.emplace_back(0.1, 0.0);
            sp.Values.emplace_back(0.05, 0.0);
            sp.Values.emplace_back(0.7, 0.0);
            sp.Values.emplace_back(0.1, 0.0);
        }
        results.SetSParameters(sp);

        const std::string summary = GUI::BuildAiSummary(schematic, results, GUI::Analysis::S_PARAMETERS);
        CHECK_THAT(summary, ContainsSubstring("Ports: 2"));
        CHECK_THAT(summary, ContainsSubstring("2-port stability:"));
        CHECK_THAT(summary, ContainsSubstring("| Frequency | S11 | S12 | S21 | S22 |"));
    }

    SECTION("Harmonic balance single-tone and power sweep") {
        Core::HarmonicBalance hb;
        hb.FundamentalFrequency = 1e3;
        hb.Frequencies = {0.0, 1e3, 2e3, 3e3};
        hb.NodePhasors = {{}, {{0.5, 0.0}, {1.0, 0.0}, {0.05, 0.0}, {0.02, 0.0}}};
        hb.Strategy = "direct";
        hb.Iterations = 3;
        results.SetHarmonicBalance(hb);

        const std::string hb_summary = GUI::BuildAiSummary(schematic, results, GUI::Analysis::HARMONIC_BALANCE);
        CHECK_THAT(hb_summary, ContainsSubstring("V(OUT): DC = 500mV, THD ="));

        Core::PowerSweep ps;
        ps.FundamentalFrequency = 1e9;
        ps.Points = {{.InputPowerDbm = -20.0,
                      .OutputPowerDbm = -10.0,
                      .GainDecibels = 10.0,
                      .TransmissionS21 = {1.0, 0.0},
                      .PhaseDegrees = 0.0,
                      .SupplyPowerWatts = 0.1,
                      .PowerAddedEfficiencyPercent = 9.0},
                     {.InputPowerDbm = 0.0,
                      .OutputPowerDbm = 9.0,
                      .GainDecibels = 9.0,
                      .TransmissionS21 = {0.9, 0.0},
                      .PhaseDegrees = -5.0,
                      .SupplyPowerWatts = 0.1,
                      .PowerAddedEfficiencyPercent = 40.0}};
        ps.OneDecibelCompression = {.InputPowerDbm = 0.0, .OutputPowerDbm = 9.0};
        results.SetPowerSweep(ps);

        const std::string ps_summary = GUI::BuildAiSummary(schematic, results, GUI::Analysis::HARMONIC_BALANCE);
        CHECK_THAT(ps_summary, ContainsSubstring("Peak Pout: 9.00 dBm"));
        CHECK_THAT(ps_summary, ContainsSubstring("Peak PAE: 40.0 %"));
        CHECK_THAT(ps_summary, ContainsSubstring("P1dB: input 0.00 dBm, output 9.00 dBm"));
    }

    SECTION("Monte Carlo summary") {
        GUI::SimulationSettings settings = schematic.GetSimulationSettings();
        settings.Selected = GUI::Analysis::OPERATING_POINT;
        settings.MonteCarlo.Enabled = true;
        settings.MonteCarlo.Runs = 2;
        schematic.SetSimulationSettings(settings);

        GUI::MonteCarloTable mc;
        mc.Parts = {"R1"};
        mc.Units = {"Ohm"};
        mc.Columns = {{.Node = 1, .Kind = GUI::MeasureKind::DC_VOLTAGE}};
        mc.RequestedRuns = 2;
        mc.Runs = {{.Values = {1000.0}, .Measures = {5.0}},
                   {.Values = {950.0}, .Measures = {4.9}},
                   {.Values = {1050.0}, .Measures = {5.1}}};
        results.SetMonteCarlo(mc);

        const std::string summary = GUI::BuildAiSummary(schematic, results);
        CHECK_THAT(summary, ContainsSubstring("Monte Carlo: 2 runs"));
        CHECK_THAT(summary, ContainsSubstring("### Monte Carlo"));
        CHECK_THAT(summary, ContainsSubstring("Drawn runs: 2 of 2 (+ nominal)"));
        CHECK_THAT(summary, ContainsSubstring("V(OUT) DC voltage"));
    }
}
