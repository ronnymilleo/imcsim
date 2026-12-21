/**
 * @file    potentiometer_taper_tests.cpp
 * @brief   Tests for potentiometer taper laws, serialization, live/cache updates, and wiper parameter stepping.
 */

#include "analysis/analysis_inputs.h"
#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/nodalys_backend.h"
#include "backends/nodalys/session_cache.h"
#include "circuit/circuit.h"
#include "circuit/components/capacitor.h"
#include "circuit/components/ground.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/resistor.h"
#include "circuit/components/source.h"
#include "circuit/components/voltage_source.h"
#include "results/ac_heatmap.h"
#include "results/parameter_step.h"
#include "schematic/element_factory.h"
#include "schematic/schematic_file.h"
#include "simulation/live_change.h"
#include "simulation/simulation_backend.h"
#include "simulation/simulator.h"
#include "simulation/stepped_circuit.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <memory>
#include <string>
#include <vector>

using Catch::Matchers::WithinAbs;

namespace {

/**
 * @struct  PotDivider
 * @brief   A 10 V source across a 10 kOhm potentiometer with wiper node 2.
 */
struct PotDivider {
    Core::VoltageSource Supply;
    Core::Potentiometer Pot;
    Core::Ground Reference;
    Core::Circuit Circuit;

    explicit PotDivider(const Core::PotentiometerTaper taper = Core::PotentiometerTaper::LINEAR,
                        const double wiper = 0.5) {
        Supply.SetName("V1");
        Supply.SetValue(10.0);
        Pot.SetName("RV1");
        Pot.SetValue(10e3);
        Pot.SetTaper(taper);
        Pot.SetWiper(wiper);
        Circuit.Add(Supply, {1, 0});
        Circuit.Add(Pot, {1, 0, 2});
        Circuit.Add(Reference, {0});
    }
};

/**
 * @struct  DriveToneCircuit
 * @brief   An AC source driving two cascaded RC-like potentiometer stages (RV1 drive, RV2 tone).
 */
struct DriveToneCircuit {
    Core::VoltageSource Input;
    Core::Potentiometer Drive;
    Core::Potentiometer Tone;
    Core::Capacitor Shunt;
    Core::Ground Reference;
    Core::Circuit Circuit;

    DriveToneCircuit() {
        Input.SetName("V1");
        Input.SetSourceType(Core::VoltageSource::SourceType::AC);
        Drive.SetName("RV1");
        Drive.SetValue(10e3);
        Drive.SetTaper(Core::PotentiometerTaper::LOGARITHMIC);
        Drive.SetWiper(0.5);
        Tone.SetName("RV2");
        Tone.SetValue(10e3);
        Tone.SetTaper(Core::PotentiometerTaper::LINEAR);
        Tone.SetWiper(0.5);
        Shunt.SetName("C1");
        Shunt.SetValue(100e-9);
        Circuit.Add(Input, {1, 0});
        Circuit.Add(Drive, {1, 0, 2});
        Circuit.Add(Tone, {2, 0, 3});
        Circuit.Add(Shunt, {3, 0});
        Circuit.Add(Reference, {0});
    }
};

/**
 * @struct  BackendGuard
 * @brief   Temporarily selects a simulation backend and restores the default one on scope exit.
 */
struct BackendGuard {
    explicit BackendGuard(std::unique_ptr<Core::SimulationBackend> backend) { Core::SetBackend(std::move(backend)); }

    ~BackendGuard() { Core::SetBackend(nullptr); }
};

GUI::LoadedSchematic LoadOrFail(const std::string &text) {
    auto loaded = GUI::LoadSchematic(text);
    if (!loaded) {
        FAIL(loaded.error());
    }
    return std::move(*loaded);
}

} // namespace

TEST_CASE("Potentiometer taper curves hit exact endpoints, midpoints, and stay strictly monotonic",
          "[potentiometer_taper]") {
    for (const Core::PotentiometerTaper taper : {Core::PotentiometerTaper::LINEAR,
                                                 Core::PotentiometerTaper::LOGARITHMIC,
                                                 Core::PotentiometerTaper::REVERSE_LOG}) {
        CHECK(Core::ComputeTaperFraction(0.0, taper) == 0.0);
        CHECK(Core::ComputeTaperFraction(1.0, taper) == 1.0);
        CHECK(Core::ComputeTaperFraction(-0.5, taper) == 0.0);
        CHECK(Core::ComputeTaperFraction(1.5, taper) == 1.0);

        double previous = -1.0;
        for (int step = 0; step <= 20; ++step) {
            const double position = static_cast<double>(step) / 20.0;
            const double fraction = Core::ComputeTaperFraction(position, taper);
            CHECK(fraction > previous);
            previous = fraction;
        }
    }

    CHECK_THAT(Core::ComputeTaperFraction(0.5, Core::PotentiometerTaper::LINEAR), WithinAbs(0.5, 1e-12));
    CHECK_THAT(Core::ComputeTaperFraction(0.5, Core::PotentiometerTaper::LOGARITHMIC), WithinAbs(0.10, 1e-12));
    CHECK_THAT(Core::ComputeTaperFraction(0.5, Core::PotentiometerTaper::REVERSE_LOG), WithinAbs(0.90, 1e-12));
}

