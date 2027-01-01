/**
 * @file    guitar_pedal_example_tests.cpp
 * @brief   Verifies the guitar distortion pedal example across Nodalys and ngspice.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/nodalys_backend.h"
#include "circuit/circuit.h"
#include "circuit/components/changeover_switch.h"
#include "circuit/components/component.h"
#include "circuit/components/net_label.h"
#include "circuit/components/op_amp.h"
#include "nodalys_in_use.h"
#include "schematic/examples.h"
#include "schematic/schematic.h"
#include "simulation/simulation_results.h"
#include "simulation/simulator.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::string_view EXAMPLE_FILE = "guitar_distortion_pedal.imcsim";
constexpr double EXPECTED_VREF_VOLTS = 4.5;
constexpr double BIAS_TOLERANCE_VOLTS = 0.25;
constexpr double HIGH_FREQUENCY_TEST_HZ = 10000.0;
constexpr double MIDBAND_TEST_HZ = 440.0;
constexpr double STEADY_STATE_START_SECONDS = 0.005;

/**
 * @struct  PedalNodes
 * @brief   Node indices of the named probes in the guitar distortion pedal schematic.
 */
struct PedalNodes {
    std::size_t Input = 0;  ///< Guitar input net IN.
    std::size_t Vref = 0;   ///< Mid-rail 4.5 V bias reference VREF.
    std::size_t Clip = 0;   ///< Op-amp output net CLIP.
    std::size_t Output = 0; ///< Pedal output net OUT.
};

/**
 * @struct  WaveformBounds
 * @brief   Steady-state peak, minimum, and peak-to-peak swing of a transient trace.
 */
struct WaveformBounds {
    double Min = 0.0;        ///< Lowest sample in the steady-state window.
    double Max = 0.0;        ///< Highest sample in the steady-state window.
    double PeakToPeak = 0.0; ///< Total swing Max - Min.
};

void OpenPedalExample(GUI::Schematic &schematic) {
    const auto example = std::ranges::find(GUI::GetExamples(), EXAMPLE_FILE, &GUI::Example::FileName);
    REQUIRE(example != GUI::GetExamples().end());
    CHECK(std::string_view(example->Group) == "Audio");
    auto loaded = GUI::LoadExample(*example);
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
    CHECK(schematic.SaveMeasurements() == loaded->Measurements);
}

std::size_t FindNetNode(GUI::Schematic &schematic, const std::string_view net_name) {
    for (const auto &element : schematic.GetElements()) {
        if (element->GetComponent().GetType() != Core::ComponentType::NET_LABEL) {
            continue;
        }
        if (static_cast<const Core::NetLabel &>(element->GetComponent()).GetNet() == net_name) {
            const std::optional<int> node = schematic.GetConnectivity().GetNode(element->GetTerminals().front());
            REQUIRE(node);
            return static_cast<std::size_t>(*node);
        }
    }
    FAIL(std::string("Missing net label: ") + std::string(net_name));
    return 0;
}

PedalNodes GetPedalNodes(GUI::Schematic &schematic) {
    return {
        .Input = FindNetNode(schematic, "IN"),
        .Vref = FindNetNode(schematic, "VREF"),
        .Clip = FindNetNode(schematic, "CLIP"),
        .Output = FindNetNode(schematic, "OUT"),
    };
}

Core::ChangeoverSwitch &FindSwitch(GUI::Schematic &schematic, const std::string_view name) {
    for (const auto &element : schematic.GetElements()) {
        if (element->GetComponent().GetName() == name) {
            REQUIRE(Core::IsChangeoverSwitch(element->GetComponent().GetType()));
            return static_cast<Core::ChangeoverSwitch &>(element->GetComponent());
        }
    }
    FAIL(std::string("Missing switch: ") + std::string(name));
    return static_cast<Core::ChangeoverSwitch &>(schematic.GetElements().front()->GetComponent());
}

