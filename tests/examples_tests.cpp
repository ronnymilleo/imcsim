/**
 * @file    examples_tests.cpp
 * @brief   Tests that every example circuit opens cleanly and simulates with its own settings.
 */

#include "analysis/analysis_inputs.h"
#include "backends/ngspice/ngspice_backend.h"
#include "backends/ngspice/ngspice_library.h"
#include "backends/nodalys/nodalys_backend.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/seven_segment.h"
#include "circuit/components/source.h"
#include "circuit/components/switch.h"
#include "digital_models.h"
#include "nodalys_in_use.h"
#include "plots/spectrum.h"
#include "results/ac_sensitivity_view.h"
#include "results/circuit_snapshot.h"
#include "results/fuse_readings.h"
#include "results/logic_outputs.h"
#include "results/logic_trace.h"
#include "results/monte_carlo_results.h"
#include "results/point_window.h"
#include "results/stability_circles.h"
#include "results/stability_summary.h"
#include "results/trace_math.h"
#include "results/trace_statistics.h"
#include "results/two_port_metrics.h"
#include "schematic/examples.h"
#include "schematic/schematic.h"
#include "simulation/analysis_sources.h"
#include "simulation/monte_carlo.h"
#include "simulation/simulation_backend.h"
#include "simulation/simulator.h"
#include "simulation/two_tone_measures.h"
#include "test_printers.h"
#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cmath>
#include <complex>
#include <format>
#include <numbers>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

/// Seed of the noise source of the noise example in the tests, so every run on Nodalys draws the same numbers.
constexpr unsigned int NOISE_EXAMPLE_SEED = 1;

/**
 * @brief   Loads an example into a schematic, as the editor does.
 */
void OpenOrFail(const GUI::Example &example, GUI::Schematic &schematic) {
    auto loaded = GUI::LoadExample(example);
    if (!loaded) {
        FAIL(loaded.error());
    }
    CHECK(loaded->Warnings.empty());
    schematic.Replace(std::move(loaded->Elements),
                      std::move(loaded->Wires),
                      std::move(loaded->Settings),
                      std::move(loaded->Subcircuits),
                      std::move(loaded->Models));
    schematic.RestoreMeasurements(loaded->Measurements);
    // Every saved voltage lands on a node, so none is dropped on the way in
    CHECK(schematic.SaveMeasurements() == loaded->Measurements);
}

/**
 * @brief   Opens the example saved in a file of the given name.
 */
void OpenExample(const std::string_view file_name, GUI::Schematic &schematic) {
    const auto example = std::ranges::find(GUI::GetExamples(), file_name, &GUI::Example::FileName);
    REQUIRE(example != GUI::GetExamples().end());
    OpenOrFail(*example, schematic);
}

std::size_t NodeAt(GUI::Schematic &schematic, const GUI::GridPoint point) {
    const std::optional<int> node = schematic.GetConnectivity().GetNode(point);
    REQUIRE(node);
    return static_cast<std::size_t>(*node);
}

/**
 * @brief   Largest magnitude of a waveform, either sign.
 */
double PeakOf(const std::vector<double> &values) {
    return std::abs(std::ranges::max(values, {}, [](const double value) { return std::abs(value); }));
}

} // namespace

TEST_CASE("Every example opens without warnings, measures existing traces and runs", "[examples]") {
    REQUIRE_FALSE(GUI::GetExamples().empty());
    for (const GUI::Example &example : GUI::GetExamples()) {
        INFO(example.Title);
        GUI::Schematic schematic;
        OpenOrFail(example, schematic);
        CHECK_FALSE(schematic.GetElements().empty());
        // The examples with logic parts, loose or inside blocks, open everywhere, but run only where ngspice has the
        // digital models
        if (Core::FindUnsupported(Core::GetBackend(), schematic.GetCircuit(), Core::AnalysisKind::TRANSIENT)) {
            continue;
        }

        const Core::OperatingPointRun operating_point = Core::RunOperatingPoint(schematic.GetCircuit());
        REQUIRE(operating_point.Result.has_value());
        const GUI::SavedMeasurements measurements = schematic.SaveMeasurements();
        CHECK_FALSE((measurements.Voltages.empty() && measurements.Currents.empty()));
        for (const std::string &name : measurements.Currents) {
            INFO(name);
            CHECK(std::ranges::contains(operating_point.Result->Currents, name, &Core::ComponentCurrent::Name));
        }
        const Core::TransientRun transient =
            Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
        CHECK(transient.Result.has_value());

        // No example is shown overloading a part
        for (const std::string &warning : operating_point.Result->Warnings) {
            INFO(warning);
            CHECK_FALSE(warning.contains("exceeds its"));
        }
        if (transient.Result) {
            for (const std::string &warning : transient.Result->Warnings) {
                INFO(warning);
                CHECK_FALSE(warning.contains("exceeds its"));
            }
        }
    }
}

TEST_CASE("Every example either runs on Nodalys or is flagged unsupported", "[examples]") {
    Core::NodalysBackend nodalys;
    for (const GUI::Example &example : GUI::GetExamples()) {
        INFO(example.Title);
        GUI::Schematic schematic;
        OpenOrFail(example, schematic);
        const Core::Circuit circuit = schematic.GetCircuit();

        const auto unsupported = Core::FindUnsupported(nodalys, circuit, Core::AnalysisKind::OPERATING_POINT);
        if (unsupported.has_value()) {
            CHECK(unsupported->find("Nodalys") != std::string::npos);
            continue;
        }

        // Examples that set capacitor or inductor initial conditions run their transient with uic (skipping OP),
        // such as an astable oscillator with no stable DC equilibrium.
        if (!circuit.HasInitialConditions()) {
            const Core::OperatingPointRun operating_point = nodalys.RunOperatingPoint(circuit, std::nullopt, false);
            INFO((operating_point.Result ? std::string{} : operating_point.Result.error()));
            REQUIRE(operating_point.Result.has_value());
            const GUI::SavedMeasurements measurements = schematic.SaveMeasurements();
            for (const std::string &name : measurements.Currents) {
                INFO(name);
                CHECK(std::ranges::contains(operating_point.Result->Currents, name, &Core::ComponentCurrent::Name));
            }
        }

        const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
        // A part with no time response, such as a Touchstone block, is refused before a transient starts
        if (!Core::FindUnsupported(nodalys, circuit, Core::AnalysisKind::TRANSIENT)) {
            const Core::TransientRun transient = nodalys.RunTransient(circuit, settings.Transient, std::nullopt, {});
            INFO((transient.Result ? std::string{} : transient.Result.error()));
            CHECK(transient.Result.has_value());
        }

        if (settings.Selected == GUI::Analysis::DC_SWEEP) {
            const Core::DCSweepRun dc_sweep = nodalys.RunDCSweep(
                circuit,
                {.Swept = settings.SweptRange,
                 .Stepped = settings.StepSource ? std::optional(settings.SteppedRange) : std::nullopt},
                std::nullopt,
                {},
                false);
            INFO((dc_sweep.Result ? std::string{} : dc_sweep.Result.error()));
            CHECK(dc_sweep.Result.has_value());
        }
        if (settings.Selected == GUI::Analysis::AC_SWEEP) {
            const Core::ACSweepRun ac_sweep = nodalys.RunACSweep(circuit, settings.ACSweep, std::nullopt, {}, false);
            INFO((ac_sweep.Result ? std::string{} : ac_sweep.Result.error()));
            CHECK(ac_sweep.Result.has_value());
        }
    }
}

TEST_CASE("The BJT example draws one collector curve per base current", "[examples]") {
    const auto example = std::ranges::find(GUI::GetExamples(),
                                           std::string_view("bjt_output_characteristics.imcsim"),
                                           &GUI::Example::FileName);
    REQUIRE(example != GUI::GetExamples().end());
    GUI::Schematic schematic;
    OpenOrFail(*example, schematic);

    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    REQUIRE(settings.StepSource);
    const Core::DCSweepRun run =
        Core::RunDCSweep(schematic.GetCircuit(), {.Swept = settings.SweptRange, .Stepped = settings.SteppedRange});
    REQUIRE(run.Result.has_value());
    CHECK(run.Result->Curves.size() == 5);
}