TEST_CASE("Potentiometer taper metadata round-trips and rejects unknown names", "[potentiometer_taper]") {
    for (const Core::PotentiometerTaper taper : {Core::PotentiometerTaper::LINEAR,
                                                 Core::PotentiometerTaper::LOGARITHMIC,
                                                 Core::PotentiometerTaper::REVERSE_LOG}) {
        const std::string name = Core::GetPotentiometerTaperName(taper);
        CHECK(Core::ParsePotentiometerTaper(name) == taper);
        CHECK(std::string(Core::GetPotentiometerTaperLabel(taper)).size() > 3);
    }
    CHECK_FALSE(Core::ParsePotentiometerTaper("s_curve").has_value());
    CHECK_FALSE(Core::ParsePotentiometerTaper("").has_value());
}

TEST_CASE("Potentiometer track halves follow the taper, stay positive, and sum to the total resistance",
          "[potentiometer_taper]") {
    Core::Potentiometer pot;
    pot.SetValue(10e3);
    for (const Core::PotentiometerTaper taper : {Core::PotentiometerTaper::LINEAR,
                                                 Core::PotentiometerTaper::LOGARITHMIC,
                                                 Core::PotentiometerTaper::REVERSE_LOG}) {
        pot.SetTaper(taper);
        for (const double wiper : {0.0, 0.25, 0.5, 0.75, 1.0}) {
            pot.SetWiper(wiper);
            const double first = pot.GetFirstTrackResistance();
            const double second = pot.GetSecondTrackResistance();
            CHECK(first > 0.0);
            CHECK(second > 0.0);
            CHECK_THAT(first + second, WithinAbs(pot.GetValue(), 1e-9));
        }
    }

    pot.SetTaper(Core::PotentiometerTaper::LOGARITHMIC);
    pot.SetWiper(0.5);
    CHECK_THAT(pot.GetFirstTrackResistance(), WithinAbs(1e3, 1e-9));
    CHECK_THAT(pot.GetSecondTrackResistance(), WithinAbs(9e3, 1e-9));
    CHECK_THAT(Core::DescribeLiveChange(pot)[0].Value, WithinAbs(1e3, 1e-9));
    CHECK_THAT(Core::DescribeLiveChange(pot)[1].Value, WithinAbs(9e3, 1e-9));

    pot.SetTaper(Core::PotentiometerTaper::REVERSE_LOG);
    CHECK_THAT(pot.GetFirstTrackResistance(), WithinAbs(9e3, 1e-9));
    CHECK_THAT(pot.GetSecondTrackResistance(), WithinAbs(1e3, 1e-9));
}

TEST_CASE("Schematic JSON preserves all potentiometer tapers and defaults missing taper to linear",
          "[potentiometer_taper][schematic_file]") {
    for (const Core::PotentiometerTaper taper : {Core::PotentiometerTaper::LINEAR,
                                                 Core::PotentiometerTaper::LOGARITHMIC,
                                                 Core::PotentiometerTaper::REVERSE_LOG}) {
        std::vector<std::unique_ptr<GUI::UIElement>> elements;
        elements.push_back(GUI::CreateElement(Core::ComponentType::POTENTIOMETER, {2, 3}, GUI::Rotation::R0));
        auto &pot = static_cast<Core::Potentiometer &>(elements.back()->GetComponent());
        pot.SetName("RV1");
        pot.SetValue(50e3);
        pot.SetWiper(0.4);
        pot.SetTaper(taper);

        const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic(elements, {}, {}, {}));
        CHECK(loaded.Warnings.empty());
        REQUIRE(loaded.Elements.size() == 1);
        const auto &copy = static_cast<const Core::Potentiometer &>(loaded.Elements[0]->GetComponent());
        CHECK(copy.GetTaper() == taper);
        CHECK(copy.GetWiper() == 0.4);
    }

    const std::string legacy_json =
        R"({"format": "imcsim-schematic", "version": 1, "elements": [{"type": "Potentiometer", "x": 1, "y": 1, "rotation": 0, "name": "RV1", "value": 10000.0, "wiper": 0.25}], "wires": []})";
    const GUI::LoadedSchematic legacy = LoadOrFail(legacy_json);
    REQUIRE(legacy.Elements.size() == 1);
    CHECK(static_cast<const Core::Potentiometer &>(legacy.Elements[0]->GetComponent()).GetTaper()
          == Core::PotentiometerTaper::LINEAR);

    const std::string invalid_json =
        R"({"format": "imcsim-schematic", "version": 1, "elements": [{"type": "Potentiometer", "x": 1, "y": 1, "rotation": 0, "name": "RV1", "value": 10000.0, "taper": "unknown"}], "wires": []})";
    const GUI::LoadedSchematic skipped = LoadOrFail(invalid_json);
    CHECK(skipped.Elements.empty());
    CHECK(skipped.Warnings.size() == 1);
}