double MagnitudeAtClosestFrequency(const Core::ACSweep &sweep, const std::size_t node, const double target_hz) {
    REQUIRE(node < sweep.NodeMagnitudesDecibels.size());
    const std::vector<double> &magnitudes = sweep.NodeMagnitudesDecibels[node];
    REQUIRE(magnitudes.size() == sweep.Frequencies.size());
    std::size_t best = 0;
    double best_distance = std::abs(sweep.Frequencies[0] - target_hz);
    for (std::size_t index = 1; index < sweep.Frequencies.size(); ++index) {
        const double distance = std::abs(sweep.Frequencies[index] - target_hz);
        if (distance < best_distance) {
            best_distance = distance;
            best = index;
        }
    }
    return magnitudes[best];
}

WaveformBounds MeasureSteadyBounds(const Core::Transient &transient, const std::size_t node) {
    REQUIRE(node < transient.NodeVoltages.size());
    const std::vector<double> &samples = transient.NodeVoltages[node];
    REQUIRE(samples.size() == transient.Times.size());
    bool has_sample = false;
    WaveformBounds bounds;
    for (std::size_t index = 0; index < samples.size(); ++index) {
        if (transient.Times[index] < STEADY_STATE_START_SECONDS) {
            continue;
        }
        const double value = samples[index];
        if (!has_sample) {
            bounds.Min = value;
            bounds.Max = value;
            has_sample = true;
        } else {
            bounds.Min = std::min(bounds.Min, value);
            bounds.Max = std::max(bounds.Max, value);
        }
    }
    REQUIRE(has_sample);
    bounds.PeakToPeak = bounds.Max - bounds.Min;
    return bounds;
}

double MeasureCurrentPeak(const Core::Transient &transient, const std::string_view name) {
    const auto trace = std::ranges::find(transient.Currents, name, &Core::ComponentTrace::Name);
    REQUIRE(trace != transient.Currents.end());
    double peak = 0.0;
    for (std::size_t index = 0; index < trace->Values.size(); ++index) {
        if (transient.Times[index] >= STEADY_STATE_START_SECONDS) {
            peak = std::max(peak, std::abs(trace->Values[index]));
        }
    }
    return peak;
}

