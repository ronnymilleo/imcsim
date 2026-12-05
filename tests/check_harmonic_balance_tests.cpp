/**
 * @file    check_harmonic_balance_tests.cpp
 * @brief   Tests for the checks of the settings and of the frequency grid of a harmonic balance.
 */

#include "check_fixtures.h"
#include "circuit/components/clock.h"
#include "circuit/components/logic_input.h"
#include "circuit/components/logic_part.h"
#include "circuit/components/resistor.h"
#include "circuit/components/subcircuit.h"
#include "circuit/components/voltage_source.h"
#include "circuit/subcircuit.h"
#include "simulation/check_harmonic_balance.h"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>
#include <memory>

TEST_CASE("Harmonic balance validates frequency, harmonics, samples and periodic sources",
          "[check_harmonic_balance][hb]") {
    SourceAndResistor setup;
    setup.Source.SetSourceType(Core::Source::SourceType::AC);
    setup.Source.SetAC({.Amplitude = 2.0, .Frequency = 1e3});

    const Core::HarmonicBalanceSettings valid{.FundamentalFrequency = 1e3, .Harmonics = 8, .Samples = 0};
    CHECK_FALSE(Core::CheckHarmonicBalanceSettings(setup.Circuit, valid).has_value());
    CHECK_FALSE(
        Core::CheckHarmonicBalanceSettings(setup.Circuit, {.FundamentalFrequency = 1e3, .Harmonics = 8, .Samples = 32})
            .has_value());

    // Invalid global numeric settings
    CHECK(Core::CheckHarmonicBalanceSettings(setup.Circuit, {.FundamentalFrequency = 0.0}).has_value());
    CHECK(Core::CheckHarmonicBalanceSettings(setup.Circuit,
                                             {.FundamentalFrequency = std::numeric_limits<double>::quiet_NaN()})
              .has_value());
    CHECK(Core::CheckHarmonicBalanceSettings(setup.Circuit, {.FundamentalFrequency = 1e3, .Harmonics = 0}).has_value());
    CHECK(Core::CheckHarmonicBalanceSettings(
              setup.Circuit,
              {.FundamentalFrequency = 1e3, .Harmonics = Core::MAX_HARMONIC_BALANCE_HARMONICS + 1})
              .has_value());
    CHECK(
        Core::CheckHarmonicBalanceSettings(setup.Circuit, {.FundamentalFrequency = 1e3, .Harmonics = 8, .Samples = 16})
            .has_value());
    CHECK(
        Core::CheckHarmonicBalanceSettings(setup.Circuit, {.FundamentalFrequency = 1e3, .Harmonics = 8, .Samples = 30})
            .has_value());
    CHECK(Core::CheckHarmonicBalanceSettings(setup.Circuit,
                                             {.FundamentalFrequency = 1e3, .Harmonics = 8, .Samples = 131'072})
              .has_value());

    // Frequency must be an integer harmonic within 1..Harmonics
    setup.Source.SetAC({.Amplitude = 2.0, .Frequency = 1500.0});
    CHECK(Core::CheckHarmonicBalanceSettings(setup.Circuit, valid).value_or("").contains("integer multiple"));
    setup.Source.SetAC({.Amplitude = 2.0, .Frequency = 10e3});
    CHECK(Core::CheckHarmonicBalanceSettings(setup.Circuit, valid).value_or("").contains("exceeds"));

    // An AC source with zero time-varying amplitude acts as DC and is accepted at any nominal frequency
    setup.Source.SetAC({.Amplitude = 0.0, .Frequency = 1234.5});
    CHECK_FALSE(Core::CheckHarmonicBalanceSettings(setup.Circuit, valid).has_value());

    // Pulse and clock sources must also fall on harmonics of f0
    Core::Clock clock;
    clock.SetName("Vclk1");
    clock.SetParameters({.Frequency = 2e3});
    setup.Circuit.Add(clock, {2});
    CHECK_FALSE(Core::CheckHarmonicBalanceSettings(setup.Circuit, valid).has_value());

    clock.SetParameters({.Frequency = 2.5e3});
    CHECK(Core::CheckHarmonicBalanceSettings(setup.Circuit, valid).has_value());
    clock.SetParameters({.Frequency = 2e3});

    // Non-periodic waveforms are refused
    setup.Source.SetSourceType(Core::Source::SourceType::PWL);
    CHECK(Core::CheckHarmonicBalanceSettings(setup.Circuit, valid).value_or("").contains("harmonic balance"));

    // Sources inside subcircuit blocks are validated too
    setup.Source.SetSourceType(Core::Source::SourceType::DC);
    auto definition = std::make_shared<Core::SubcircuitDefinition>();
    definition->Name = "BlockOsc";
    definition->Pins = {{.Name = "OUT", .Node = 1}};
    Core::VoltageSource inside_source;
    inside_source.SetName("Vsub");
    inside_source.SetSourceType(Core::Source::SourceType::EXP);
    definition->Body.Add(inside_source, {1, 0});
    setup.Circuit.AddSubcircuit(definition);
    Core::SubcircuitInstance instance("BlockOsc");
    instance.SetName("X1");
    setup.Circuit.Add(instance, {3});
    CHECK(Core::CheckHarmonicBalanceSettings(setup.Circuit, valid).value_or("").contains("Vsub"));
}

TEST_CASE("A frequency is a harmonic of the fundamental only near an integer multiple of it",
          "[check_harmonic_balance][hb]") {
    CHECK(Core::FindHarmonicNumber(3e3, 1e3) == 3);
    // Within the relative tolerance, a rounding error in a period still counts
    CHECK(Core::FindHarmonicNumber(3e3 * (1.0 + 1e-9), 1e3) == 3);
    CHECK_FALSE(Core::FindHarmonicNumber(3.1e3, 1e3).has_value());
    // Below the fundamental there is no harmonic
    CHECK_FALSE(Core::FindHarmonicNumber(400.0, 1e3).has_value());
}

TEST_CASE("Parts that do not vary give no harmonic drive", "[check_harmonic_balance][hb]") {
    Core::Resistor resistor;
    CHECK(Core::GetHarmonicDrive(resistor).Kind == Core::HarmonicDriveKind::NONE);

    Core::VoltageSource source;
    source.SetSourceType(Core::Source::SourceType::DC);
    CHECK(Core::GetHarmonicDrive(source).Kind == Core::HarmonicDriveKind::NONE);

    // An AC of zero amplitude and a pulse whose levels are equal hold a constant value
    source.SetSourceType(Core::Source::SourceType::AC);
    source.SetAC({.Amplitude = 0.0, .Frequency = 1e3});
    CHECK(Core::GetHarmonicDrive(source).Kind == Core::HarmonicDriveKind::NONE);
    source.SetSourceType(Core::Source::SourceType::PULSE);
    source.SetPulse({.Low = 2.0, .High = 2.0});
    CHECK(Core::GetHarmonicDrive(source).Kind == Core::HarmonicDriveKind::NONE);
}

TEST_CASE("Clocks, AC sources and pulse trains drive a harmonic balance at their frequency",
          "[check_harmonic_balance][hb]") {
    Core::Clock clock;
    clock.SetParameters({.Frequency = 2e3});
    CHECK(Core::GetHarmonicDrive(clock).Kind == Core::HarmonicDriveKind::PERIODIC);
    CHECK(Core::GetHarmonicDrive(clock).Frequency == 2e3);

    Core::VoltageSource source;
    source.SetSourceType(Core::Source::SourceType::AC);
    source.SetAC({.Amplitude = 1.0, .Frequency = 50.0});
    CHECK(Core::GetHarmonicDrive(source).Kind == Core::HarmonicDriveKind::PERIODIC);
    CHECK(Core::GetHarmonicDrive(source).Frequency == 50.0);

    source.SetSourceType(Core::Source::SourceType::PULSE);
    source.SetPulse({.Low = 0.0, .High = 5.0, .Period = 1e-3});
    CHECK(Core::GetHarmonicDrive(source).Kind == Core::HarmonicDriveKind::PERIODIC);
    CHECK(Core::GetHarmonicDrive(source).Frequency == 1e3);

    // A pulse without a positive period still drives, at 0 Hz, which the check then refuses
    source.SetPulse({.Low = 0.0, .High = 5.0, .Period = 0.0});
    CHECK(Core::GetHarmonicDrive(source).Kind == Core::HarmonicDriveKind::PERIODIC);
    CHECK(Core::GetHarmonicDrive(source).Frequency == 0.0);
}

TEST_CASE("Waveforms that do not repeat cannot drive a harmonic balance", "[check_harmonic_balance][hb]") {
    Core::VoltageSource source;
    for (const Core::Source::SourceType type : {Core::Source::SourceType::EXP,
                                                Core::Source::SourceType::SFFM,
                                                Core::Source::SourceType::AM,
                                                Core::Source::SourceType::PWL,
                                                Core::Source::SourceType::NOISE,
                                                Core::Source::SourceType::RANDOM}) {
        source.SetSourceType(type);
        CHECK(Core::GetHarmonicDrive(source).Kind == Core::HarmonicDriveKind::UNSUPPORTED);
    }
}

TEST_CASE("Two-tone harmonic balance counts mixing products and checks both tone frequencies and orders",
          "[check_harmonic_balance][hb]") {
    Core::HarmonicBalanceSettings settings{.FundamentalFrequency = 1e6,
                                           .Harmonics = 3,
                                           .Samples = 0,
                                           .SecondTone = {.IsEnabled = false,
                                                          .Frequency = 1.1e6,
                                                          .Harmonics = 3,
                                                          .Truncation = Core::MixingTruncation::DIAMOND}};
    CHECK(Core::CountArtificialHarmonics(settings) == 3);

    // When disabled, a stored second-tone frequency matching the fundamental does not block single-tone runs
    settings.SecondTone.Frequency = 1e6;
    CHECK_FALSE(Core::CheckHarmonicBalanceGrid(settings).has_value());

    // Diamond of order 3 keeps N(N + 1) = 12 positive products; box (7, 3) keeps 2*7*3 + 7 + 3 = 52
    settings.SecondTone.IsEnabled = true;
    CHECK(Core::CheckHarmonicBalanceGrid(settings).value_or("").contains("differ"));
    settings.SecondTone.Frequency = 1.1e6;
    CHECK(Core::CountArtificialHarmonics(settings) == 12);
    CHECK_FALSE(Core::CheckHarmonicBalanceGrid(settings).has_value());
    CHECK(Core::CheckHarmonicBalanceGrid({.FundamentalFrequency = 1e6,
                                          .Harmonics = 3,
                                          .Samples = 16,
                                          .SecondTone = {.IsEnabled = true, .Frequency = 1.1e6}})
              .value_or("")
              .contains("24"));

    settings.Harmonics = 7;
    settings.SecondTone.Truncation = Core::MixingTruncation::BOX;
    settings.SecondTone.Harmonics = 3;
    CHECK(Core::CountArtificialHarmonics(settings) == 52);
    CHECK_FALSE(Core::CheckHarmonicBalanceGrid(settings).has_value());

    // Diamond of order 45 keeps 2070 products, above MAX_HARMONIC_BALANCE_PRODUCTS (1999)
    CHECK(Core::CheckHarmonicBalanceGrid(
              {.FundamentalFrequency = 1e6, .Harmonics = 45, .SecondTone = {.IsEnabled = true, .Frequency = 1.1e6}})
              .value_or("")
              .contains("more than"));

    // Periodic sources may sit on harmonics of either tone, including incommensurate tones
    Core::VoltageSource lo;
    lo.SetName("Vlo");
    lo.SetSourceType(Core::Source::SourceType::AC);
    lo.SetAC({.Amplitude = 1.0, .Frequency = 1e6});
    Core::VoltageSource rf;
    rf.SetName("Vrf");
    rf.SetSourceType(Core::Source::SourceType::AC);
    rf.SetAC({.Amplitude = 0.1, .Frequency = 1e6 * std::sqrt(2.0)});
    Core::Resistor load;
    load.SetName("R1");
    Core::Ground gnd;
    Core::Circuit circuit;
    circuit.Add(lo, {1, 0});
    circuit.Add(rf, {2, 0});
    circuit.Add(load, {1, 2});
    circuit.Add(gnd, {0});

    settings.SecondTone.Frequency = 1e6 * std::sqrt(2.0);
    CHECK_FALSE(Core::CheckHarmonicBalanceSettings(circuit, settings).has_value());

    // A source at 4 * f2 exceeds box N2 = 3, and a source on neither tone is refused
    Core::Clock harmonic_clock;
    harmonic_clock.SetName("CLK1");
    harmonic_clock.SetParameters({.Frequency = 4.0 * settings.SecondTone.Frequency});
    circuit.Add(harmonic_clock, {3});
    CHECK(Core::CheckHarmonicBalanceSettings(circuit, settings).value_or("").contains("second-tone harmonics"));

    Core::Circuit bad_tone_circuit;
    Core::VoltageSource stray;
    stray.SetName("Vstray");
    stray.SetSourceType(Core::Source::SourceType::AC);
    stray.SetAC({.Amplitude = 0.5, .Frequency = 1.73e6});
    bad_tone_circuit.Add(stray, {1, 0});
    bad_tone_circuit.Add(gnd, {0});
    CHECK(Core::CheckHarmonicBalanceSettings(bad_tone_circuit, settings).value_or("").contains("either tone"));
}