TEST_CASE("Potentiometer netlist comments include TAPER and Nodalys session cache reuses across taper edits",
          "[potentiometer_taper][session_cache]") {
    PotDivider divider(Core::PotentiometerTaper::LINEAR, 0.5);
    CHECK(divider.Circuit.ToSpiceNetlist().contains("TAPER=linear"));

    Core::NodalysSessionCache cache;
    const auto first = cache.Acquire(divider.Circuit, std::nullopt);
    REQUIRE(first.has_value());
    CHECK(cache.GetRebuildCount() == 1);
    CHECK(cache.GetReuseCount() == 0);
    const auto linear_op = (*first)->ComputeOperatingPoint();
    REQUIRE(linear_op.has_value());
    // Terminal 1 is 10 V, terminal 2 is 0 V: V(wiper) = V1 * (1 - f)
    CHECK_THAT(linear_op->NodeVoltages[2], WithinAbs(5.0, 1e-6));

    // Switch taper to logarithmic at midpoint: f = 0.10, so V(wiper) = 9.0 V
    divider.Pot.SetTaper(Core::PotentiometerTaper::LOGARITHMIC);
    CHECK(divider.Circuit.ToSpiceNetlist().contains("TAPER=log"));
    const auto second = cache.Acquire(divider.Circuit, std::nullopt);
    REQUIRE(second.has_value());
    CHECK(*second == *first);
    CHECK(cache.GetRebuildCount() == 1);
    CHECK(cache.GetReuseCount() == 1);
    const auto log_op = (*second)->ComputeOperatingPoint();
    REQUIRE(log_op.has_value());
    CHECK_THAT(log_op->NodeVoltages[2], WithinAbs(9.0, 1e-6));

    // Compare against cold compile with log taper
    Core::NodalysSessionCache cold_log_cache;
    const auto cold_log = cold_log_cache.Acquire(divider.Circuit, std::nullopt);
    REQUIRE(cold_log.has_value());
    const auto cold_log_op = (*cold_log)->ComputeOperatingPoint();
    REQUIRE(cold_log_op.has_value());
    CHECK_THAT(log_op->NodeVoltages[2], WithinAbs(cold_log_op->NodeVoltages[2], 1e-12));

    // Switch taper to reverse-log at midpoint: f = 0.90, so V(wiper) = 1.0 V
    divider.Pot.SetTaper(Core::PotentiometerTaper::REVERSE_LOG);
    CHECK(divider.Circuit.ToSpiceNetlist().contains("TAPER=reverse_log"));
    const auto third = cache.Acquire(divider.Circuit, std::nullopt);
    REQUIRE(third.has_value());
    CHECK(*third == *first);
    CHECK(cache.GetRebuildCount() == 1);
    CHECK(cache.GetReuseCount() == 2);
    const auto rlog_op = (*third)->ComputeOperatingPoint();
    REQUIRE(rlog_op.has_value());
    CHECK_THAT(rlog_op->NodeVoltages[2], WithinAbs(1.0, 1e-6));

    // Change resistance and wiper together: still reuses the kept session
    divider.Pot.SetValue(20e3);
    divider.Pot.SetWiper(0.0);
    const auto fourth = cache.Acquire(divider.Circuit, std::nullopt);
    REQUIRE(fourth.has_value());
    CHECK(*fourth == *first);
    CHECK(cache.GetRebuildCount() == 1);
    CHECK(cache.GetReuseCount() == 3);
}