void VerifyPedalBehaviorOnActiveBackend(const std::string_view backend_label) {
    INFO(backend_label);
    GUI::Schematic schematic;
    OpenPedalExample(schematic);
    const PedalNodes nodes = GetPedalNodes(schematic);
    const Core::Circuit &circuit = schematic.GetCircuit();
    const GUI::SimulationSettings &settings = schematic.GetSimulationSettings();

    // 1. Operating point: mid-rail bias and conducting JFET buffer
    const Core::OperatingPointRun op = Core::RunOperatingPoint(circuit);
    REQUIRE(op.Result.has_value());
    CHECK_THAT(op.Result->NodeVoltages[nodes.Vref], Catch::Matchers::WithinAbs(EXPECTED_VREF_VOLTS, 0.05));
    CHECK_THAT(op.Result->NodeVoltages[nodes.Clip],
               Catch::Matchers::WithinAbs(EXPECTED_VREF_VOLTS, BIAS_TOLERANCE_VOLTS));
    CHECK_THAT(op.Result->NodeVoltages[nodes.Output], Catch::Matchers::WithinAbs(0.0, 0.05));

    const auto jfet_drain = std::ranges::find(op.Result->Currents, "J1.D", &Core::ComponentCurrent::Name);
    REQUIRE(jfet_drain != op.Result->Currents.end());
    CHECK(jfet_drain->Current > 1e-4);

    // 2. AC sweep: mid-band boost and Tone pot high-frequency rolloff
    const Core::ACSweepRun ac_mid_tone = Core::RunACSweep(circuit, settings.ACSweep);
    REQUIRE(ac_mid_tone.Result.has_value());
    CHECK(MagnitudeAtClosestFrequency(*ac_mid_tone.Result, nodes.Output, MIDBAND_TEST_HZ) > 6.0);

    const Core::ParameterValue dark_tone{.Part = "RV2", .Value = 1.0};
    const Core::ParameterValue bright_tone{.Part = "RV2", .Value = 0.0};
    const Core::ACSweepRun ac_dark = Core::RunACSweep(circuit, settings.ACSweep, dark_tone);
    const Core::ACSweepRun ac_bright = Core::RunACSweep(circuit, settings.ACSweep, bright_tone);
    REQUIRE(ac_dark.Result.has_value());
    REQUIRE(ac_bright.Result.has_value());
    const double hf_dark = MagnitudeAtClosestFrequency(*ac_dark.Result, nodes.Output, HIGH_FREQUENCY_TEST_HZ);
    const double hf_bright = MagnitudeAtClosestFrequency(*ac_bright.Result, nodes.Output, HIGH_FREQUENCY_TEST_HZ);
    CHECK(hf_bright - hf_dark > 10.0);

    // 3. Transient clipping waveform (Throw A = 1N4148 silicon diodes)
    const Core::TransientRun tran_silicon = Core::RunTransient(circuit, settings.Transient);
    REQUIRE(tran_silicon.Result.has_value());
    const WaveformBounds silicon_clip = MeasureSteadyBounds(*tran_silicon.Result, nodes.Clip);
    CHECK(silicon_clip.Min > 0.5);
    CHECK(silicon_clip.Max < 8.5);
    CHECK(silicon_clip.PeakToPeak > 0.85);
    CHECK(silicon_clip.PeakToPeak < 2.0);

    // 4. SPDT switch to Throw B (Red LED clipping) gives higher headroom and lights up D3
    FindSwitch(schematic, "SW2").SetThrowB(true);
    const Core::TransientRun tran_led = Core::RunTransient(schematic.GetCircuit(), settings.Transient);
    REQUIRE(tran_led.Result.has_value());
    const WaveformBounds led_clip = MeasureSteadyBounds(*tran_led.Result, nodes.Clip);
    CHECK(led_clip.PeakToPeak > silicon_clip.PeakToPeak + 1.0);
    CHECK(MeasureCurrentPeak(*tran_led.Result, "D3") > 5e-5);

    // 5. Wiper stepping on Drive pot (RV1) increases gain on the higher-headroom LED branch
    const Core::ParameterValue low_drive{.Part = "RV1", .Value = 0.1};
    const Core::ParameterValue high_drive{.Part = "RV1", .Value = 0.9};
    const Core::TransientRun tran_low_drive = Core::RunTransient(schematic.GetCircuit(), settings.Transient, low_drive);
    const Core::TransientRun tran_high_drive =
        Core::RunTransient(schematic.GetCircuit(), settings.Transient, high_drive);
    REQUIRE(tran_low_drive.Result.has_value());
    REQUIRE(tran_high_drive.Result.has_value());
    CHECK(MeasureSteadyBounds(*tran_high_drive.Result, nodes.Output).PeakToPeak
          > MeasureSteadyBounds(*tran_low_drive.Result, nodes.Output).PeakToPeak + 0.3);

    // 6. Noise analysis runs cleanly with the configured Vin1 -> OUT settings
    const Core::NoiseSettings noise{
        .OutputNode = static_cast<int>(nodes.Output),
        .InputSource = settings.NoiseSource,
        .StartFrequency = settings.NoiseRange.StartFrequency,
        .StopFrequency = settings.NoiseRange.StopFrequency,
        .PointsPerDecade = settings.NoiseRange.PointsPerDecade,
    };
    const Core::NoiseRun noise_run = Core::RunNoise(schematic.GetCircuit(), noise);
    REQUIRE(noise_run.Result.has_value());
    CHECK(noise_run.Result->OutputTotal > 0.0);

    // 7. DPDT true-bypass switch (SW1 Throw B) routes IN straight to OUT at unity gain
    FindSwitch(schematic, "SW2").SetThrowB(false);
    FindSwitch(schematic, "SW1").SetThrowB(true);
    const Core::TransientRun tran_bypass = Core::RunTransient(schematic.GetCircuit(), settings.Transient);
    REQUIRE(tran_bypass.Result.has_value());
    const WaveformBounds bypass_in = MeasureSteadyBounds(*tran_bypass.Result, nodes.Input);
    const WaveformBounds bypass_out = MeasureSteadyBounds(*tran_bypass.Result, nodes.Output);
    CHECK_THAT(bypass_out.PeakToPeak, Catch::Matchers::WithinRel(bypass_in.PeakToPeak, 0.02));
}

} // namespace