TEST_CASE("The noise example shows a flat floor at the input that the low-pass cuts after its corner", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("noise_through_rc_low_pass.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    REQUIRE(settings.Selected == GUI::Analysis::TRANSIENT);

    // The noise is drawn anew on each run, and a band of a few dozen bins scatters by about 15%, so a free draw lands
    // 30% off now and then; a fixed seed makes every run the same draw, on Nodalys only, since ngspice does not seed
    // white noise
    Core::TransientSettings seeded = settings.Transient;
    seeded.Seed = NOISE_EXAMPLE_SEED;
    Core::NodalysBackend nodalys;
    const Core::TransientRun run = nodalys.RunTransient(schematic.GetCircuit(), seeded, std::nullopt, {});
    REQUIRE(run.Result.has_value());
    const Core::Transient &transient = *run.Result;
    // The whole run fits the default window, so the Spectrum tab covers all of it
    INFO(transient.Times.size());
    CHECK(transient.Times.size() <= static_cast<std::size_t>(GUI::DEFAULT_WINDOW_POINTS));
    const std::size_t input = NodeAt(schematic, {4, 4});
    const std::size_t output = NodeAt(schematic, {11, 4});

    const auto band_rms = [&transient](const std::size_t node, const double from_hertz, const double to_hertz) {
        const auto spectrum =
            GUI::ComputeSpectrum(transient.Times,
                                 transient.NodeVoltages[node],
                                 0.0,
                                 transient.Times.back(),
                                 GUI::ChooseSpectrumSampleCount(transient.Times, 0.0, transient.Times.back()),
                                 GUI::SpectrumWindow::HANN);
        REQUIRE(spectrum.has_value());
        double sum = 0.0;
        int count = 0;
        for (std::size_t index = 0; index < spectrum->Frequencies.size(); ++index) {
            if (spectrum->Frequencies[index] >= from_hertz && spectrum->Frequencies[index] <= to_hertz) {
                sum += spectrum->Amplitudes[index] * spectrum->Amplitudes[index];
                ++count;
            }
        }
        REQUIRE(count > 0);
        return std::sqrt(sum / count);
    };

    // White noise of 100 mV rms sampled every 50 us is 2 * 0.1^2 * 50u = 1e-6 V^2/Hz one-sided; the Hann window reads
    // 1.5 bins of 1 / 19 ms of it as a sine of peak sqrt(2 * 1e-6 * 1.5 * df), a little less where the straight lines
    // between samples attenuate
    const double resolution = 1.0 / transient.Times.back();
    const double expected_floor = std::sqrt(2.0 * 1e-6 * 1.5 * resolution);
    CHECK_THAT(band_rms(input, 200.0, 2000.0), Catch::Matchers::WithinRel(expected_floor, 0.3));
    // A few dozen bins per band scatter by 10% or more, so the limits are wide for any draw, and the seed fixes it
    // The floor stays flat up to the 10 kHz Nyquist band, losing a little to the straight lines between samples
    CHECK_THAT(band_rms(input, 3e3, 4.5e3) / band_rms(input, 200.0, 2000.0), Catch::Matchers::WithinRel(0.93, 0.5));
    // The output follows the floor below the 1.6 kHz corner and is far below it near 10 kHz
    CHECK_THAT(band_rms(output, 100.0, 500.0) / band_rms(input, 100.0, 500.0), Catch::Matchers::WithinRel(1.0, 0.1));
    CHECK(band_rms(output, 8e3, 9.5e3) < 0.25 * band_rms(input, 8e3, 9.5e3));
}

TEST_CASE("The noise example reads as broadband noise of 1 mV/sqrt(Hz) at its input", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("noise_through_rc_low_pass.imcsim", schematic);
    // Nodalys, unlike ngspice, seeds the white noise, so the seed makes every run the same draw
    Core::TransientSettings seeded = schematic.GetSimulationSettings().Transient;
    seeded.Seed = NOISE_EXAMPLE_SEED;
    Core::NodalysBackend nodalys;
    const Core::TransientRun run = nodalys.RunTransient(schematic.GetCircuit(), seeded, std::nullopt, {});
    REQUIRE(run.Result.has_value());
    const Core::Transient &transient = *run.Result;
    const std::size_t input = NodeAt(schematic, {4, 4});

    const double end = transient.Times.back();
    const auto spectrum = GUI::ComputeSpectrum(transient.Times,
                                               transient.NodeVoltages[input],
                                               0.0,
                                               end,
                                               GUI::ChooseSpectrumSampleCount(transient.Times, 0.0, end),
                                               GUI::SpectrumWindow::HANN);
    REQUIRE(spectrum.has_value());
    CHECK(GUI::AnalyzeHarmonics(*spectrum, 10).IsBroadband);

    // 100 mV rms sampled every 50 us is 0.1 * sqrt(2 * 50u) = 1 mV/sqrt(Hz) up to 10 kHz; the straight lines between
    // samples take a little off the top of the band, and a few dozen bins scatter by 10%, so the band is wide
    const std::vector<double> densities = GUI::ComputeNoiseDensities(*spectrum);
    const std::span<const double> frequencies = std::span(spectrum->Frequencies).subspan(1);
    const auto band = GUI::MeasureNoiseBand(frequencies, densities, 200.0, 5e3);
    REQUIRE(band.has_value());
    CHECK_THAT(band->Density, Catch::Matchers::WithinRel(1e-3, 0.3));
    // The tab reads the whole spectrum, much of it past the 10 kHz where the sampled noise rolls off from about 4 kHz;
    // the highest slice median still gives the floor, a little low (0.7 to 1.0 mV/sqrt(Hz) in runs), against the
    // 0.35 mV/sqrt(Hz) the rms over that band gave
    const auto whole = GUI::MeasureNoiseBand(frequencies, densities, 0.0, frequencies.back());
    REQUIRE(whole.has_value());
    INFO(whole->Density);
    CHECK_THAT(whole->Density, Catch::Matchers::WithinRel(1e-3, 0.35));
}

TEST_CASE("The RC example measures its corner frequency over the whole sweep", "[examples]") {
    const auto example =
        std::ranges::find(GUI::GetExamples(), std::string_view("rc_low_pass_filter.imcsim"), &GUI::Example::FileName);
    REQUIRE(example != GUI::GetExamples().end());
    GUI::Schematic schematic;
    OpenOrFail(*example, schematic);

    const Core::ACSweepRun run = Core::RunACSweep(schematic.GetCircuit(), schematic.GetSimulationSettings().ACSweep);
    REQUIRE(run.Result.has_value());
    const Core::ACSweep &sweep = *run.Result;
    // Node 2 is the capacitor, the output of the filter
    REQUIRE(sweep.NodeMagnitudesDecibels.size() > 2);
    const auto statistics = GUI::ComputeBodeStatistics(sweep.Frequencies,
                                                       sweep.NodeMagnitudesDecibels[2],
                                                       sweep.NodePhasesDegrees[2],
                                                       sweep.Frequencies.front(),
                                                       sweep.Frequencies.back());
    REQUIRE(statistics);
    REQUIRE(statistics->UpperCutoff);
    const double corner = 1.0 / (2.0 * std::numbers::pi * 1e3 * 100e-9);
    CHECK_THAT(*statistics->UpperCutoff, Catch::Matchers::WithinRel(corner, 2e-2));
    CHECK_FALSE(statistics->LowerCutoff);
}

TEST_CASE("The Monte Carlo example opens with its tolerances and runs as Monte Carlo", "[examples]") {
    const auto example = std::ranges::find(GUI::GetExamples(),
                                           std::string_view("monte_carlo_rc_low_pass.imcsim"),
                                           &GUI::Example::FileName);
    REQUIRE(example != GUI::GetExamples().end());
    GUI::Schematic schematic;
    OpenOrFail(*example, schematic);

    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    CHECK(settings.Selected == GUI::Analysis::AC_SWEEP);
    CHECK(settings.MonteCarlo.Enabled);
    CHECK(settings.MonteCarlo.Runs == 100);
    CHECK_FALSE(settings.ParameterStep.Enabled);
    const Core::Circuit circuit = schematic.GetCircuit();
    const std::vector<const Core::Component *> varied = Core::FindVariedParts(circuit);
    REQUIRE(varied.size() == 2);
    CHECK(varied[0]->GetName() == "R1");
    CHECK(varied[0]->GetTolerance() == 5.0);
    CHECK(varied[1]->GetName() == "C1");
    CHECK(varied[1]->GetTolerance() == 10.0);
    CHECK_FALSE(Core::CheckMonteCarlo(circuit, settings.MonteCarlo));

    // Every run of the sweep reads a corner, and the nominal one is the RC corner
    const Core::MonteCarloCircuit nominal = Core::BuildMonteCarloCircuit(circuit, settings.MonteCarlo, 0);
    const Core::ACSweepRun run = Core::RunACSweep(nominal.Simulated, settings.ACSweep);
    REQUIRE(run.Result.has_value());
    const GUI::Measurement measured = GUI::MeasureACSweep(*run.Result);
    const auto column =
        std::ranges::find(measured.Columns, GUI::MeasureColumn{.Node = 2, .Kind = GUI::MeasureKind::UPPER_CUTOFF});
    REQUIRE(column != measured.Columns.end());
    const std::optional<double> corner = measured.Values[static_cast<std::size_t>(column - measured.Columns.begin())];
    REQUIRE(corner);
    CHECK_THAT(*corner, Catch::Matchers::WithinRel(1.0 / (2.0 * std::numbers::pi * 1e3 * 100e-9), 2e-2));
}

TEST_CASE("The hybrid-pi model has the gain of its transistor in the middle band only", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("hybrid_pi_model.imcsim", schematic);
    const Core::ACSweepRun run = Core::RunACSweep(schematic.GetCircuit(), schematic.GetSimulationSettings().ACSweep);
    REQUIRE(run.Result.has_value());
    const Core::ACSweep &sweep = *run.Result;
    const std::vector<double> &real = sweep.NodeMagnitudesDecibels[NodeAt(schematic, {13, 6})];
    const std::vector<double> &model = sweep.NodeMagnitudesDecibels[NodeAt(schematic, {21, 18})];
    const auto at = [&sweep](const double frequency) {
        return static_cast<std::size_t>(std::ranges::lower_bound(sweep.Frequencies, frequency)
                                        - sweep.Frequencies.begin());
    };
    // gm (RC || ro) = 227, or 47 dB, for both at 1 kHz
    CHECK_THAT(real[at(1e3)], Catch::Matchers::WithinAbs(47.1, 0.2));
    CHECK_THAT(model[at(1e3)], Catch::Matchers::WithinAbs(real[at(1e3)], 0.1));
    // The junction capacitances of the real transistor cut its gain at high frequency; the model has none
    INFO(std::format("At 50 MHz: real {} dB, model {} dB", real[at(50e6)], model[at(50e6)]));
    CHECK(model[at(50e6)] - real[at(50e6)] > 10.0);
}

TEST_CASE("The ideal transformer doubles the voltage and halves the current", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("ideal_transformer.imcsim", schematic);
    const Core::TransientRun run =
        Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
    REQUIRE(run.Result.has_value());
    const Core::Transient &transient = *run.Result;
    const double primary = PeakOf(transient.NodeVoltages[NodeAt(schematic, {4, 6})]);
    const double secondary = PeakOf(transient.NodeVoltages[NodeAt(schematic, {16, 6})]);
    CHECK_THAT(primary, Catch::Matchers::WithinRel(5.0, 1e-3));
    CHECK_THAT(secondary, Catch::Matchers::WithinRel(10.0, 1e-3));
    const auto current = [&transient](const std::string &name) {
        const auto trace = std::ranges::find(transient.Currents, name, &Core::ComponentTrace::Name);
        REQUIRE(trace != transient.Currents.end());
        return PeakOf(trace->Values);
    };
    // 10 V on 100 Ohm, and twice that drawn from the primary: the source sees 25 Ohm
    CHECK_THAT(current("R1"), Catch::Matchers::WithinRel(0.1, 1e-3));
    CHECK_THAT(current("F1"), Catch::Matchers::WithinRel(0.2, 1e-3));
}

TEST_CASE("The load pulls the divider output below its unloaded value", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("voltage_divider.imcsim", schematic);
    const Core::OperatingPointRun run = Core::RunOperatingPoint(schematic.GetCircuit());
    REQUIRE(run.Result.has_value());
    // 10k from 10 V over 10k in parallel with 10k: 10 * 5k / 15k
    CHECK_THAT(run.Result->NodeVoltages[NodeAt(schematic, {6, 10})], Catch::Matchers::WithinRel(10.0 / 3.0, 1e-3));
    const auto current = [&run](const std::string &name) {
        const auto found = std::ranges::find(run.Result->Currents, name, &Core::ComponentCurrent::Name);
        REQUIRE(found != run.Result->Currents.end());
        return found->Current;
    };
    CHECK_THAT(current("R1"), Catch::Matchers::WithinRel(2.0 / 3.0 * 1e-3, 1e-3));
    CHECK_THAT(current("R3"), Catch::Matchers::WithinRel(1.0 / 3.0 * 1e-3, 1e-3));
}

TEST_CASE("The Zener holds the output near its breakdown voltage once the supply passes it", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("zener_regulator.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    const Core::DCSweepRun run = Core::RunDCSweep(schematic.GetCircuit(), {.Swept = settings.SweptRange});
    REQUIRE(run.Result.has_value());
    const Core::DCSweep &sweep = *run.Result;
    REQUIRE(sweep.Curves.size() == 1);
    const std::vector<double> &output = sweep.Curves.front().NodeVoltages[NodeAt(schematic, {12, 6})];
    const auto at = [&sweep](const double supply) {
        return static_cast<std::size_t>(std::ranges::lower_bound(sweep.SweptValues, supply - 1e-6)
                                        - sweep.SweptValues.begin());
    };
    // Below breakdown the 330 Ohm and the 1k load divide the supply
    CHECK_THAT(output[at(3.0)], Catch::Matchers::WithinRel(3.0 * 1000.0 / 1330.0, 2e-2));
    CHECK_THAT(output[at(12.0)], Catch::Matchers::WithinAbs(5.1, 0.4));
    CHECK_THAT(output[at(20.0)], Catch::Matchers::WithinAbs(5.1, 0.4));
    CHECK(output[at(20.0)] - output[at(12.0)] < 0.3);
}

TEST_CASE("The Schottky conducts first, then the 1N4007, then the 1N4148", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("diode_curves.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    const Core::DCSweepRun run = Core::RunDCSweep(schematic.GetCircuit(), {.Swept = settings.SweptRange});
    REQUIRE(run.Result.has_value());
    const Core::DCSweep &sweep = *run.Result;
    const auto current_at = [&sweep](const std::string &name, const double volts) {
        const auto trace = std::ranges::find(sweep.Curves.front().Currents, name, &Core::ComponentTrace::Name);
        REQUIRE(trace != sweep.Curves.front().Currents.end());
        const auto index = static_cast<std::size_t>(std::ranges::lower_bound(sweep.SweptValues, volts - 1e-6)
                                                    - sweep.SweptValues.begin());
        return trace->Values[index];
    };
    for (const double volts : {0.3, 0.5}) {
        INFO(std::format("At {} V: 1N4148 {} A, 1N4007 {} A, 1N5819 {} A",
                         volts,
                         current_at("D1", volts),
                         current_at("D2", volts),
                         current_at("D3", volts)));
        CHECK(current_at("D3", volts) > current_at("D1", volts));
        CHECK(current_at("D2", volts) > current_at("D1", volts));
    }
}

TEST_CASE("The series RLC peaks at its resonance with the bandwidth its quality factor gives", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("series_rlc.imcsim", schematic);
    const Core::ACSweepRun run = Core::RunACSweep(schematic.GetCircuit(), schematic.GetSimulationSettings().ACSweep);
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    const Core::ACSweep &sweep = *run.Result;
    const std::size_t output = NodeAt(schematic, {17, 4});
    const auto statistics = GUI::ComputeBodeStatistics(sweep.Frequencies,
                                                       sweep.NodeMagnitudesDecibels[output],
                                                       sweep.NodePhasesDegrees[output],
                                                       sweep.Frequencies.front(),
                                                       sweep.Frequencies.back());
    REQUIRE(statistics);
    const double resonance = 1.0 / (2.0 * std::numbers::pi * std::sqrt(10e-3 * 100e-9));
    CHECK_THAT(statistics->PeakFrequency, Catch::Matchers::WithinRel(resonance, 3e-2));
    CHECK_THAT(statistics->PeakGain, Catch::Matchers::WithinAbs(0.0, 0.1));
    REQUIRE(statistics->LowerCutoff);
    REQUIRE(statistics->UpperCutoff);
    // Bandwidth R / (2 pi L)
    const double bandwidth = 100.0 / (2.0 * std::numbers::pi * 10e-3);
    CHECK_THAT(*statistics->UpperCutoff - *statistics->LowerCutoff, Catch::Matchers::WithinRel(bandwidth, 5e-2));
}

TEST_CASE("The NMOS pulls its drain low only while the gate is high", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("nmos_switch.imcsim", schematic);
    const Core::TransientRun run =
        Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
    REQUIRE(run.Result.has_value());
    const Core::Transient &transient = *run.Result;
    const std::vector<double> &gate = transient.NodeVoltages[NodeAt(schematic, {2, 12})];
    const std::vector<double> &drain = transient.NodeVoltages[NodeAt(schematic, {12, 9})];
    double on_drain = 0.0;
    double off_drain = 12.0;
    for (std::size_t i = 0; i < gate.size(); ++i) {
        // Away from the edges, where the gate capacitance still moves
        if (gate[i] > 4.9 && transient.Times[i] > 0.1e-3) {
            on_drain = std::max(on_drain, drain[i]);
        } else if (gate[i] < 0.1 && transient.Times[i] > 0.1e-3) {
            off_drain = std::min(off_drain, drain[i]);
        }
    }
    INFO(std::format("Drain {} V while on, at least {} V while off", on_drain, off_drain));
    CHECK(on_drain < 1.0);
    CHECK(off_drain > 11.9);
}

TEST_CASE("The MOSFET drain current grows with the gate voltage", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("mosfet_output_characteristics.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    REQUIRE(settings.StepSource);
    const Core::DCSweepRun run =
        Core::RunDCSweep(schematic.GetCircuit(), {.Swept = settings.SweptRange, .Stepped = settings.SteppedRange});
    REQUIRE(run.Result.has_value());
    const Core::DCSweep &sweep = *run.Result;
    REQUIRE(sweep.Curves.size() == 5);
    double previous = 0.0;
    for (const Core::DCSweepCurve &curve : sweep.Curves) {
        const auto trace = std::ranges::find(curve.Currents, "M1.D", &Core::ComponentTrace::Name);
        REQUIRE(trace != curve.Currents.end());
        const double saturated = trace->Values.back();
        INFO(std::format("Gate {} V: {} A at the end of the sweep", curve.StepValue, saturated));
        CHECK(saturated > previous);
        previous = saturated;
    }
}

TEST_CASE("The class B stage has a dead zone around zero that the class AB stage does not", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("class_ab_amplifier.imcsim", schematic);
    const Core::TransientRun run =
        Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
    REQUIRE(run.Result.has_value());
    const Core::Transient &transient = *run.Result;
    const std::vector<double> &input = transient.NodeVoltages[NodeAt(schematic, {2, 18})];
    const std::vector<double> &class_b = transient.NodeVoltages[NodeAt(schematic, {15, 18})];
    const std::vector<double> &class_ab = transient.NodeVoltages[NodeAt(schematic, {39, 18})];
    double dead_zone_b = 0.0;
    double tracking_error_ab = 0.0;
    for (std::size_t i = 0; i < input.size(); ++i) {
        // Skip the first millisecond, while the coupling capacitor settles
        if (transient.Times[i] < 1e-3) {
            continue;
        }
        if (std::abs(input[i]) < 0.3) {
            dead_zone_b = std::max(dead_zone_b, std::abs(class_b[i]));
        }
        tracking_error_ab = std::max(tracking_error_ab, std::abs(class_ab[i] - 0.9 * input[i]));
    }
    // The labels name the nodes the plots show, and IN joins the input to the class AB stage with no wire
    const auto net_name = [&schematic](const GUI::GridPoint point) {
        return schematic.GetConnectivity().GetNetName(*schematic.GetConnectivity().GetNode(point));
    };
    CHECK(net_name({2, 18}) == "IN");
    CHECK(net_name({26, 17}) == "IN");
    CHECK(net_name({15, 18}) == "OUT_B");
    CHECK(net_name({39, 18}) == "OUT_AB");
    // No transistor of the class B stage conducts below about 0.6 V; the class AB one follows the input
    CHECK(dead_zone_b < 0.01);
    CHECK(tracking_error_ab < 0.2);
    CHECK(PeakOf(class_ab) > 1.2);
    CHECK(PeakOf(class_b) < 0.8);
}

namespace {

/**
 * @brief   Gain in dB of a node at the sweep point nearest to a frequency.
 */
double GainAt(const Core::ACSweep &sweep, const std::size_t node, const double frequency) {
    const auto index = static_cast<std::size_t>(std::ranges::lower_bound(sweep.Frequencies, frequency * 0.999)
                                                - sweep.Frequencies.begin());
    return sweep.NodeMagnitudesDecibels[node][index];
}

/**
 * @brief   Runs the AC sweep of an example with its own settings.
 */
Core::ACSweep SweepOf(GUI::Schematic &schematic) {
    const Core::ACSweepRun run = Core::RunACSweep(schematic.GetCircuit(), schematic.GetSimulationSettings().ACSweep);
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    return *run.Result;
}

GUI::BodeStatistics BodeOf(const Core::ACSweep &sweep, const std::size_t node) {
    const auto statistics = GUI::ComputeBodeStatistics(sweep.Frequencies,
                                                       sweep.NodeMagnitudesDecibels[node],
                                                       sweep.NodePhasesDegrees[node],
                                                       sweep.Frequencies.front(),
                                                       sweep.Frequencies.back());
    REQUIRE(statistics);
    return *statistics;
}

} // namespace

TEST_CASE("The non-inverting amplifier has a gain of 11 that falls at the gain-bandwidth over 11", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("non_inverting_amplifier.imcsim", schematic);
    const Core::ACSweep sweep = SweepOf(schematic);
    const std::size_t output = NodeAt(schematic, {16, 1});
    CHECK_THAT(GainAt(sweep, output, 1e3), Catch::Matchers::WithinAbs(20.0 * std::log10(11.0), 0.3));
    const GUI::BodeStatistics bode = BodeOf(sweep, output);
    REQUIRE(bode.UpperCutoff);
    CHECK_THAT(*bode.UpperCutoff, Catch::Matchers::WithinRel(1e6 / 11.0, 0.1));
}

TEST_CASE("The integrator falls 20 dB per decade and crosses 0 dB at 1 over 2 pi R C", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("op_amp_integrator.imcsim", schematic);
    const Core::ACSweep sweep = SweepOf(schematic);
    const std::size_t output = NodeAt(schematic, {16, 1});
    CHECK_THAT(GainAt(sweep, output, 1e3) - GainAt(sweep, output, 1e4), Catch::Matchers::WithinAbs(20.0, 1.0));
    const GUI::BodeStatistics bode = BodeOf(sweep, output);
    REQUIRE(bode.UnityGainFrequency);
    CHECK_THAT(*bode.UnityGainFrequency,
               Catch::Matchers::WithinRel(1.0 / (2.0 * std::numbers::pi * 10e3 * 10e-9), 0.1));
}

TEST_CASE("The Schmitt trigger flips only when the input crosses its thresholds", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("schmitt_trigger.imcsim", schematic);
    const Core::TransientRun run =
        Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
    REQUIRE(run.Result.has_value());
    const Core::Transient &transient = *run.Result;
    const std::vector<double> &input = transient.NodeVoltages[NodeAt(schematic, {2, 7})];
    const std::vector<double> &output = transient.NodeVoltages[NodeAt(schematic, {16, 15})];
    // The output saturates near the supplies, and the thresholds are that swing over 1 + 10k / 1k
    const double threshold = PeakOf(output) / 11.0;
    int flips = 0;
    for (std::size_t i = 1; i < output.size(); ++i) {
        if (output[i - 1] * output[i] >= 0.0) {
            continue;
        }
        ++flips;
        INFO(std::format("Flip at {} s with the input at {} V", transient.Times[i], input[i]));
        // The input is on the inverting side, so the output falls only after it passes the upper threshold and
        // rises only after it passes the lower one. The output takes a moment to slew through zero, so the input
        // is a little past the threshold by then
        if (output[i] < 0.0) {
            CHECK(input[i] > threshold - 0.1);
        } else {
            CHECK(input[i] < -threshold + 0.1);
        }
    }
    // Three cycles of 1 kHz give six crossings of a threshold. The circuit is bistable at rest, so ngspice may start
    // the output on either supply, and then the first crossing flips nothing: that varies with the platform
    CHECK(flips >= 4);
    CHECK(flips <= 6);
    CHECK(PeakOf(output) > 13.0);
}

TEST_CASE("The Sallen-Key filter has its corner near 1.1 kHz and falls 40 dB per decade", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("sallen_key_low_pass.imcsim", schematic);
    const Core::ACSweep sweep = SweepOf(schematic);
    const std::size_t output = NodeAt(schematic, {14, 21});
    // fc = 1 / (2 pi R sqrt(C1 C2)) = 1.07 kHz, and Q = 0.74 moves the -3 dB point up to 1.12 kHz
    const GUI::BodeStatistics bode = BodeOf(sweep, output);
    REQUIRE(bode.UpperCutoff);
    CHECK_THAT(*bode.UpperCutoff, Catch::Matchers::WithinRel(1.12e3, 0.05));
    CHECK_THAT(GainAt(sweep, output, 1e4) - GainAt(sweep, output, 1e5), Catch::Matchers::WithinAbs(40.0, 1.0));
}

TEST_CASE(
    "The pole-zero example finds one clean pair at the natural frequency and Q of the RLC, and the AC sweep agrees",
    "[examples]") {
    GUI::Schematic schematic;
    OpenExample("rlc_low_pass_poles_and_zeros.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    CHECK(settings.Selected == GUI::Analysis::POLE_ZERO);
    REQUIRE(settings.PoleZeroOutput.has_value());
    const int output = static_cast<int>(NodeAt(schematic, *settings.PoleZeroOutput));

    const Core::PoleZeroRun run =
        Core::RunPoleZero(schematic.GetCircuit(), {.OutputNode = output, .InputSource = settings.PoleZeroSource});
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    // A teaching example must be clean: no warning from the solver, and a single pole pair in the left half-plane
    CHECK(run.Result->Warnings.empty());
    CHECK(run.Result->CancelledPairs == 0);
    REQUIRE(run.Result->Roots.size() == 1);
    const Core::PoleZeroRoot &pair = run.Result->Roots.front();
    CHECK(pair.IsPole);
    CHECK_FALSE(pair.IsRightHalfPlane);
    // f0 = 1 / (2 pi sqrt(LC)) = 5.03 kHz and Q = sqrt(L / C) / R = 3.16
    CHECK_THAT(pair.NaturalFrequencyHertz, Catch::Matchers::WithinRel(5.033e3, 0.01));
    REQUIRE(pair.QualityFactor.has_value());
    CHECK_THAT(*pair.QualityFactor, Catch::Matchers::WithinRel(3.162, 0.01));

    // The response peaks a little below f0, at f0 sqrt(1 - 1 / (2 Q^2)), by Q / sqrt(1 - 1 / (4 Q^2)) in gain
    const Core::ACSweep sweep = SweepOf(schematic);
    const GUI::BodeStatistics bode = BodeOf(sweep, static_cast<std::size_t>(output));
    const double q = *pair.QualityFactor;
    CHECK_THAT(bode.PeakFrequency,
               Catch::Matchers::WithinRel(pair.NaturalFrequencyHertz * std::sqrt(1.0 - 1.0 / (2.0 * q * q)), 0.03));
    CHECK_THAT(bode.PeakGain,
               Catch::Matchers::WithinAbs(20.0 * std::log10(q / std::sqrt(1.0 - 1.0 / (4.0 * q * q))), 0.3));
}

TEST_CASE("The common-emitter amplifier has a mid-band gain of about 43 dB between its two corners", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("common_emitter_amplifier.imcsim", schematic);
    const Core::OperatingPointRun operating_point = Core::RunOperatingPoint(schematic.GetCircuit());
    REQUIRE(operating_point.Result.has_value());
    const auto collector = std::ranges::find(operating_point.Result->Currents, "Q1.C", &Core::ComponentCurrent::Name);
    REQUIRE(collector != operating_point.Result->Currents.end());
    CHECK_THAT(collector->Current, Catch::Matchers::WithinAbs(1.2e-3, 0.2e-3));

    const Core::ACSweep sweep = SweepOf(schematic);
    const std::size_t output = NodeAt(schematic, {23, 14});
    CHECK_THAT(GainAt(sweep, output, 1e3), Catch::Matchers::WithinAbs(43.0, 1.0));
    const GUI::BodeStatistics bode = BodeOf(sweep, output);
    REQUIRE(bode.LowerCutoff);
    REQUIRE(bode.UpperCutoff);
    CHECK(*bode.LowerCutoff > 30.0);
    CHECK(*bode.LowerCutoff < 150.0);
    CHECK(*bode.UpperCutoff > 5e6);
}

TEST_CASE("The bias example finds the divider resistors the most influential on the base voltage", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("bias_sensitivity.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    CHECK(settings.Selected == GUI::Analysis::SENSITIVITY);
    REQUIRE(settings.SensitivityOutput.has_value());
    const int base = static_cast<int>(NodeAt(schematic, *settings.SensitivityOutput));

    const Core::SensitivityRun run = Core::RunSensitivity(schematic.GetCircuit(), {.OutputNode = base});
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    // ngspice notes that the sine source is taken at its DC value, which is no warning: a clean run reports none
    for (const Core::SimulatorMessage &message : run.Messages) {
        INFO(message.Text);
        CHECK_FALSE(message.FromErrorStream);
    }
    const std::vector<Core::PartSensitivity> &parts = run.Result->Parts;
    const auto find = [&parts](const std::string_view name) {
        const auto found = std::ranges::find(parts, name, &Core::PartSensitivity::Name);
        REQUIRE(found != parts.end());
        return *found;
    };
    // The supply sets the base through the divider, so it leads, and R1 and R2 follow with opposite signs, a larger R1
    // lowering the base and a larger R2 raising it, by about 1.5 V for 100 %
    CHECK(parts.front().Name == "V1");
    CHECK(find("R1").Normalized < 0.0);
    CHECK(find("R2").Normalized > 0.0);
    CHECK_THAT(std::abs(find("R1").Normalized), Catch::Matchers::WithinAbs(1.5, 0.2));
    CHECK_THAT(std::abs(find("R2").Normalized), Catch::Matchers::WithinAbs(1.5, 0.2));
    // The load and the collector side hardly matter for the bias
    CHECK(std::abs(find("R5").Normalized) < 0.01 * std::abs(find("R1").Normalized));
    CHECK(std::abs(find("R3").Normalized) < 0.2 * std::abs(find("R1").Normalized));
}

TEST_CASE("The current mirror copies the reference current while Q2 is out of saturation", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("current_mirror.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    REQUIRE(settings.StepSource);
    const Core::DCSweepRun run =
        Core::RunDCSweep(schematic.GetCircuit(), {.Swept = settings.SweptRange, .Stepped = settings.SteppedRange});
    REQUIRE(run.Result.has_value());
    const Core::DCSweep &sweep = *run.Result;
    REQUIRE(sweep.Curves.size() == 5);
    const auto index_of = [&sweep](const double volts) {
        return static_cast<std::size_t>(std::ranges::lower_bound(sweep.SweptValues, volts - 1e-6)
                                        - sweep.SweptValues.begin());
    };
    for (const Core::DCSweepCurve &curve : sweep.Curves) {
        const auto trace = std::ranges::find(curve.Currents, "Q2.C", &Core::ComponentTrace::Name);
        REQUIRE(trace != curve.Currents.end());
        // The reference branch is the supply less one Vbe over 10k
        const double reference = (curve.StepValue - 0.7) / 10e3;
        INFO(std::format("Supply {} V: reference {} A, mirrored {} A at 5 V and {} A at 0.3 V",
                         curve.StepValue,
                         reference,
                         trace->Values[index_of(5.0)],
                         trace->Values[index_of(0.3)]));
        CHECK_THAT(trace->Values[index_of(5.0)], Catch::Matchers::WithinRel(reference, 0.15));
        // No current with 0 V across Q2, and the full copy once it is out of saturation
        CHECK(trace->Values[index_of(0.0)] < 0.1 * reference);
        CHECK(trace->Values[index_of(0.3)] > 0.9 * reference);
        CHECK(trace->Values[index_of(10.0)] > trace->Values[index_of(2.0)]);
    }
}

TEST_CASE("The bistable example lands in the state its nodesets pick, on both engines, and in the other when swapped",
          "[examples]") {
    // A saturated collector reads below this level, in volts, and a cut-off one above the other
    constexpr double LOW_LEVEL_VOLTS = 0.5;
    constexpr double HIGH_LEVEL_VOLTS = 4.0;
    constexpr double FIRST_ON_VOLTS = 0.2;
    constexpr double SECOND_ON_VOLTS = 5.0;

    GUI::Schematic schematic;
    OpenExample("bistable_nodeset.imcsim", schematic);
    CHECK(schematic.GetSimulationSettings().Selected == GUI::Analysis::OPERATING_POINT);
    const std::size_t first_collector = NodeAt(schematic, {13, 12});
    const std::size_t second_collector = NodeAt(schematic, {29, 12});

    // The nodesets are the first on the first collector (left) and the second on the second one (right)
    std::vector<Core::Component *> nodesets;
    for (const auto &element : schematic.GetElements()) {
        if (element->GetComponent().GetType() == Core::ComponentType::NODESET) {
            nodesets.push_back(&element->GetComponent());
        }
    }
    REQUIRE(nodesets.size() == 2);
    std::ranges::sort(nodesets, {}, [](const Core::Component *nodeset) { return nodeset->GetValue(); });
    // Sorted by value, the first is 0.2 V (on the first collector) and the second 5 V
    REQUIRE(nodesets[0]->GetValue() == FIRST_ON_VOLTS);
    REQUIRE(nodesets[1]->GetValue() == SECOND_ON_VOLTS);

    const auto check_state = [&](const bool is_first_on) {
        const Core::OperatingPointRun run = Core::RunOperatingPoint(schematic.GetCircuit());
        REQUIRE(run.Result.has_value());
        const double first = run.Result->NodeVoltages[first_collector];
        const double second = run.Result->NodeVoltages[second_collector];
        INFO(std::format("First collector {} V, second collector {} V", first, second));
        CHECK((is_first_on ? first : second) < LOW_LEVEL_VOLTS);
        CHECK((is_first_on ? second : first) > HIGH_LEVEL_VOLTS);
    };
    const auto check_both_engines = [&](const bool is_first_on) {
        SECTION("ngspice") {
            check_state(is_first_on);
        }
        SECTION("Nodalys") {
            const TestSupport::NodalysInUse nodalys_in_use;
            check_state(is_first_on);
        }
    };

    SECTION("As saved, the first transistor conducts") {
        check_both_engines(true);
    }
    SECTION("With the nodesets swapped, the second transistor conducts") {
        // The 0.2 V nodeset is the one on the first collector, so each takes the other's value
        nodesets[0]->SetValue(SECOND_ON_VOLTS);
        nodesets[1]->SetValue(FIRST_ON_VOLTS);
        check_both_engines(false);
    }
}

TEST_CASE("Every example is in a group, and the examples of a group are listed together", "[examples]") {
    const std::vector<const char *> groups = GUI::GetExampleGroups();
    REQUIRE_FALSE(groups.empty());
    // Each group once
    for (std::size_t i = 0; i < groups.size(); ++i) {
        for (std::size_t j = i + 1; j < groups.size(); ++j) {
            CHECK(std::string_view(groups[i]) != std::string_view(groups[j]));
        }
    }
    // Walking the list never comes back to an earlier group, so the menu shows each in one run
    std::size_t current = 0;
    for (const GUI::Example &example : GUI::GetExamples()) {
        INFO(example.Title);
        const auto group = std::ranges::find_if(groups, [&example](const char *name) {
            return std::string_view(name) == example.Group;
        });
        REQUIRE(group != groups.end());
        const auto index = static_cast<std::size_t>(group - groups.begin());
        CHECK(index >= current);
        current = index;
    }
}

TEST_CASE("The LED dimmer lights the LED more as the potentiometer is turned toward its supply end", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("potentiometer_led_dimmer.imcsim", schematic);
    const auto pot = std::ranges::find_if(schematic.GetElements(), [](const auto &element) {
        return element->GetComponent().GetType() == Core::ComponentType::POTENTIOMETER;
    });
    REQUIRE(pot != schematic.GetElements().end());
    auto &potentiometer = static_cast<Core::Potentiometer &>((*pot)->GetComponent());
    const auto led_current = [&schematic] {
        const Core::OperatingPointRun run = Core::RunOperatingPoint(schematic.GetCircuit());
        REQUIRE(run.Result.has_value());
        const auto led = std::ranges::find(run.Result->Currents, "D1", &Core::ComponentCurrent::Name);
        REQUIRE(led != run.Result->Currents.end());
        return led->Current;
    };
    // The wiper sits at 30% when the example opens: a 3k rheostat
    CHECK_THAT(potentiometer.GetWiper(), Catch::Matchers::WithinAbs(0.3, 1e-12));
    CHECK_THAT(led_current(), Catch::Matchers::WithinAbs(1e-3, 0.3e-3));
    potentiometer.SetWiper(0.0);
    CHECK_THAT(led_current(), Catch::Matchers::WithinAbs(14e-3, 2e-3));
    potentiometer.SetWiper(1.0);
    CHECK(led_current() < 0.5e-3);
}

TEST_CASE("The series switches light their LED only when both are closed, and the parallel ones when either is",
          "[examples]") {
    GUI::Schematic schematic;
    OpenExample("switches_and_or.imcsim", schematic);
    const auto set_closed = [&schematic](const std::string &name, const bool closed) {
        const auto element = std::ranges::find_if(schematic.GetElements(), [&name](const auto &part) {
            return part->GetComponent().GetName() == name;
        });
        REQUIRE(element != schematic.GetElements().end());
        static_cast<Core::Switch &>((*element)->GetComponent()).SetClosed(closed);
    };
    const auto lit = [&schematic](const std::string &led) {
        const Core::OperatingPointRun run = Core::RunOperatingPoint(schematic.GetCircuit());
        REQUIRE(run.Result.has_value());
        const auto found = std::ranges::find(run.Result->Currents, led, &Core::ComponentCurrent::Name);
        REQUIRE(found != run.Result->Currents.end());
        return found->Current > 5e-3;
    };
    for (const bool first : {false, true}) {
        for (const bool second : {false, true}) {
            INFO(std::format("First switch {}, second {}", first ? "closed" : "open", second ? "closed" : "open"));
            set_closed("SW1", first);
            set_closed("SW2", second);
            set_closed("SW3", first);
            set_closed("SW4", second);
            CHECK(lit("D1") == (first && second));
            CHECK(lit("D2") == (first || second));
        }
    }
}

TEST_CASE("The buck converter settles near its duty cycle times the supply, after ringing at the LC resonance",
          "[examples]") {
    GUI::Schematic schematic;
    OpenExample("buck_converter.imcsim", schematic);
    const Core::TransientRun run =
        Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
    REQUIRE(run.Result.has_value());
    const Core::Transient &transient = *run.Result;
    const std::vector<double> &output = transient.NodeVoltages[NodeAt(schematic, {18, 10})];
    double settled_low = 1e9;
    double settled_high = -1e9;
    double highest = 0.0;
    for (std::size_t index = 0; index < output.size(); ++index) {
        highest = std::max(highest, output[index]);
        if (transient.Times[index] > 6e-3) {
            settled_low = std::min(settled_low, output[index]);
            settled_high = std::max(settled_high, output[index]);
        }
    }
    INFO(std::format("Settled between {} and {} V, peak {} V", settled_low, settled_high, highest));
    // 50% of 12 V, less the drops of the switch and the diode
    CHECK_THAT((settled_low + settled_high) / 2.0, Catch::Matchers::WithinAbs(5.8, 0.3));
    CHECK(settled_high - settled_low < 0.5);
    // The LC filter overshoots on the way up
    CHECK(highest > 8.0);
}

TEST_CASE("The buck converter's switch node peaks near its true 19 V on both engines, since the step resolves the ring",
          "[examples]") {
    GUI::Schematic schematic;
    OpenExample("buck_converter.imcsim", schematic);
    const Core::Circuit circuit = schematic.GetCircuit();
    const Core::TransientSettings &settings = schematic.GetSimulationSettings().Transient;
    // The diode node rings after each edge at about 17 us, which the step has to resolve in many points
    const std::size_t switch_node = NodeAt(schematic, {14, 10});
    Core::NodalysBackend nodalys;
    for (Core::SimulationBackend *backend : std::array<Core::SimulationBackend *, 2>{&Core::GetBackend(), &nodalys}) {
        const Core::TransientRun run = backend->RunTransient(circuit, settings, std::nullopt, {});
        REQUIRE(run.Result.has_value());
        const double peak = PeakOf(run.Result->NodeVoltages[switch_node]);
        INFO(std::format("peak {} V", peak));
        CHECK_THAT(peak, Catch::Matchers::WithinAbs(19.3, 1.0));
    }
}

TEST_CASE("The relay contact closes and opens a coil time constant after the transistor does", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("relay_driver.imcsim", schematic);
    const Core::TransientRun run =
        Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
    REQUIRE(run.Result.has_value());
    const Core::Transient &transient = *run.Result;
    const std::vector<double> &load = transient.NodeVoltages[NodeAt(schematic, {16, 12})];
    const std::vector<double> &collector = transient.NodeVoltages[NodeAt(schematic, {8, 12})];
    double closing = -1.0;
    double opening = -1.0;
    for (std::size_t index = 0; index < load.size(); ++index) {
        const double time = transient.Times[index];
        if (closing < 0.0 && load[index] > 6.0) {
            closing = time;
        }
        // The base drive falls at 10 ms
        if (closing > 0.0 && opening < 0.0 && time > 10e-3 && load[index] < 6.0) {
            opening = time;
        }
    }
    INFO(std::format("Closed at {} s and opened at {} s", closing, opening));
    // The coil current takes about L / R = 0.7 ms to build up to the pull-in value, and to die away to the drop-out one
    REQUIRE(closing > 0.0);
    CHECK_THAT(closing, Catch::Matchers::WithinAbs(0.9e-3, 0.15e-3));
    REQUIRE(opening > 0.0);
    CHECK_THAT(opening - 10e-3, Catch::Matchers::WithinAbs(0.85e-3, 0.3e-3));
    // The flyback diode holds the collector a diode drop above the coil supply
    CHECK(PeakOf(collector) < 6.5);
    CHECK(PeakOf(load) > 11.5);
}

TEST_CASE("The transformer steps 34 V down to about half, and the bridge and capacitor make DC of it", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("transformer_power_supply.imcsim", schematic);
    const Core::TransientRun run =
        Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
    REQUIRE(run.Result.has_value());
    const Core::Transient &transient = *run.Result;
    const std::vector<double> &input = transient.NodeVoltages[NodeAt(schematic, {3, 9})];
    const std::vector<double> &secondary = transient.NodeVoltages[NodeAt(schematic, {11, 9})];
    const std::vector<double> &output = transient.NodeVoltages[NodeAt(schematic, {15, 6})];
    // Past the first cycles, when the reservoir capacitor has charged
    double output_low = 1e9;
    double output_high = -1e9;
    double input_peak = 0.0;
    double secondary_peak = 0.0;
    for (std::size_t index = 0; index < output.size(); ++index) {
        if (transient.Times[index] < 30e-3) {
            continue;
        }
        output_low = std::min(output_low, output[index]);
        output_high = std::max(output_high, output[index]);
        input_peak = std::max(input_peak, std::abs(input[index]));
        secondary_peak = std::max(secondary_peak, std::abs(secondary[index]));
    }
    INFO(std::format("Output between {} and {} V, secondary peak {} V", output_low, output_high, secondary_peak));
    CHECK_THAT(input_peak, Catch::Matchers::WithinRel(34.0, 1e-3));
    // Half of 34 V, less what the winding resistances and the current pulses take
    CHECK_THAT(secondary_peak, Catch::Matchers::WithinAbs(16.0, 1.0));
    // The peak of the secondary less two diode drops, with a ripple of about a volt
    CHECK_THAT(output_high, Catch::Matchers::WithinAbs(15.4, 1.0));
    CHECK(output_high - output_low < 1.6);
    CHECK(output_low > 13.0);
    const auto primary = std::ranges::find(transient.Currents, "T1.P", &Core::ComponentTrace::Name);
    REQUIRE(primary != transient.Currents.end());
    // The capacitor takes its charge in short pulses, which the primary feeds at half the current
    CHECK(PeakOf(primary->Values) > 1.0);
}

TEST_CASE("The SR latch is set at the start, and with both inputs idle has no operating point but powers up",
          "[examples]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    GUI::Schematic schematic;
    OpenExample("sr_latch.imcsim", schematic);
    const Core::TransientRun run =
        Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
    REQUIRE(run.Result.has_value());
    const Core::Transient &transient = *run.Result;
    const std::vector<double> &q = transient.NodeVoltages[NodeAt(schematic, {24, 17})];
    const std::vector<double> &qn = transient.NodeVoltages[NodeAt(schematic, {24, 7})];
    const auto at = [&transient](const std::vector<double> &values, const double time) {
        return values[static_cast<std::size_t>(std::ranges::lower_bound(transient.Times, time)
                                               - transient.Times.begin())];
    };
    // S_BAR low from 0 to 1 ms sets Q, which holds with both inputs high; R_BAR low from 3 to 4 ms resets it
    CHECK(at(q, 0.5e-3) > 4.0);
    CHECK(at(qn, 0.5e-3) < 0.1);
    CHECK(at(q, 2.0e-3) > 4.0);
    CHECK(at(q, 3.5e-3) < 0.1);
    CHECK(at(qn, 3.5e-3) > 4.0);
    CHECK(at(qn, 5.0e-3) > 4.0);
    // The second set at 6 ms
    CHECK(at(q, 6.5e-3) > 4.0);

    // Held high on both inputs from the start, the latch has no state to start from
    for (const std::unique_ptr<GUI::UIElement> &element : schematic.GetElements()) {
        if (Core::IsSource(element->GetComponent().GetType())) {
            auto &source = static_cast<Core::Source &>(element->GetComponent());
            source.SetSourceType(Core::Source::SourceType::DC);
            source.SetValue(5.0);
        }
    }
    const Core::OperatingPointRun idle = Core::RunOperatingPoint(schematic.GetCircuit());
    REQUIRE_FALSE(idle.Result.has_value());
    CHECK(idle.Result.error().find("needs one input at a defined level") != std::string::npos);

    // A transient starts the idle latch from 0 V instead, and it settles into one of its two states
    const Core::TransientRun power_up =
        Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
    REQUIRE(power_up.Result.has_value());
    CHECK(power_up.Result->Warnings.size() == 1);
    const std::vector<double> &idle_q = power_up.Result->NodeVoltages[NodeAt(schematic, {24, 17})];
    const std::vector<double> &idle_qn = power_up.Result->NodeVoltages[NodeAt(schematic, {24, 7})];
    INFO(std::format("Q = {} V, Q bar = {} V at the end", idle_q.back(), idle_qn.back()));
    CHECK(std::abs(idle_q.back() - idle_qn.back()) > 4.0);
}

namespace {

/**
 * @brief   The voltage of a node at one instant of a transient.
 */
double VoltageAt(const Core::Transient &transient, const std::size_t node, const double time) {
    const auto index =
        static_cast<std::size_t>(std::ranges::lower_bound(transient.Times, time) - transient.Times.begin());
    return transient.NodeVoltages[node][index];
}

/**
 * @brief   A logic output reads high above 4 V and low below 0.1 V, which a LED load pulls from the full 5 V to about
 *          4.6 V.
 */
void CheckLevel(const Core::Transient &transient, const std::size_t node, const double time, const bool high) {
    INFO(std::format("at {} s", time));
    const double voltage = VoltageAt(transient, node, time);
    CHECK((high ? voltage > 4.0 : voltage < 0.1));
}

Core::TransientRun RunExampleTransient(GUI::Schematic &schematic) {
    Core::TransientRun run = Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
    REQUIRE(run.Result.has_value());
    return run;
}

} // namespace

TEST_CASE("The four gates follow their truth tables through the four input combinations", "[examples]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    GUI::Schematic schematic;
    OpenExample("logic_gates.imcsim", schematic);
    const Core::TransientRun run = RunExampleTransient(schematic);
    const Core::Transient &transient = *run.Result;
    const std::size_t and_node = NodeAt(schematic, {31, 6});
    const std::size_t or_node = NodeAt(schematic, {31, 14});
    const std::size_t nand_node = NodeAt(schematic, {31, 22});
    const std::size_t xor_node = NodeAt(schematic, {31, 30});
    // A is high for the first 2 ms and B for 1 to 2 ms and 3 to 4 ms, so the pairs (A, B) are 10, 11, 00 and 01
    const std::array<double, 4> times = {0.5e-3, 1.5e-3, 2.5e-3, 3.5e-3};
    const std::array<bool, 4> and_expected = {false, true, false, false};
    const std::array<bool, 4> or_expected = {true, true, false, true};
    const std::array<bool, 4> xor_expected = {true, false, false, true};
    for (std::size_t row = 0; row < times.size(); ++row) {
        CheckLevel(transient, and_node, times[row], and_expected[row]);
        CheckLevel(transient, or_node, times[row], or_expected[row]);
        CheckLevel(transient, nand_node, times[row], !and_expected[row]);
        CheckLevel(transient, xor_node, times[row], xor_expected[row]);
    }
}

// ctest runs each test in a process of its own, where ngspice used to let only the first gate follow a DC sweep
TEST_CASE("Every gate follows a DC sweep of its input, with no transient run before", "[examples]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    GUI::Schematic schematic;
    OpenExample("logic_gates.imcsim", schematic);
    Core::DCSweepSettings settings;
    settings.Swept = {.Source = "Vin1", .Start = 0.0, .Stop = 5.0, .Step = 0.5};
    const Core::DCSweepRun run = Core::RunDCSweep(schematic.GetCircuit(), settings);
    REQUIRE(run.Result.has_value());
    const Core::DCSweep &sweep = *run.Result;
    const Core::DCSweepCurve &curve = sweep.Curves.front();
    const std::size_t or_node = NodeAt(schematic, {31, 14});
    const std::size_t xor_node = NodeAt(schematic, {31, 30});
    // B stays at the 0 V of its pulse, so OR and XOR follow A: low below 1.5 V and high from 3.5 V
    for (std::size_t index = 0; index < sweep.SweptValues.size(); ++index) {
        const double input = sweep.SweptValues[index];
        INFO(std::format("Vin1 = {} V", input));
        if (input <= 1.5) {
            CHECK(curve.NodeVoltages[or_node][index] < 0.1);
            CHECK(curve.NodeVoltages[xor_node][index] < 0.1);
        } else if (input >= 3.5) {
            CHECK(curve.NodeVoltages[or_node][index] > 4.0);
            CHECK(curve.NodeVoltages[xor_node][index] > 4.0);
        }
    }
}

TEST_CASE("The half adder adds two bits: XOR is the sum and AND the carry", "[examples]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    GUI::Schematic schematic;
    OpenExample("half_adder.imcsim", schematic);
    const Core::TransientRun run = RunExampleTransient(schematic);
    const Core::Transient &transient = *run.Result;
    const std::size_t sum = NodeAt(schematic, {31, 6});
    const std::size_t carry = NodeAt(schematic, {31, 14});
    // 1 + 0 = 01, 1 + 1 = 10, 0 + 0 = 00, 0 + 1 = 01
    const std::array<double, 4> times = {0.5e-3, 1.5e-3, 2.5e-3, 3.5e-3};
    const std::array<bool, 4> sum_expected = {true, false, false, true};
    const std::array<bool, 4> carry_expected = {false, true, false, false};
    for (std::size_t row = 0; row < times.size(); ++row) {
        CheckLevel(transient, sum, times[row], sum_expected[row]);
        CheckLevel(transient, carry, times[row], carry_expected[row]);
    }
}

TEST_CASE("The ripple counter counts the edges of its clock in binary", "[examples]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    GUI::Schematic schematic;
    OpenExample("ripple_counter.imcsim", schematic);
    const Core::TransientRun run = RunExampleTransient(schematic);
    const Core::Transient &transient = *run.Result;
    const std::array<std::size_t, 3> bits = {NodeAt(schematic, {21, 9}),
                                             NodeAt(schematic, {35, 9}),
                                             NodeAt(schematic, {49, 9})};
    // The clock rises at 0.5 ms and every millisecond after, so after n edges the count is n modulo 8
    for (int edges = 0; edges <= 8; ++edges) {
        const double time = edges == 0 ? 0.2e-3 : (0.5e-3 + static_cast<double>(edges - 1) * 1e-3 + 0.3e-3);
        for (std::size_t bit = 0; bit < bits.size(); ++bit) {
            const bool expected = ((edges % 8) >> bit) % 2 == 1;
            INFO(std::format("count {} bit {}", edges, bit));
            CHECK(
                (expected ? VoltageAt(transient, bits[bit], time) > 4.0 : VoltageAt(transient, bits[bit], time) < 0.5));
        }
    }
}

TEST_CASE("The truth table example lists the table of each basic gate", "[examples]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    GUI::Schematic schematic;
    OpenExample("logic_truth_table.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    CHECK(settings.Selected == GUI::Analysis::TRUTH_TABLE);

    // The example is made only of digital parts, so it runs with no Ground part
    const Core::Circuit circuit = schematic.GetCircuit();
    REQUIRE_FALSE(circuit.HasGround());
    // The outputs of the six gates sit on the grid points the example measures, one gate every eight rows
    std::vector<int> outputs;
    for (int gate = 0; gate < 6; ++gate) {
        outputs.push_back(static_cast<int>(NodeAt(schematic, {31, 6 + 8 * gate})));
    }
    const Core::TruthTableRun run =
        Core::RunTruthTable(circuit, {.Inputs = Core::GetTruthTableInputs(circuit), .OutputNodes = outputs});
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    const Core::TruthTable &table = *run.Result;
    REQUIRE(table.Rows.size() == 4);
    REQUIRE(table.OutputNodes.size() == 6);
    // AND, OR, NAND, NOR, XOR and XNOR for 00, 01, 10 and 11 (the first input is the most significant bit)
    constexpr std::array<std::array<bool, 6>, 4> EXPECTED = {{{false, false, true, true, false, true},
                                                              {false, true, true, false, true, false},
                                                              {false, true, true, false, true, false},
                                                              {true, true, false, false, false, true}}};
    for (std::size_t row = 0; row < EXPECTED.size(); ++row) {
        REQUIRE(table.Rows[row].HasOperatingPoint());
        for (std::size_t gate = 0; gate < EXPECTED[row].size(); ++gate) {
            INFO(std::format("row {} gate {}", row, gate));
            const double voltage = table.Rows[row].OutputVoltages[gate];
            CHECK((EXPECTED[row][gate] ? voltage > 4.0 : voltage < 0.5));
        }
    }
}

TEST_CASE("The full adder example adds three bits in its truth table", "[examples]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    GUI::Schematic schematic;
    OpenExample("full_adder.imcsim", schematic);
    CHECK(schematic.GetSimulationSettings().Selected == GUI::Analysis::TRUTH_TABLE);

    const Core::Circuit circuit = schematic.GetCircuit();
    REQUIRE_FALSE(circuit.HasGround());
    // SUM and COUT are the outputs of the second XOR (row 14) and the OR (row 38)
    const int sum = static_cast<int>(NodeAt(schematic, {39, 14}));
    const int carry = static_cast<int>(NodeAt(schematic, {39, 38}));
    const Core::TruthTableRun run =
        Core::RunTruthTable(circuit, {.Inputs = Core::GetTruthTableInputs(circuit), .OutputNodes = {sum, carry}});
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    const Core::TruthTable &table = *run.Result;
    REQUIRE(table.InputNames.size() == 3);
    REQUIRE(table.Rows.size() == 8);
    for (std::size_t row = 0; row < table.Rows.size(); ++row) {
        INFO(std::format("row {}", row));
        // The three inputs count the rows from 000 to 111, so the number of high ones is what the two outputs add up
        const int total = static_cast<int>(std::ranges::count(table.Rows[row].InputsHigh, true));
        REQUIRE(table.Rows[row].HasOperatingPoint());
        CHECK(((table.Rows[row].OutputVoltages[0] > 4.0) == ((total & 1) != 0)));
        CHECK(((table.Rows[row].OutputVoltages[1] > 4.0) == (total >= 2)));
    }
}

TEST_CASE("The two RC blocks have their corners a decade apart, as their parameters set", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("rc_blocks.imcsim", schematic);
    const Core::ACSweepRun run = Core::RunACSweep(schematic.GetCircuit(), schematic.GetSimulationSettings().ACSweep);
    REQUIRE(run.Result.has_value());
    const Core::ACSweep &sweep = *run.Result;
    const auto corner_at = [&](const GUI::GridPoint point) {
        const std::size_t node = NodeAt(schematic, point);
        const auto statistics = GUI::ComputeBodeStatistics(sweep.Frequencies,
                                                           sweep.NodeMagnitudesDecibels[node],
                                                           sweep.NodePhasesDegrees[node],
                                                           sweep.Frequencies.front(),
                                                           sweep.Frequencies.back());
        REQUIRE(statistics);
        REQUIRE(statistics->UpperCutoff);
        return *statistics->UpperCutoff;
    };
    // X1 keeps the defaults, 1k and 100n; X2 sets R to 10k
    const double fast = 1.0 / (2.0 * std::numbers::pi * 1e3 * 100e-9);
    CHECK_THAT(corner_at({11, 0}), Catch::Matchers::WithinRel(fast, 2e-2));
    CHECK_THAT(corner_at({11, 6}), Catch::Matchers::WithinRel(fast / 10.0, 2e-2));
}

TEST_CASE("The precision rectifier passes the positive half of the sine without the diode drop", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("precision_rectifier.imcsim", schematic);
    const Core::TransientRun run =
        Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
    REQUIRE(run.Result.has_value());
    const Core::Transient &transient = *run.Result;
    const std::vector<double> &input = transient.NodeVoltages[NodeAt(schematic, {2, -1})];
    const std::vector<double> &output = transient.NodeVoltages[NodeAt(schematic, {20, 0})];
    const double highest = std::ranges::max(output);
    const double lowest = std::ranges::min(output);
    INFO(std::format("Output from {} V to {} V, input peaks at {} V", lowest, highest, std::ranges::max(input)));
    // A diode alone would lose a few hundred millivolts of the 1 V peak; inside the loop it loses almost none
    CHECK(highest > 0.98);
    CHECK(highest < 1.01);
    // The capacitance of the diode lets a few tens of millivolts of the edge through when the op-amp output drops to
    // its negative limit; without the loop the output would not reach the peak by about the diode drop instead
    CHECK(lowest > -0.05);
}

TEST_CASE("The GTO chopper switches its load on at the firing pulse and off at the turn-off pulse", "[examples][gto]") {
    GUI::Schematic schematic;
    OpenExample("gto_chopper.imcsim", schematic);
    Core::NodalysBackend nodalys;
    const Core::TransientRun run =
        nodalys.RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient, std::nullopt, {});
    REQUIRE(run.Result.has_value());
    const Core::Transient &transient = *run.Result;
    const std::vector<double> &load = transient.NodeVoltages[NodeAt(schematic, {17, 9})];
    const auto at = [&](const double time) {
        const auto point = std::ranges::lower_bound(transient.Times, time);
        REQUIRE(point != transient.Times.end());
        return load[static_cast<std::size_t>(point - transient.Times.begin())];
    };
    // In the second period the GTO is off before the firing pulse at 1.1 ms, on after it, and off again after the
    // turn-off pulse at 1.5 ms, with the 100 V supply still across it
    CHECK_THAT(at(1.05e-3), Catch::Matchers::WithinAbs(0.0, 1e-3));
    CHECK_THAT(at(1.3e-3), Catch::Matchers::WithinAbs(99.2, 0.5));
    CHECK_THAT(at(1.8e-3), Catch::Matchers::WithinAbs(0.0, 1e-3));
    // ngspice refuses the part, with the name of the engine that runs it
    const auto refusal =
        Core::FindUnsupported(Core::NgspiceBackend{}, schematic.GetCircuit(), Core::AnalysisKind::TRANSIENT);
    REQUIRE(refusal.has_value());
    CHECK(refusal->contains("Nodalys"));
}

TEST_CASE("The IGBT chopper switches its inductive load and leaves a tail at each turn-off", "[examples][igbt]") {
    GUI::Schematic schematic;
    OpenExample("igbt_chopper.imcsim", schematic);
    Core::NodalysBackend nodalys;
    const Core::TransientRun run =
        nodalys.RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient, std::nullopt, {});
    REQUIRE(run.Result.has_value());
    CAPTURE(run.Result->Warnings);
    CHECK(run.Result->Warnings.empty());
    const Core::Transient &transient = *run.Result;
    const std::vector<double> &collector = transient.NodeVoltages[NodeAt(schematic, {17, 19})];
    const auto collector_current = std::ranges::find(transient.Currents, "Q1.C", &Core::ComponentTrace::Name)->Values;
    const auto index_at = [&](const double time) {
        const auto point = std::ranges::lower_bound(transient.Times, time);
        REQUIRE(point != transient.Times.end());
        return static_cast<std::size_t>(point - transient.Times.begin());
    };
    // In the fifth period Q1 conducts until 450 us, near its on-state line, and blocks the supply plus the diode
    // drop after
    CHECK(collector[index_at(440e-6)] < 2.0);
    CHECK(collector[index_at(470e-6)] > 200.0);
    // Just after the gate has fallen the collector still carries its tail, which has died out 2 us later
    const double carried = collector_current[index_at(449e-6)];
    const double tail = collector_current[index_at(450.2e-6)];
    const double later = collector_current[index_at(452e-6)];
    INFO("carried " << carried << " A, tail " << tail << " A, later " << later << " A");
    CHECK(carried > 5.0);
    CHECK(tail > 0.02 * carried);
    CHECK(tail < 0.15 * carried);
    CHECK(std::abs(later) < 0.01 * carried);
    const auto refusal =
        Core::FindUnsupported(Core::NgspiceBackend{}, schematic.GetCircuit(), Core::AnalysisKind::TRANSIENT);
    REQUIRE(refusal.has_value());
    CHECK(refusal->contains("IGBT"));
}

TEST_CASE("The decoder example varies A0 and A1 only, and each row raises the output they select",
          "[examples][digital]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    GUI::Schematic schematic;
    OpenExample("decoder_logic_outputs.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    CHECK(settings.Selected == GUI::Analysis::TRUTH_TABLE);
    const Core::Circuit circuit = schematic.GetCircuit();
    REQUIRE_FALSE(circuit.HasGround());
    // V1 drives A0 and V2 drives A1; V3 holds EN high
    const std::vector<std::string> inputs =
        GUI::ResolveTruthTableInputs(settings.TruthTableInputs, Core::GetTruthTableInputs(circuit));
    REQUIRE(inputs == std::vector<std::string>{"V1", "V2"});
    // The logic outputs read Y0 to Y3 from these points
    std::vector<int> outputs;
    for (int output = 0; output < 4; ++output) {
        outputs.push_back(static_cast<int>(NodeAt(schematic, {17, 4 + 2 * output})));
    }
    const Core::TruthTableRun run = Core::RunTruthTable(circuit, {.Inputs = inputs, .OutputNodes = outputs});
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    REQUIRE(run.Result->Rows.size() == 4);
    for (std::size_t row = 0; row < run.Result->Rows.size(); ++row) {
        const Core::TruthTableRow &values = run.Result->Rows[row];
        REQUIRE(values.HasOperatingPoint());
        const std::size_t address = (values.InputsHigh[0] ? 1U : 0U) + (values.InputsHigh[1] ? 2U : 0U);
        for (std::size_t output = 0; output < outputs.size(); ++output) {
            INFO(std::format("row {} output {}", row, output));
            CHECK((values.OutputVoltages[output] > 4.0) == (output == address));
        }
    }
}

TEST_CASE("The decade counter counts 0 to 9 and over again, and its display shows the digit", "[examples][digital]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    GUI::Schematic schematic;
    OpenExample("decade_counter.imcsim", schematic);
    const Core::TransientRun run = RunExampleTransient(schematic);
    const Core::Transient &transient = *run.Result;
    // Q0 to Q3, at the points the example measures
    const std::array<std::size_t, 4> bits = {NodeAt(schematic, {15, -3}),
                                             NodeAt(schematic, {8, 13}),
                                             NodeAt(schematic, {15, 1}),
                                             NodeAt(schematic, {8, 11})};
    const auto display = std::ranges::find_if(schematic.GetElements(), [](const auto &element) {
        return element->GetComponent().GetType() == Core::ComponentType::SEVEN_SEGMENT;
    });
    REQUIRE(display != schematic.GetElements().end());
    // Segments a to g of each digit, as the decoder lights them
    constexpr std::array<std::string_view, 10> DIGITS =
        {"abcdef", "bc", "abdeg", "abcdg", "bcfg", "acdfg", "acdefg", "abc", "abcdefg", "abcdfg"};
    // The clock rises at 0.5 ms and every millisecond after; eleven edges go past nine and back to 0
    for (int edges = 1; edges <= 11; ++edges) {
        const double time = 0.5e-3 + static_cast<double>(edges - 1) * 1e-3 + 0.3e-3;
        const int count = edges % 10;
        INFO(std::format("{} edges", edges));
        for (std::size_t bit = 0; bit < bits.size(); ++bit) {
            const bool expected = ((count >> bit) & 1) != 0;
            CHECK(
                (expected ? VoltageAt(transient, bits[bit], time) > 4.0 : VoltageAt(transient, bits[bit], time) < 0.5));
        }
        const auto segments =
            GUI::ReadLogicDisplay(**display, schematic.GetConnectivity(), GUI::SampleTransient(transient, time));
        std::string lit;
        for (std::size_t segment = 0; segment < segments.size(); ++segment) {
            if (segments[segment] == GUI::LogicState::HIGH) {
                lit += Core::SEGMENT_NAMES[segment];
            }
        }
        CHECK(lit == DIGITS[static_cast<std::size_t>(count)]);
    }
}

TEST_CASE("The 8-bit counter of two nested 4-bit blocks carries into its high nibble", "[examples][digital]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    GUI::Schematic schematic;
    OpenExample("counter_8bit_blocks.imcsim", schematic);
    const Core::TransientRun run = RunExampleTransient(schematic);
    const Core::Transient &transient = *run.Result;
    // Q0 to Q7 on the right of the block, two units apart
    std::vector<std::size_t> bits;
    for (int bit = 0; bit < 8; ++bit) {
        bits.push_back(NodeAt(schematic, {15, 2 * bit - 7}));
    }
    // 15, 16 and 17 edges cross the carry from the low nibble to the high one, 39 is the last edge in 40 ms
    for (const int edges : {1, 2, 15, 16, 17, 39}) {
        const double time = 0.5e-3 + static_cast<double>(edges - 1) * 1e-3 + 0.3e-3;
        int count = 0;
        for (std::size_t bit = 0; bit < bits.size(); ++bit) {
            count |= VoltageAt(transient, bits[bit], time) > 4.0 ? 1 << bit : 0;
        }
        CHECK(count == edges);
    }
    CHECK(schematic.GetMeasurements().GetBuses().size() == 1);
    // The pins of the block reach flip-flops two levels down, so the plot draws them as logic lanes
    const std::vector<GUI::LogicNode> logic_nodes = GUI::FindLogicNodes(schematic.GetCircuit());
    for (const std::size_t bit : bits) {
        CHECK(std::ranges::contains(logic_nodes, static_cast<int>(bit), &GUI::LogicNode::Node));
    }
}

TEST_CASE("The fuse example blows the fast fuse first and the slow-blow one later, each cutting its branch",
          "[examples][fuse]") {
    GUI::Schematic schematic;
    OpenExample("fuse_fast_and_slow_blow.imcsim", schematic);

    const Core::TransientRun run =
        Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
    REQUIRE(run.Result.has_value());
    const Core::Transient &transient = *run.Result;
    const std::vector<std::optional<double>> blow_times =
        GUI::FindFuseBlowTimes(schematic.GetElements(), schematic.GetConnectivity(), transient);
    const auto blow_time_of = [&](const std::string_view name) -> std::optional<double> {
        for (std::size_t index = 0; index < schematic.GetElements().size(); ++index) {
            if (schematic.GetElements()[index]->GetComponent().GetName() == name) {
                return blow_times[index];
            }
        }
        return std::nullopt;
    };
    const std::optional<double> fast = blow_time_of("FU1");
    const std::optional<double> slow = blow_time_of("FU2");
    REQUIRE(fast.has_value());
    REQUIRE(slow.has_value());
    CHECK_THAT(*fast, Catch::Matchers::WithinRel(0.33, 0.1));
    CHECK_THAT(*slow, Catch::Matchers::WithinRel(2.1, 0.1));
    // Each branch loses its current in the same run, and it was carrying 5 V over 2.6 Ohm before
    const auto current = [&transient](const std::string &name) -> const std::vector<double> & {
        return std::ranges::find(transient.Currents, name, &Core::ComponentTrace::Name)->Values;
    };
    CHECK_THAT(current("FU1").front(), Catch::Matchers::WithinAbs(1.93, 0.01));
    CHECK_THAT(current("FU1").back(), Catch::Matchers::WithinAbs(0.0, 1e-6));
    CHECK_THAT(current("FU2").back(), Catch::Matchers::WithinAbs(0.0, 1e-6));
}

TEST_CASE("The S-parameter example is a T low-pass whose matrix is the closed form of its ABCD matrix",
          "[examples][s_parameters]") {
    GUI::Schematic schematic;
    OpenExample("s_parameters_lc_low_pass.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    CHECK(settings.Selected == GUI::Analysis::S_PARAMETERS);

    const Core::SParametersRun run = Core::RunSParameters(schematic.GetCircuit(), settings.SParameters);
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    CHECK(run.Result->Warnings.empty());
    REQUIRE(run.Result->GetPortCount() == 2);
    REQUIRE(run.Result->Frequencies.size() == 401);
    for (std::size_t index = 0; index < run.Result->Frequencies.size(); ++index) {
        // Series L, shunt C, series L, each as its ABCD matrix, between 50 ohm ports
        const double omega = 2.0 * std::numbers::pi * run.Result->Frequencies[index];
        const std::complex<double> series(0.0, omega * 8e-6);
        const std::complex<double> shunt(0.0, omega * 3.18e-9);
        const std::complex<double> a = 1.0 + series * shunt;
        const std::complex<double> b = 2.0 * series + series * series * shunt;
        const std::complex<double> denominator = a + b / 50.0 + shunt * 50.0 + a;
        const std::complex<double> reflection = (a + b / 50.0 - shunt * 50.0 - a) / denominator;
        const std::complex<double> transmission = 2.0 / denominator;
        CHECK_THAT(std::abs(run.Result->Get(index, 1, 1) - reflection), Catch::Matchers::WithinAbs(0.0, 1e-6));
        CHECK_THAT(std::abs(run.Result->Get(index, 2, 1) - transmission), Catch::Matchers::WithinAbs(0.0, 1e-6));
    }
    // The low frequencies pass and are nearly matched; the high ones are reflected
    CHECK(std::abs(run.Result->Get(0, 1, 1)) < 0.1);
    CHECK(std::abs(run.Result->Get(400, 1, 1)) > 0.9);
    CHECK(std::abs(run.Result->Get(0, 2, 1)) > 0.98);
    CHECK(std::abs(run.Result->Get(400, 2, 1)) < 0.01);
}

TEST_CASE("The series RLC example plots its impedance, resistive at resonance", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("series_rlc.imcsim", schematic);
    REQUIRE(schematic.GetMeasurements().GetMathChannels().size() == 1);
    const auto compiled = GUI::CompileExpression(schematic.GetMeasurements().GetMathChannels().front().Expression);
    REQUIRE(compiled.has_value());
    const auto program = GUI::ResolveNetNames(*compiled, [&schematic](const std::string_view net) {
        return schematic.GetConnectivity().FindNodeOfNet(net);
    });
    REQUIRE(program.has_value());
    const Core::ACSweepRun run = Core::RunACSweep(schematic.GetCircuit(), schematic.GetSimulationSettings().ACSweep);
    REQUIRE(run.Result.has_value());
    const auto impedance = GUI::EvaluateACExpression(*program, *run.Result);
    REQUIRE(impedance.has_value());
    CHECK(GUI::FormatUnit(impedance->Unit) == "Ohm");

    const std::vector<double> &frequencies = run.Result->Frequencies;
    const auto index_of = [&frequencies](const double frequency) {
        return static_cast<std::size_t>(std::ranges::lower_bound(frequencies, frequency) - frequencies.begin());
    };
    // At resonance L and C cancel and the source sees R1 alone, 100 Ohm or 40 dB, in phase
    const std::size_t resonance = index_of(5.03e3);
    CHECK_THAT(impedance->MagnitudesDecibels[resonance], Catch::Matchers::WithinAbs(40.0, 0.5));
    CHECK_THAT(impedance->PhasesDegrees[resonance], Catch::Matchers::WithinAbs(0.0, 15.0));
    // Below it the capacitor rules and the current leads, above it the inductor and the current lags
    CHECK(impedance->PhasesDegrees.front() < -80.0);
    CHECK(impedance->PhasesDegrees.back() > 80.0);
}

TEST_CASE("The behavioral source multiplies the carrier by the message, an amplitude modulation", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("behavioral_am_modulator.imcsim", schematic);
    const Core::TransientRun run =
        Core::RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient);
    REQUIRE(run.Result.has_value());
    const Core::Transient &transient = *run.Result;
    const std::vector<double> &carrier = transient.NodeVoltages[NodeAt(schematic, {4, 4})];
    const std::vector<double> &message = transient.NodeVoltages[NodeAt(schematic, {12, 4})];
    const std::vector<double> &output = transient.NodeVoltages[NodeAt(schematic, {32, 4})];
    // ngspice solves the expression to its tolerance, a few tenths of a millivolt
    for (std::size_t index = 0; index < output.size(); ++index) {
        CHECK_THAT(output[index], Catch::Matchers::WithinAbs(carrier[index] * (1.0 + 0.5 * message[index]), 1e-3));
    }
    // The envelope swings between half and one and a half times the carrier
    CHECK_THAT(PeakOf(output), Catch::Matchers::WithinAbs(1.5, 0.02));
}

TEST_CASE("The offset example shows the input offset of each op-amp times the gain", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("op_amp_input_offset.imcsim", schematic);
    CHECK(schematic.GetSimulationSettings().Selected == GUI::Analysis::OPERATING_POINT);
    const Core::OperatingPointRun run = Core::RunOperatingPoint(schematic.GetCircuit());
    REQUIRE(run.Result.has_value());
    const double lm358 = run.Result->NodeVoltages[NodeAt(schematic, {20, 8})];
    const double op07 = run.Result->NodeVoltages[NodeAt(schematic, {20, 22})];
    INFO(std::format("LM358 {} V, OP07 {} V", lm358, op07));
    // A gain of 101 on 3 mV and on 60 uV, plus what the bias currents add through 100k
    CHECK_THAT(std::abs(lm358), Catch::Matchers::WithinRel(0.303, 0.1));
    CHECK_THAT(std::abs(op07), Catch::Matchers::WithinAbs(6.06e-3, 3e-3));
}

TEST_CASE("The Monte Carlo bias example spreads the collector voltage around its nominal value", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("monte_carlo_bias_point.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    CHECK(settings.Selected == GUI::Analysis::OPERATING_POINT);
    REQUIRE(settings.MonteCarlo.Enabled);
    const Core::Circuit circuit = schematic.GetCircuit();
    CHECK(Core::FindVariedParts(circuit).size() == 4);
    CHECK_FALSE(Core::CheckMonteCarlo(circuit, settings.MonteCarlo));

    const std::size_t collector = NodeAt(schematic, {15, 12});
    const std::size_t emitter = NodeAt(schematic, {15, 20});
    std::vector<double> collectors;
    constexpr int CHECKED_RUNS = 40;
    for (int run_number = 0; run_number <= CHECKED_RUNS; ++run_number) {
        const Core::MonteCarloCircuit drawn = Core::BuildMonteCarloCircuit(circuit, settings.MonteCarlo, run_number);
        const Core::OperatingPointRun run = Core::RunOperatingPoint(drawn.Simulated);
        REQUIRE(run.Result.has_value());
        collectors.push_back(run.Result->NodeVoltages[collector]);
        // Every run keeps Q1 out of saturation
        CHECK(run.Result->NodeVoltages[collector] > run.Result->NodeVoltages[emitter] + 1.0);
    }
    const double nominal = collectors.front();
    const auto [lowest, highest] = std::ranges::minmax(collectors);
    INFO(std::format("Collector {} V nominal, {} to {} V", nominal, lowest, highest));
    CHECK(lowest < nominal - 0.2);
    CHECK(highest > nominal + 0.2);
}

TEST_CASE("The noise example opens on its noise analysis and totals the kT/C noise of the capacitor", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("noise_analysis_rc_low_pass.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    REQUIRE(settings.Selected == GUI::Analysis::NOISE);
    REQUIRE(settings.NoiseOutput.has_value());

    const Core::NoiseRun run = Core::RunNoise(schematic.GetCircuit(),
                                              {.OutputNode = static_cast<int>(NodeAt(schematic, *settings.NoiseOutput)),
                                               .InputSource = settings.NoiseSource,
                                               .StartFrequency = settings.NoiseRange.StartFrequency,
                                               .StopFrequency = settings.NoiseRange.StopFrequency,
                                               .PointsPerDecade = settings.NoiseRange.PointsPerDecade});
    REQUIRE(run.Result.has_value());
    const Core::Noise &noise = *run.Result;
    // R1 is the only source of noise, and the noise it puts on C1 integrates to sqrt(kT/C), whatever its value:
    // for 10 nF at 27 degrees Celsius is 0.64 uV
    constexpr double BOLTZMANN = 1.380649e-23;
    constexpr double TEMPERATURE_KELVIN = 300.15;
    const double expected_total = std::sqrt(BOLTZMANN * TEMPERATURE_KELVIN / 10e-9);
    INFO(noise.OutputTotal);
    CHECK_THAT(noise.OutputTotal, Catch::Matchers::WithinRel(expected_total, 0.05));
    // Flat at the 4kTR density of 10k, 12.9 nV/sqrt(Hz), far below the 1.6 kHz corner
    CHECK_THAT(noise.OutputDensities.front(),
               Catch::Matchers::WithinRel(std::sqrt(4.0 * BOLTZMANN * 300.15 * 10e3), 0.02));
    REQUIRE(noise.Contributions.size() == 1);
    CHECK(noise.Contributions.front().Name == "R1");
}

TEST_CASE("The transfer function example reads a gain of 0.5 and impedances of 20 kOhm and 5 kOhm", "[examples]") {
    GUI::Schematic schematic;
    OpenExample("transfer_function_attenuator.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    REQUIRE(settings.Selected == GUI::Analysis::TRANSFER_FUNCTION);
    REQUIRE(settings.TransferFunctionOutput.has_value());

    const Core::TransferFunctionRun run =
        Core::RunTransferFunction(schematic.GetCircuit(),
                                  {.OutputNode = static_cast<int>(NodeAt(schematic, *settings.TransferFunctionOutput)),
                                   .InputSource = settings.TransferFunctionSource});
    REQUIRE(run.Result.has_value());
    // R2 and R3 in parallel make 10k, so R1 and they halve the input; the source sees 10k + 10k and the output node
    // looks back into R1, R2 and R3 in parallel
    CHECK_THAT(run.Result->Gain, Catch::Matchers::WithinRel(0.5, 1e-3));
    CHECK_THAT(run.Result->InputImpedance, Catch::Matchers::WithinRel(20e3, 1e-3));
    CHECK_THAT(run.Result->OutputImpedance, Catch::Matchers::WithinRel(5e3, 1e-3));
}

TEST_CASE("The harmonic balance example finds a rectified DC level with harmonics of the line frequency",
          "[examples]") {
    GUI::Schematic schematic;
    OpenExample("harmonic_balance_rectifier.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    REQUIRE(settings.Selected == GUI::Analysis::HARMONIC_BALANCE);

    const TestSupport::NodalysInUse nodalys;
    const Core::HarmonicBalanceRun run = Core::RunHarmonicBalance(schematic.GetCircuit(), settings.HarmonicBalance);
    REQUIRE(run.Result.has_value());
    const Core::HarmonicBalance &balance = *run.Result;
    CHECK_THAT(balance.FundamentalFrequency, Catch::Matchers::WithinRel(1e3, 1e-9));
    CHECK(balance.Frequencies.size() == static_cast<std::size_t>(settings.HarmonicBalance.Harmonics) + 1);
    const std::size_t output = NodeAt(schematic, {11, 4});
    const std::vector<std::complex<double>> &phasors = balance.NodePhasors[output];
    // The 5 V peak sine leaves a DC level well under it, as the 1 ms time constant lets the capacitor droop a lot, and
    // that ripple puts its energy in the harmonics, falling with their order
    INFO(std::abs(phasors[0]));
    CHECK(phasors[0].real() > 2.5);
    CHECK(phasors[0].real() < 4.0);
    CHECK(std::abs(phasors[1]) > 0.1);
    CHECK(std::abs(phasors[1]) > std::abs(phasors[3]));
    CHECK(balance.Warnings.empty());
}

TEST_CASE("The power sweep example compresses by 1 dB and reports its efficiency", "[examples][power_sweep]") {
    GUI::Schematic schematic;
    OpenExample("hb_power_sweep_amplifier.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    REQUIRE(settings.Selected == GUI::Analysis::HARMONIC_BALANCE);
    REQUIRE(settings.HarmonicBalance.PowerSweep.IsEnabled);

    const TestSupport::NodalysInUse nodalys;
    const Core::PowerSweepRun run =
        Core::RunHarmonicBalancePowerSweep(schematic.GetCircuit(), settings.HarmonicBalance);
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    const Core::PowerSweep &sweep = *run.Result;
    CHECK(sweep.IsComplete);
    CHECK(sweep.Warnings.empty());
    REQUIRE(sweep.Points.size() == 41);
    // Small signal, the 12 Ohm emitter resistor sets the gain: 50 Ohm / (12 + 0.7) Ohm of the collector load over the
    // emitter, about 4, times 2 x 0.75 from the 158 Ohm input against the 50 Ohm source, is S21 = 5.9, 15.4 dB; the
    // finite beta takes a little off. The stage inverts
    const Core::PowerSweepPoint &small_signal = sweep.Points.front();
    CHECK_THAT(small_signal.GainDecibels, Catch::Matchers::WithinAbs(15.28, 0.05));
    CHECK(std::abs(small_signal.PhaseDegrees) > 170.0);
    // The 3 V supply feeds about 40 mA through the choke and 4 mA through the divider
    CHECK(small_signal.SupplyPowerWatts > 0.12);
    CHECK(small_signal.SupplyPowerWatts < 0.16);
    // The 40 mA swing into 50 Ohm is a peak of 2 V, 40 mW or 16 dBm, where the output saturates
    REQUIRE(sweep.OneDecibelCompression.has_value());
    CHECK_THAT(sweep.OneDecibelCompression->InputPowerDbm, Catch::Matchers::WithinAbs(2.1, 0.3));
    CHECK_THAT(sweep.OneDecibelCompression->OutputPowerDbm, Catch::Matchers::WithinAbs(16.4, 0.3));
    double peak_efficiency = 0.0;
    for (const Core::PowerSweepPoint &point : sweep.Points) {
        REQUIRE(point.PowerAddedEfficiencyPercent.has_value());
        peak_efficiency = std::max(peak_efficiency, *point.PowerAddedEfficiencyPercent);
    }
    // A class-A stage fed through a choke converts at most half of its DC power
    INFO(peak_efficiency);
    CHECK(peak_efficiency > 25.0);
    CHECK(peak_efficiency < 50.0);
}

TEST_CASE("The load-pull example finds the loads of the most output power and of the best efficiency",
          "[examples][load_pull]") {
    GUI::Schematic schematic;
    OpenExample("hb_load_pull_amplifier.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    REQUIRE(settings.Selected == GUI::Analysis::HARMONIC_BALANCE);
    REQUIRE(settings.HarmonicBalance.LoadPull.IsEnabled);
    REQUIRE_FALSE(settings.HarmonicBalance.PowerSweep.IsEnabled);

    const TestSupport::NodalysInUse nodalys;
    const Core::LoadPullRun run = Core::RunHarmonicBalanceLoadPull(schematic.GetCircuit(), settings.HarmonicBalance);
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    const Core::LoadPull &load_pull = *run.Result;
    CHECK(load_pull.IsComplete);
    CHECK(load_pull.Warnings.empty());
    // 15 loads across the diameter keep the 149 inside the disc, and every one converges from a neighbour
    REQUIRE(load_pull.Points.size() == 149);
    const auto best_power = std::ranges::max_element(load_pull.Points, {}, &Core::LoadPullPoint::OutputPowerDbm);
    const auto best_efficiency = std::ranges::max_element(load_pull.Points, {}, [](const Core::LoadPullPoint &point) {
        return point.PowerAddedEfficiencyPercent.value_or(0.0);
    });
    // The 40 mA swing into 50 Ohm gives about 16.8 dBm, as in the power sweep; a higher load lets the collector swing
    // further for the same current, so the efficiency peaks there, above what the 50 Ohm load gives
    CHECK_THAT(best_power->OutputPowerDbm, Catch::Matchers::WithinAbs(16.8, 0.3));
    CHECK_THAT(best_power->LoadImpedance.real(), Catch::Matchers::WithinAbs(50.0, 15.0));
    REQUIRE(best_efficiency->PowerAddedEfficiencyPercent.has_value());
    CHECK(*best_efficiency->PowerAddedEfficiencyPercent > 38.0);
    CHECK(*best_efficiency->PowerAddedEfficiencyPercent < 50.0);
    CHECK(best_efficiency->LoadImpedance.real() > 80.0);
}

TEST_CASE("The stability example is potentially unstable up to about 290 MHz, with K and MSG as worked by hand",
          "[examples][s_parameters]") {
    GUI::Schematic schematic;
    OpenExample("stability_common_emitter.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    CHECK(settings.Selected == GUI::Analysis::S_PARAMETERS);
    const Core::SParametersRun run = Core::RunSParameters(schematic.GetCircuit(), settings.SParameters);
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    REQUIRE(run.Result->GetPortCount() == 2);
    REQUIRE(run.Result->Frequencies.size() == 91);
    // 30 points per decade from 1 MHz: index 60 is 100 MHz
    REQUIRE_THAT(run.Result->Frequencies[60], Catch::Matchers::WithinRel(1e8, 1e-6));
    const std::complex<double> s11(0.13653, -0.802204);
    const std::complex<double> s12(0.0608979, 0.053971);
    const std::complex<double> s21(-2.00554, 2.38591);
    const std::complex<double> s22(0.790769, -0.251073);
    CHECK(std::abs(run.Result->Get(60, 1, 1) - s11) < 2e-3);
    CHECK(std::abs(run.Result->Get(60, 1, 2) - s12) < 2e-3);
    CHECK(std::abs(run.Result->Get(60, 2, 1) - s21) < 2e-3);
    CHECK(std::abs(run.Result->Get(60, 2, 2) - s22) < 2e-3);
    // By hand from that matrix: Delta = S11 S22 - S12 S21, K = (1 - |S11|^2 - |S22|^2 + |Delta|^2) / (2 |S12 S21|),
    // MSG = 10 log10 |S21 / S12|; the figures were worked out with an independent script
    const GUI::TwoPortSweep sweep = GUI::ComputeTwoPortSweep(*run.Result);
    const GUI::TwoPortMetrics &at_100_mhz = sweep.Metrics[60];
    CHECK_THAT(at_100_mhz.K, Catch::Matchers::WithinAbs(0.33962, 5e-3));
    CHECK_THAT(at_100_mhz.Mu, Catch::Matchers::WithinAbs(0.56267, 5e-3));
    CHECK(at_100_mhz.Gain == GUI::GainKind::MSG);
    REQUIRE(at_100_mhz.GainDecibels);
    CHECK_THAT(*at_100_mhz.GainDecibels, Catch::Matchers::WithinAbs(15.832, 0.05));
    // Unstable below 250 MHz, stable above 400 MHz
    const std::vector<GUI::UnstableRegion> regions = GUI::FindUnstableRegions(sweep);
    REQUIRE(regions.size() == 1);
    CHECK(regions.front().First == 0);
    CHECK(sweep.Frequencies[regions.front().Last] > 250e6);
    CHECK(sweep.Frequencies[regions.front().Last] < 400e6);
    CHECK(sweep.Frequencies[GUI::FindLowestMu(sweep).value()] > 30e6);
    CHECK(sweep.Frequencies[GUI::FindLowestMu(sweep).value()] < 40e6);
    CHECK_THAT(GUI::DescribeStability(sweep),
               Catch::Matchers::StartsWith("Potentially unstable up to 292.9MHz (K < 1)"));
    // Both circles cross the chart at the worst case, and leave it at 1 GHz
    const std::size_t worst = GUI::FindLowestMu(sweep).value();
    CHECK(GUI::DescribeCircles(GUI::ComputeStabilityCircles(GUI::ReadTwoPortMatrix(*run.Result, worst)),
                               sweep.Frequencies[worst])
              .empty());
    // At 464 MHz the source circle has left the chart, which is wholly stable there, and the note says so
    CHECK_THAT(GUI::DescribeCircles(GUI::ComputeStabilityCircles(GUI::ReadTwoPortMatrix(*run.Result, 80)),
                                    sweep.Frequencies[80]),
               Catch::Matchers::StartsWith("Source circle: the whole chart is stable at"));
}

TEST_CASE("The Sallen-Key sensitivity example ranks the four filter parts at the corner and obeys frequency scaling",
          "[examples]") {
    const TestSupport::NodalysInUse nodalys;
    GUI::Schematic schematic;
    OpenExample("ac_sensitivity_sallen_key.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    CHECK(settings.Selected == GUI::Analysis::SENSITIVITY);
    CHECK(settings.SensitivityType == GUI::SensitivityKind::AC);
    REQUIRE(settings.SensitivityOutput.has_value());
    const Core::ACSensitivitySettings run_settings{.OutputNode =
                                                       static_cast<int>(NodeAt(schematic, *settings.SensitivityOutput)),
                                                   .InputSource = settings.ACSensitivitySource,
                                                   .StartFrequency = settings.ACSensitivityRange.StartFrequency,
                                                   .StopFrequency = settings.ACSensitivityRange.StopFrequency,
                                                   .PointsPerDecade = settings.ACSensitivityRange.PointsPerDecade};

    const Core::ACSensitivityRun run = Core::RunACSensitivity(schematic.GetCircuit(), run_settings);

    if (!run.Result) {
        FAIL(run.Result.error());
    }
    const Core::ACSensitivity &sensitivity = *run.Result;
    CHECK(sensitivity.Warnings.empty());
    // The marker starts at the -3 dB point, near 1.1 kHz
    const std::size_t corner = GUI::FindCornerFrequencyIndex(sensitivity);
    CHECK_THAT(sensitivity.Frequencies[corner], Catch::Matchers::WithinRel(1.1e3, 0.05));
    // The four filter parts lead the table, and the supplies and the source, which a linear stage does not feel, are
    // last with no influence
    const std::vector<GUI::ACSensitivityRow> rows = GUI::MakeACSensitivityRows(sensitivity, corner);
    REQUIRE(rows.size() == 7);
    const std::set<std::string> leaders = {rows[0].PartName, rows[1].PartName, rows[2].PartName, rows[3].PartName};
    CHECK(leaders == std::set<std::string>{"R1", "R2", "C1", "C2"});
    CHECK(rows[0].PartName == "C2");
    CHECK(rows[4].Share == 0.0);

    // The response depends on the frequency through the products R C only, so scaling every resistor and capacitor by
    // a factor scales those products by its square, and the four changes of ln H for 1 % of each add up to twice
    // d(ln H)/d(ln f), which the neighbouring points of the sweep give
    std::complex<double> total;
    for (const Core::ACPartSensitivity &part : sensitivity.Parts) {
        if (part.Name == "R1" || part.Name == "R2" || part.Name == "C1" || part.Name == "C2") {
            const double decibels = part.MagnitudeDecibelsPerPercent[corner].value();
            const double degrees = part.PhaseDegreesPerPercent[corner].value();
            total += std::complex<double>(decibels / (20.0 / std::numbers::ln10), degrees / (180.0 / std::numbers::pi))
                   / 0.01;
        }
    }
    const std::complex<double> slope =
        (std::log(sensitivity.Output[corner + 1]) - std::log(sensitivity.Output[corner - 1]))
        / std::log(sensitivity.Frequencies[corner + 1] / sensitivity.Frequencies[corner - 1]);
    CHECK_THAT(total.real(), Catch::Matchers::WithinRel(2.0 * slope.real(), 0.02));
    CHECK_THAT(total.imag(), Catch::Matchers::WithinRel(2.0 * slope.imag(), 0.02));
}

TEST_CASE("The transmission line reflections example launches half the step and settles at 1.5 V after one round trip",
          "[examples]") {
    const TestSupport::NodalysInUse nodalys;
    GUI::Schematic schematic;
    OpenExample("transmission_line_reflections.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    REQUIRE(settings.Selected == GUI::Analysis::TRANSIENT);

    const Core::TransientRun run = Core::RunTransient(schematic.GetCircuit(), settings.Transient);
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    const Core::Transient &transient = *run.Result;
    CHECK(transient.Warnings.empty());

    const std::size_t input = NodeAt(schematic, {9, 4});
    const std::size_t output = NodeAt(schematic, {15, 4});
    const auto sample_at = [&](const std::size_t node, const double target_seconds) {
        const auto found = std::ranges::lower_bound(transient.Times, target_seconds);
        REQUIRE(found != transient.Times.end());
        const auto index = static_cast<std::size_t>(found - transient.Times.begin());
        return transient.NodeVoltages[node][index];
    };

    // Before Td = 2 ns: matched 50 Ohm source divider gives 1 V at the launch end while the load still reads 0 V
    CHECK_THAT(sample_at(input, 1.5e-9), Catch::Matchers::WithinAbs(1.0, 0.02));
    CHECK_THAT(sample_at(output, 1.5e-9), Catch::Matchers::WithinAbs(0.0, 0.02));

    // Between Td and 2 Td: the wave arrives at RL = 150 Ohm (Gamma_L = +0.5 -> 1.5 V), input stays at 1.0 V
    CHECK_THAT(sample_at(output, 3.5e-9), Catch::Matchers::WithinAbs(1.5, 0.02));
    CHECK_THAT(sample_at(input, 3.5e-9), Catch::Matchers::WithinAbs(1.0, 0.02));

    // After 2 Td = 4 ns: the +0.5 V reflection reaches the matched source and both ends settle at 1.5 V
    CHECK_THAT(sample_at(input, 6.0e-9), Catch::Matchers::WithinAbs(1.5, 0.02));
    CHECK_THAT(sample_at(output, 6.0e-9), Catch::Matchers::WithinAbs(1.5, 0.02));
}

TEST_CASE("The quarter-wave transformer example matches the 200 Ohm load to 50 Ohm at 250 MHz",
          "[examples][s_parameters]") {
    const TestSupport::NodalysInUse nodalys;
    GUI::Schematic schematic;
    OpenExample("transmission_line_quarter_wave.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    REQUIRE(settings.Selected == GUI::Analysis::S_PARAMETERS);

    const Core::SParametersRun run = Core::RunSParameters(schematic.GetCircuit(), settings.SParameters);
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    const Core::SParameters &spar = *run.Result;
    CHECK(spar.Warnings.empty());
    REQUIRE(spar.GetPortCount() == 1);
    REQUIRE(spar.Frequencies.size() == 100);

    // 10 MHz to 1 GHz in 100 steps puts 10 MHz per step: 250 MHz at index 24, 500 MHz at 49, 750 MHz at 74
    REQUIRE_THAT(spar.Frequencies[24], Catch::Matchers::WithinRel(250e6, 1e-6));
    CHECK(std::abs(spar.Get(24, 1, 1)) < 1e-6);

    REQUIRE_THAT(spar.Frequencies[49], Catch::Matchers::WithinRel(500e6, 1e-6));
    CHECK_THAT(std::abs(spar.Get(49, 1, 1)), Catch::Matchers::WithinAbs(0.6, 1e-4));

    REQUIRE_THAT(spar.Frequencies[74], Catch::Matchers::WithinRel(750e6, 1e-6));
    CHECK(std::abs(spar.Get(74, 1, 1)) < 1e-6);
}

TEST_CASE("The measured filter example reads its Touchstone block back at the points of the file",
          "[examples][s_parameters][touchstone_block]") {
    const TestSupport::NodalysInUse nodalys;
    GUI::Schematic schematic;
    OpenExample("touchstone_measured_low_pass.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    REQUIRE(settings.Selected == GUI::Analysis::S_PARAMETERS);

    const Core::SParametersRun run = Core::RunSParameters(schematic.GetCircuit(), settings.SParameters);
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    const Core::SParameters &spar = *run.Result;
    REQUIRE(spar.GetPortCount() == 2);
    REQUIRE(spar.Frequencies.size() == 201);

    // 1 MHz is a point of the file, and the ports match its 50 Ohm, so the sweep gives the file back
    REQUIRE_THAT(spar.Frequencies[100], Catch::Matchers::WithinRel(1e6, 1e-9));
    CHECK_THAT(spar.Get(100, 2, 1).real(), Catch::Matchers::WithinAbs(-0.004273522, 1e-9));
    CHECK_THAT(spar.Get(100, 2, 1).imag(), Catch::Matchers::WithinAbs(-0.989057504, 1e-9));
    CHECK(std::abs(spar.Get(200, 2, 1)) < 0.003);
}

TEST_CASE("The Schottky diode mixer example converts the 1 MHz LO and 1.1 MHz RF down to a 100 kHz IF",
          "[examples][hb]") {
    const TestSupport::NodalysInUse nodalys;
    GUI::Schematic schematic;
    OpenExample("hb_diode_mixer.imcsim", schematic);
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();
    REQUIRE(settings.Selected == GUI::Analysis::HARMONIC_BALANCE);
    REQUIRE(settings.HarmonicBalance.SecondTone.IsEnabled);
    CHECK(settings.HarmonicBalance.SecondTone.Truncation == Core::MixingTruncation::BOX);

    const Core::HarmonicBalanceRun run = Core::RunHarmonicBalance(schematic.GetCircuit(), settings.HarmonicBalance);
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    const Core::HarmonicBalance &hb = *run.Result;
    CHECK(hb.Warnings.empty());
    REQUIRE(hb.SecondToneFrequency.has_value());
    CHECK_THAT(*hb.SecondToneFrequency, Catch::Matchers::WithinRel(1.1e6, 1e-9));
    // Box (9, 3) keeps 2*9*3 + 9 + 3 = 66 positive products plus DC = 67 bins
    REQUIRE(hb.Products.size() == 67);

    const std::size_t mix_node = NodeAt(schematic, {12, 8});
    const std::size_t if_node = NodeAt(schematic, {20, 8});
    const auto bin_of = [&hb](const Core::MixingProduct product) {
        const auto found = std::ranges::find(hb.Products, product);
        REQUIRE(found != hb.Products.end());
        return static_cast<std::size_t>(found - hb.Products.begin());
    };
    const std::size_t if_bin = bin_of({-1, 1});
    const std::size_t lo_bin = bin_of({1, 0});
    const std::size_t sum_bin = bin_of({1, 1});

    CHECK_THAT(hb.Frequencies[if_bin], Catch::Matchers::WithinRel(100e3, 1e-9));
    const double if_out = std::abs(hb.NodePhasors[if_node][if_bin]);
    const double lo_mix = std::abs(hb.NodePhasors[mix_node][lo_bin]);
    const double lo_out = std::abs(hb.NodePhasors[if_node][lo_bin]);
    const double sum_out = std::abs(hb.NodePhasors[if_node][sum_bin]);

    // The 100 kHz IF product is well above 15 mV, while the 159 kHz RC load cuts the 1 MHz LO and 2.1 MHz sum
    INFO(std::format("IF = {} V, LO(mix) = {} V, LO(out) = {} V, sum(out) = {} V", if_out, lo_mix, lo_out, sum_out));
    CHECK(if_out > 0.015);
    CHECK(lo_out < 0.35 * lo_mix);
    CHECK(sum_out < 0.25 * if_out);

    const std::size_t rf_node = NodeAt(schematic, {4, 12});
    const auto conv_gain = Core::ComputeMixerConversionGain(hb.NodePhasors[rf_node],
                                                            hb.NodePhasors[if_node],
                                                            hb.Frequencies,
                                                            hb.Products,
                                                            1,
                                                            Core::ConversionSideband::DIFFERENCE);
    REQUIRE(conv_gain.has_value());
    CHECK_THAT(conv_gain->OutputFrequencyHertz, Catch::Matchers::WithinRel(100e3, 1e-9));
    // Passive diode mixer experiences conversion loss (negative gain in dB), well within 20 dB of 0 dB
    CHECK(conv_gain->VoltageGainDecibels < 0.0);
    CHECK(conv_gain->VoltageGainDecibels > -20.0);
}

TEST_CASE("The tube guitar amplifier example biases both stages and amplifies onto the 8 Ohm load on Nodalys",
          "[examples]") {
    const TestSupport::NodalysInUse nodalys;
    GUI::Schematic schematic;
    OpenExample("tube_guitar_amplifier.imcsim", schematic);

    constexpr double LOAD_OHMS = 8.0;
    constexpr double SETTLED_FROM_SECONDS = 10e-3;
    const Core::Circuit &circuit = schematic.GetCircuit();
    const auto output_node = circuit.FindNodeOfNet("OUT");
    REQUIRE(output_node);
    const auto load = std::ranges::find_if(circuit.GetEntries(), [](const Core::CircuitEntry &entry) {
        return entry.Part->GetName() == "R8";
    });
    REQUIRE(load != circuit.GetEntries().end());
    const std::vector<int> load_nodes{*output_node, 0};
    CHECK(load->Nodes == load_nodes);
    CHECK(load->Part->GetValue() == LOAD_OHMS);

    const Core::OperatingPointRun op = Core::RunOperatingPoint(circuit);
    REQUIRE(op.Result.has_value());

    const auto find_current = [&op](const std::string_view name) {
        const auto it = std::ranges::find(op.Result->Currents, name, &Core::ComponentCurrent::Name);
        REQUIRE(it != op.Result->Currents.end());
        return it->Current;
    };
    const double vt1_ip = find_current("VT1.P");
    const double vt2_ip = find_current("VT2.P");
    INFO(std::format("VT1.P = {} mA, VT2.P = {} mA", vt1_ip * 1e3, vt2_ip * 1e3));
    CHECK(vt1_ip > 0.5e-3);
    CHECK(vt1_ip < 2.5e-3);
    CHECK(vt2_ip > 20e-3);
    CHECK(vt2_ip < 60e-3);
    CHECK_THAT(find_current("VT2.G2"), Catch::Matchers::WithinAbs(5.4e-3, 0.6e-3));
    CHECK_THAT(find_current("R8"), Catch::Matchers::WithinAbs(0.0, 1e-6));

    const Core::TransientRun tran = Core::RunTransient(circuit, schematic.GetSimulationSettings().Transient);
    REQUIRE(tran.Result.has_value());
    REQUIRE(tran.Result->IsComplete);

    const std::size_t in_node = NodeAt(schematic, {5, 13});
    const std::size_t pre_node = NodeAt(schematic, {17, 11});
    const std::size_t out_node = NodeAt(schematic, {46, 8});
    const auto swing = [](const std::vector<double> &wave) {
        const auto [lo, hi] = std::ranges::minmax_element(wave);
        return *hi - *lo;
    };
    const double in_pp = swing(tran.Result->NodeVoltages[in_node]);
    const double pre_pp = swing(tran.Result->NodeVoltages[pre_node]);
    CHECK(out_node == static_cast<std::size_t>(*output_node));
    const std::vector<double> &output = tran.Result->NodeVoltages[out_node];
    REQUIRE_FALSE(output.empty());
    CHECK_THAT(output.front(), Catch::Matchers::WithinAbs(0.0, 1e-3));
    const double out_pp = swing(output);
    INFO(std::format("in_pp = {} V, pre_pp = {} V, out_pp = {} V", in_pp, pre_pp, out_pp));
    CHECK(pre_pp > 20.0 * in_pp);
    CHECK(out_pp > 2.0 * in_pp);

    const auto settled =
        GUI::ComputeTraceStatistics(tran.Result->Times, output, SETTLED_FROM_SECONDS, tran.Result->Times.back());
    REQUIRE(settled);
    const double power_watts = settled->RMS * settled->RMS / LOAD_OHMS;
    // The modeled load line at the shipped drive gives about 5 V RMS, with under one percent step sensitivity
    CHECK_THAT(power_watts, Catch::Matchers::WithinRel(3.2, 0.08));
}
