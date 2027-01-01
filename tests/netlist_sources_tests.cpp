/**
 * @file    netlist_sources_tests.cpp
 * @brief   Precision of sampled source waveforms exported to SPICE.
 */

#include "circuit/netlist_sources.h"

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/nodalys_backend.h"
#include "circuit/circuit.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/voltage_source.h"
#include "circuit/spice_library.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <numbers>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

TEST_CASE("Audio PWL netlists preserve every timestamp and sample at native WAV rates", "[netlist_sources]") {
    const int rate_hz = GENERATE(44'100, 48'000, 96'000, 192'000);
    CAPTURE(rate_hz);
    constexpr double TONE_HZ = 1731.0;
    constexpr double LATE_START = 30.0;
    const double period = 1.0 / rate_hz;
    Core::PWLParameters waveform{.Points = {}};
    waveform.Points.reserve(static_cast<std::size_t>(rate_hz) + 2);
    for (int frame = 0; frame < rate_hz; ++frame) {
        const double time = frame * period;
        waveform.Points.push_back({time, std::sin(2.0 * std::numbers::pi * TONE_HZ * time)});
    }
    waveform.Points.push_back({LATE_START, 0.123456789012345});
    waveform.Points.push_back({LATE_START + period, -0.123456789012345});

    Core::VoltageSource source;
    source.SetName("V1");
    source.SetSourceType(Core::Source::SourceType::PWL);
    source.SetPWL(waveform);
    const std::string line = Core::FormatSource(source, {1, 0});
    constexpr std::string_view PREFIX = "V1 1 0 DC 0 PWL(";
    REQUIRE(line.starts_with(PREFIX));
    REQUIRE(line.ends_with(")\n"));
    std::istringstream pairs(line.substr(PREFIX.size(), line.size() - PREFIX.size() - 2));
    std::string time;
    std::string value;
    double previous = -1.0;
    for (const auto &point : waveform.Points) {
        if (!(pairs >> time >> value)) {
            FAIL("Missing PWL point");
        }
        const std::optional<double> parsed_time = Core::ParseSpiceNumber(time);
        if (parsed_time != point.Time || Core::ParseSpiceNumber(value) != point.Value || parsed_time <= previous) {
            CAPTURE(point.Time, point.Value, time, value);
            FAIL("Rounded or non-increasing PWL point");
        }
        previous = *parsed_time;
    }
    CHECK_FALSE(pairs >> time);
}

TEST_CASE("ngspice and the direct backend follow a PWL ramp between closely spaced points", "[netlist_sources]") {
    constexpr double START = 1.23451e-3;
    constexpr double END = 1.23459e-3;
    constexpr double PEAK = 0.123456789012345;
    Core::VoltageSource source;
    source.SetName("V1");
    source.SetSourceType(Core::Source::SourceType::PWL);
    source.SetPWL({.Points = {{0.0, 0.0}, {START, 0.0}, {END, PEAK}}});
    Core::Resistor load;
    load.SetName("R1");
    Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(source, {1, 0});
    circuit.Add(load, {1, 0});
    circuit.Add(ground, {0});

    Core::NgspiceBackend ngspice;
    Core::NodalysBackend nodalys;
    const bool is_ngspice = GENERATE(true, false);
    Core::SimulationBackend &backend = is_ngspice ? static_cast<Core::SimulationBackend &>(ngspice) : nodalys;
    CAPTURE(backend.GetName());
    const Core::TransientSettings settings{.StopTime = 1.3e-3, .TimeStep = (END - START) / 2.0};
    const auto run = backend.RunTransient(circuit, settings, std::nullopt, {});
    REQUIRE(run.Result.has_value());
    const auto &trace = *run.Result;
    const auto &voltages = trace.NodeVoltages.at(1);
    REQUIRE(voltages.size() == trace.Times.size());
    bool has_ramp_sample = false;
    for (std::size_t i = 0; i < trace.Times.size(); ++i) {
        const double fraction = std::clamp((trace.Times[i] - START) / (END - START), 0.0, 1.0);
        has_ramp_sample |= fraction > 0.0 && fraction < 1.0;
        REQUIRE_THAT(voltages[i], Catch::Matchers::WithinAbs(PEAK * fraction, 1e-9));
    }
    CHECK(has_ramp_sample);
}