TEST_CASE("Guitar distortion pedal example matches pedal behavior on both Nodalys and ngspice", "[examples]") {
    {
        TestSupport::NodalysInUse nodalys;
        VerifyPedalBehaviorOnActiveBackend("Nodalys");
    }
    VerifyPedalBehaviorOnActiveBackend("ngspice");
}

TEST_CASE("The packaged distortion pedal's Level control increases loaded gain from mute to full",
          "[examples][guitar_pedal]") {
    const TestSupport::NodalysInUse nodalys;
    GUI::Schematic schematic;
    OpenPedalExample(schematic);
    const PedalNodes nodes = GetPedalNodes(schematic);
    const Core::Circuit &circuit = schematic.GetCircuit();
    const auto measure_level = [&](const double position) {
        const Core::ParameterValue level{.Part = "RV3", .Value = position};
        const Core::ACSweepRun run = Core::RunACSweep(circuit, schematic.GetSimulationSettings().ACSweep, level);
        REQUIRE(run.Result);
        return MagnitudeAtClosestFrequency(*run.Result, nodes.Output, MIDBAND_TEST_HZ);
    };

    const double muted_decibels = measure_level(0.0);
    const double mid_decibels = measure_level(0.5);
    const double full_decibels = measure_level(1.0);
    // The grounded end mutes, while the log taper is below half voltage at half travel
    CHECK(muted_decibels < full_decibels - 80.0);
    CHECK_THAT(full_decibels - mid_decibels, Catch::Matchers::WithinAbs(20.5, 1.0));
}

TEST_CASE("Both backends agree on the operating point of the guitar distortion pedal with a TL072", "[examples]") {
    GUI::Schematic schematic;
    OpenPedalExample(schematic);
    const Core::OpAmpModel *tl072 = Core::FindOpAmpModel(Core::ComponentType::OP_AMP, "TL072");
    REQUIRE(tl072 != nullptr);
    for (const auto &element : schematic.GetElements()) {
        if (element->GetComponent().GetType() == Core::ComponentType::OP_AMP) {
            static_cast<Core::OpAmp &>(element->GetComponent()).SetModel(*tl072);
        }
    }
    const Core::Circuit &circuit = schematic.GetCircuit();
    Core::NgspiceBackend ngspice;
    Core::NodalysBackend nodalys;
    const Core::OperatingPointRun expected = ngspice.RunOperatingPoint(circuit, std::nullopt, false);
    const Core::OperatingPointRun actual = nodalys.RunOperatingPoint(circuit, std::nullopt, false);
    REQUIRE(expected.Result.has_value());
    REQUIRE(actual.Result.has_value());
    REQUIRE(actual.Result->NodeVoltages.size() == expected.Result->NodeVoltages.size());
    for (std::size_t node = 1; node < expected.Result->NodeVoltages.size(); ++node) {
        CAPTURE(node);
        CHECK_THAT(actual.Result->NodeVoltages[node],
                   Catch::Matchers::WithinAbs(expected.Result->NodeVoltages[node], 1e-3));
    }
}