TEST_CASE("Wiper parameter stepping validates [0, 1], preserves taper, and reuses the Nodalys session",
          "[potentiometer_taper][stepped_circuit]") {
    PotDivider divider(Core::PotentiometerTaper::LOGARITHMIC, 0.5);
    CHECK(Core::GetSteppableParts(divider.Circuit) == std::vector<std::string>{"RV1"});
    CHECK(GUI::GetParameterUnit(divider.Circuit, "RV1").empty());
    CHECK(GUI::FormatStepValue("RV1", 0.25, "") == "RV1=0.25");
    CHECK(GUI::FormatStepValue("RV1", 0.0, "") == "RV1=0");
    CHECK(GUI::FormatStepValue("RV1", 1.0, "") == "RV1=1");

    const auto at_zero = Core::ApplyParameter(divider.Circuit, Core::ParameterValue{.Part = "RV1", .Value = 0.0});
    REQUIRE(at_zero.has_value());
    const auto &zero_pot = static_cast<const Core::Potentiometer &>(*at_zero->Simulated.GetEntries()[1].Part);
    CHECK(zero_pot.GetWiper() == 0.0);
    CHECK(zero_pot.GetValue() == 10e3);
    CHECK(zero_pot.GetTaper() == Core::PotentiometerTaper::LOGARITHMIC);
    CHECK(divider.Pot.GetWiper() == 0.5);

    const auto at_one = Core::ApplyParameter(divider.Circuit, Core::ParameterValue{.Part = "RV1", .Value = 1.0});
    REQUIRE(at_one.has_value());

    CHECK_FALSE(Core::ApplyParameter(divider.Circuit, Core::ParameterValue{.Part = "RV1", .Value = -0.1}).has_value());
    CHECK_FALSE(Core::ApplyParameter(divider.Circuit, Core::ParameterValue{.Part = "RV1", .Value = 1.1}).has_value());

    Core::NodalysSessionCache cache;
    for (const double wiper : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        const auto applied = Core::ApplyParameter(divider.Circuit, Core::ParameterValue{.Part = "RV1", .Value = wiper});
        REQUIRE(applied.has_value());
        const auto session = cache.Acquire(applied->Simulated, std::nullopt);
        REQUIRE(session.has_value());
        const auto op = (*session)->ComputeOperatingPoint();
        REQUIRE(op.has_value());
        const double expected = 10.0 * (1.0 - Core::ComputeTaperFraction(wiper, Core::PotentiometerTaper::LOGARITHMIC));
        CHECK_THAT(op->NodeVoltages[2], WithinAbs(expected, 1e-4));
    }
    CHECK(cache.GetRebuildCount() == 1);
    CHECK(cache.GetReuseCount() == 4);
}

TEST_CASE("Stepped potentiometer DC, AC, and transient analyses agree across Nodalys and ngspice",
          "[potentiometer_taper][simulator]") {
    for (const bool use_nodalys : {true, false}) {
        BackendGuard guard(use_nodalys
                               ? std::unique_ptr<Core::SimulationBackend>(std::make_unique<Core::NodalysBackend>())
                               : std::unique_ptr<Core::SimulationBackend>(std::make_unique<Core::NgspiceBackend>()));
        PotDivider divider(Core::PotentiometerTaper::LOGARITHMIC, 0.5);

        // DC sweep stepping wiper across endpoints and midpoint
        const Core::DCSweepSettings dc_settings{.Swept = {.Source = "V1", .Start = 0.0, .Stop = 10.0, .Step = 10.0}};
        for (const double wiper : {0.0, 0.5, 1.0}) {
            const Core::DCSweepRun dc_run =
                Core::RunDCSweep(divider.Circuit, dc_settings, Core::ParameterValue{.Part = "RV1", .Value = wiper});
            REQUIRE(dc_run.Result.has_value());
            const double expected =
                10.0 * (1.0 - Core::ComputeTaperFraction(wiper, Core::PotentiometerTaper::LOGARITHMIC));
            CHECK_THAT(dc_run.Result->Curves.front().NodeVoltages[2].back(), WithinAbs(expected, 1e-3));
        }

        // Transient run stepping wiper at midpoint
        const Core::TransientSettings tr_settings{.StopTime = 1e-3, .TimeStep = 100e-6};
        const Core::TransientRun tr_run =
            Core::RunTransient(divider.Circuit, tr_settings, Core::ParameterValue{.Part = "RV1", .Value = 0.5});
        REQUIRE(tr_run.Result.has_value());
        CHECK_THAT(tr_run.Result->NodeVoltages[2].back(), WithinAbs(9.0, 1e-3));

        // 2-D AC sweep over Drive (RV1) x Tone (RV2)
        DriveToneCircuit drive_tone;
        const Core::ACSweepSettings ac_settings{.StartFrequency = 100.0, .StopFrequency = 1e3, .PointsPerDecade = 1};
        const Core::ParameterValue drive_step{.Part = "RV1", .Value = 0.5};
        const Core::ParameterValue tone_step{.Part = "RV2", .Value = 0.25};
        const Core::ACSweepRun ac_run =
            Core::RunACSweep(drive_tone.Circuit, ac_settings, drive_step, {}, false, tone_step);
        REQUIRE(ac_run.Result.has_value());
        CHECK(ac_run.Result->Frequencies.size() == 2);
        CHECK(ac_run.Result->NodeMagnitudesDecibels[3].size() == 2);
    }
}
