/**
 * @file    timer_555_tests.cpp
 * @brief   Tests for the 555 timer analog macromodel ready block and astable example on Nodalys and ngspice.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/nodalys_backend.h"
#include "circuit/components/net_label.h"
#include "circuit/components/resistor.h"
#include "circuit/components/source.h"
#include "circuit/components/subcircuit.h"
#include "circuit/components/voltage_source.h"
#include "schematic/element_factory.h"
#include "schematic/examples.h"
#include "schematic/ready_blocks.h"
#include "schematic/schematic.h"
#include "simulation/simulation_backend.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cstddef>
#include <format>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

/// Supply voltage of the astable example.
constexpr double ASTABLE_VCC_VOLTS = 9.0;
/// Timing resistor RA (R1) of the astable example.
constexpr double ASTABLE_RA_OHMS = 10e3;
/// Timing resistor RB (R2) of the astable example.
constexpr double ASTABLE_RB_OHMS = 10e3;
/// Timing capacitor C1 of the astable example.
constexpr double ASTABLE_C_FARADS = 100e-9;
/// Textbook astable frequency approximation 1.44 / ((RA + 2 * RB) * C).
constexpr double TEXTBOOK_FREQUENCY_HERTZ = 1.44 / ((ASTABLE_RA_OHMS + 2.0 * ASTABLE_RB_OHMS) * ASTABLE_C_FARADS);
/// Textbook astable duty cycle (RA + RB) / (RA + 2 * RB).
constexpr double TEXTBOOK_DUTY_CYCLE = (ASTABLE_RA_OHMS + ASTABLE_RB_OHMS) / (ASTABLE_RA_OHMS + 2.0 * ASTABLE_RB_OHMS);
/// Mid-supply threshold for detecting output rising and falling edges.
constexpr double MID_THRESHOLD_VOLTS = ASTABLE_VCC_VOLTS * 0.5;

/**
 * @struct  WaveformMetrics
 * @brief   Oscillation frequency, duty cycle and swing measured from steady-state output edges.
 */
struct WaveformMetrics {
    double FrequencyHertz = 0.0;
    double DutyCycle = 0.0;
    double MinVolts = 0.0;
    double MaxVolts = 0.0;
    std::size_t RisingCount = 0;
};

const GUI::ReadyBlock &FindTimerBlock() {
    const std::vector<const GUI::ReadyBlock *> found = GUI::FindReadyBlocks("555");
    REQUIRE(found.size() == 1);
    return *found.front();
}

void OpenAstableExample(GUI::Schematic &schematic) {
    const auto example =
        std::ranges::find(GUI::GetExamples(), std::string_view("timer_555_astable.imcsim"), &GUI::Example::FileName);
    REQUIRE(example != GUI::GetExamples().end());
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

std::size_t NodeOfNet(GUI::Schematic &schematic, const std::string_view net_name) {
    const std::optional<int> node = schematic.GetCircuit().FindNodeOfNet(net_name);
    REQUIRE(node.has_value());
    return static_cast<std::size_t>(*node);
}

double InterpolateCrossing(const double t0, const double y0, const double t1, const double y1, const double level) {
    const double span = y1 - y0;
    if (span == 0.0) {
        return t0;
    }
    return t0 + (t1 - t0) * ((level - y0) / span);
}

WaveformMetrics MeasureSquareWave(const std::vector<double> &times,
                                  const std::vector<double> &voltages,
                                  const double threshold,
                                  const double skip_before_seconds) {
    WaveformMetrics metrics;
    metrics.MinVolts = voltages.front();
    metrics.MaxVolts = voltages.front();
    std::vector<double> rising;
    std::vector<double> falling;
    for (std::size_t i = 1; i < times.size(); ++i) {
        if (times[i] < skip_before_seconds) {
            continue;
        }
        metrics.MinVolts = std::min(metrics.MinVolts, voltages[i]);
        metrics.MaxVolts = std::max(metrics.MaxVolts, voltages[i]);
        if (voltages[i - 1] < threshold && voltages[i] >= threshold) {
            rising.push_back(InterpolateCrossing(times[i - 1], voltages[i - 1], times[i], voltages[i], threshold));
        } else if (voltages[i - 1] >= threshold && voltages[i] < threshold) {
            falling.push_back(InterpolateCrossing(times[i - 1], voltages[i - 1], times[i], voltages[i], threshold));
        }
    }
    metrics.RisingCount = rising.size();
    REQUIRE(rising.size() >= 3);
    double period_sum = 0.0;
    double high_sum = 0.0;
    std::size_t complete_cycles = 0;
    for (std::size_t i = 0; i + 1 < rising.size(); ++i) {
        const double start = rising[i];
        const double next = rising[i + 1];
        const auto fall =
            std::ranges::find_if(falling, [start, next](const double t) { return t > start && t < next; });
        if (fall == falling.end()) {
            continue;
        }
        period_sum += next - start;
        high_sum += *fall - start;
        ++complete_cycles;
    }
    REQUIRE(complete_cycles >= 2);
    const double mean_period = period_sum / static_cast<double>(complete_cycles);
    metrics.FrequencyHertz = 1.0 / mean_period;
    metrics.DutyCycle = (high_sum / static_cast<double>(complete_cycles)) / mean_period;
    return metrics;
}

double SampleAt(const std::vector<double> &times, const std::vector<double> &voltages, const double target_seconds) {
    const auto iter = std::ranges::lower_bound(times, target_seconds);
    if (iter == times.end()) {
        return voltages.back();
    }
    return voltages[static_cast<std::size_t>(iter - times.begin())];
}

void AttachNet(GUI::Schematic &schematic, const GUI::GridPoint point, const std::string &net) {
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::NET_LABEL, point, GUI::Rotation::R0));
    static_cast<Core::NetLabel &>(schematic.GetElements().back()->GetComponent()).SetNet(net);
}

void AddDcDrive(GUI::Schematic &schematic, const int x, const std::string &net, const double volts) {
    auto source = GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {x, 100}, GUI::Rotation::R0);
    auto &vsrc = static_cast<Core::VoltageSource &>(source->GetComponent());
    vsrc.SetSourceType(Core::Source::SourceType::DC);
    vsrc.SetValue(volts);
    const GUI::GridPoint pos = source->GetTerminals()[0];
    const GUI::GridPoint neg = source->GetTerminals()[1];
    schematic.AddElement(std::move(source));
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::GROUND, neg, GUI::Rotation::R0));
    AttachNet(schematic, pos, net);
}

void AddPwlDrive(GUI::Schematic &schematic, const int x, const std::string &net, const Core::PWLParameters &pwl) {
    auto source = GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {x, 100}, GUI::Rotation::R0);
    auto &vsrc = static_cast<Core::VoltageSource &>(source->GetComponent());
    vsrc.SetSourceType(Core::Source::SourceType::PWL);
    vsrc.SetPWL(pwl);
    const GUI::GridPoint pos = source->GetTerminals()[0];
    const GUI::GridPoint neg = source->GetTerminals()[1];
    schematic.AddElement(std::move(source));
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::GROUND, neg, GUI::Rotation::R0));
    AttachNet(schematic, pos, net);
}

void CheckAstableOnBackend(Core::SimulationBackend &backend, const std::string_view engine_name) {
    GUI::Schematic schematic;
    OpenAstableExample(schematic);
    const Core::TransientRun run =
        backend.RunTransient(schematic.GetCircuit(), schematic.GetSimulationSettings().Transient, std::nullopt, {});
    INFO(std::format("{} error: {}", engine_name, run.Result ? std::string{} : run.Result.error()));
    REQUIRE(run.Result.has_value());

    const std::size_t out_node = NodeOfNet(schematic, "OUT");
    const std::size_t vc_node = NodeOfNet(schematic, "VC");
    const Core::Transient &transient = *run.Result;
    // Skip the first cycle, which charges from 0 V instead of 1/3 VCC
    const WaveformMetrics metrics =
        MeasureSquareWave(transient.Times, transient.NodeVoltages[out_node], MID_THRESHOLD_VOLTS, 2.0e-3);

    CAPTURE(engine_name, metrics.FrequencyHertz, metrics.DutyCycle, metrics.MinVolts, metrics.MaxVolts);
    CHECK(metrics.MinVolts < 0.2);
    CHECK(metrics.MaxVolts > ASTABLE_VCC_VOLTS - 0.3);
    CHECK_THAT(metrics.FrequencyHertz, Catch::Matchers::WithinRel(TEXTBOOK_FREQUENCY_HERTZ, 0.05));
    CHECK_THAT(metrics.DutyCycle, Catch::Matchers::WithinRel(TEXTBOOK_DUTY_CYCLE, 0.05));

    // In steady state, the timing capacitor stays bounded between 1/3 VCC (3 V) and 2/3 VCC (6 V)
    double vc_min = ASTABLE_VCC_VOLTS;
    double vc_max = 0.0;
    for (std::size_t i = 0; i < transient.Times.size(); ++i) {
        if (transient.Times[i] < 2.0e-3) {
            continue;
        }
        vc_min = std::min(vc_min, transient.NodeVoltages[vc_node][i]);
        vc_max = std::max(vc_max, transient.NodeVoltages[vc_node][i]);
    }
    CAPTURE(vc_min, vc_max);
    CHECK_THAT(vc_min, Catch::Matchers::WithinAbs(ASTABLE_VCC_VOLTS / 3.0, 0.25));
    CHECK_THAT(vc_max, Catch::Matchers::WithinAbs(2.0 * ASTABLE_VCC_VOLTS / 3.0, 0.25));
}

void CheckResetOverrideOnBackend(Core::SimulationBackend &backend, const std::string_view engine_name) {
    GUI::Schematic schematic;
    auto group = GUI::MakeReadyBlock(FindTimerBlock());
    REQUIRE(group);
    REQUIRE(group->Elements.size() == 1);
    schematic.MergeSubcircuits(std::move(group->Subcircuits), group->Elements);
    schematic.AddElement(std::move(group->Elements.front()));

    const GUI::UIElement &block = *schematic.GetElements().back();
    const auto &instance = static_cast<const Core::SubcircuitInstance &>(block.GetComponent());
    const std::vector<GUI::GridPoint> terminals = block.GetTerminals();
    std::map<std::string, GUI::GridPoint> pins;
    for (std::size_t i = 0; i < terminals.size(); ++i) {
        pins[instance.GetPins()[i]] = terminals[i];
    }

    AttachNet(schematic, pins.at("VCC"), "V_SUP");
    AttachNet(schematic, pins.at("GND"), "0");
    AttachNet(schematic, pins.at("TRIG"), "TRIG_IN");
    AttachNet(schematic, pins.at("THRES"), "THRES_IN");
    AttachNet(schematic, pins.at("RESET"), "RST_IN");
    AttachNet(schematic, pins.at("OUT"), "OUT_NET");
    AttachNet(schematic, pins.at("DISCH"), "DISCH_NET");

    AddDcDrive(schematic, 0, "V_SUP", 5.0);
    // Hold TRIG low so the comparator continuously tries to set the latch; active-low RESET must still override it
    AddDcDrive(schematic, 10, "TRIG_IN", 0.5);
    AddDcDrive(schematic, 20, "THRES_IN", 0.5);
    AddPwlDrive(schematic,
                30,
                "RST_IN",
                {.Points = {{0.0, 5.0}, {10e-6, 5.0}, {11e-6, 0.0}, {30e-6, 0.0}, {31e-6, 5.0}, {50e-6, 5.0}}});

    // Pull-up on DISCH to observe open-drain state
    auto r_disch = GUI::CreateElement(Core::ComponentType::RESISTOR, {40, 100}, GUI::Rotation::R0);
    r_disch->GetComponent().SetValue(1e3);
    const std::vector<GUI::GridPoint> r_terms = r_disch->GetTerminals();
    schematic.AddElement(std::move(r_disch));
    AttachNet(schematic, r_terms[0], "V_SUP");
    AttachNet(schematic, r_terms[1], "DISCH_NET");

    const Core::TransientSettings settings{.StopTime = 50e-6, .TimeStep = 0.2e-6};
    const Core::TransientRun run = backend.RunTransient(schematic.GetCircuit(), settings, std::nullopt, {});
    INFO(std::format("{} error: {}", engine_name, run.Result ? std::string{} : run.Result.error()));
    REQUIRE(run.Result.has_value());

    const std::size_t out_node = NodeOfNet(schematic, "OUT_NET");
    const std::size_t disch_node = NodeOfNet(schematic, "DISCH_NET");
    const Core::Transient &transient = *run.Result;

    const double out_before = SampleAt(transient.Times, transient.NodeVoltages[out_node], 8e-6);
    const double disch_before = SampleAt(transient.Times, transient.NodeVoltages[disch_node], 8e-6);
    const double out_during = SampleAt(transient.Times, transient.NodeVoltages[out_node], 25e-6);
    const double disch_during = SampleAt(transient.Times, transient.NodeVoltages[disch_node], 25e-6);
    const double out_after = SampleAt(transient.Times, transient.NodeVoltages[out_node], 45e-6);
    const double disch_after = SampleAt(transient.Times, transient.NodeVoltages[disch_node], 45e-6);

    CAPTURE(engine_name, out_before, disch_before, out_during, disch_during, out_after, disch_after);
    // Before RESET: OUT high, DISCH open (pulled up to 5 V)
    CHECK(out_before > 4.5);
    CHECK(disch_before > 4.5);
    // During active-low RESET: OUT forced low, DISCH conducting to GND (even though TRIG is low)
    CHECK(out_during < 0.2);
    CHECK(disch_during < 0.2);
    // After RESET returns high while TRIG is low: OUT returns high, DISCH opens again
    CHECK(out_after > 4.5);
    CHECK(disch_after > 4.5);
}

void CheckLiftedGroundOnBackend(Core::SimulationBackend &backend, const std::string_view engine_name) {
    GUI::Schematic schematic;
    auto group = GUI::MakeReadyBlock(FindTimerBlock());
    REQUIRE(group);
    schematic.MergeSubcircuits(std::move(group->Subcircuits), group->Elements);
    schematic.AddElement(std::move(group->Elements.front()));

    const GUI::UIElement &block = *schematic.GetElements().back();
    const auto &instance = static_cast<const Core::SubcircuitInstance &>(block.GetComponent());
    const std::vector<GUI::GridPoint> terminals = block.GetTerminals();
    std::map<std::string, GUI::GridPoint> pins;
    for (std::size_t i = 0; i < terminals.size(); ++i) {
        pins[instance.GetPins()[i]] = terminals[i];
    }

    // Lift GND pin to +2 V and VCC pin to +7 V (5 V supply across the chip)
    AttachNet(schematic, pins.at("VCC"), "V_HI");
    AttachNet(schematic, pins.at("GND"), "V_LO");
    AttachNet(schematic, pins.at("CTRL"), "CTRL_NET");
    AttachNet(schematic, pins.at("TRIG"), "TRIG_IN");
    AttachNet(schematic, pins.at("THRES"), "THRES_IN");
    AttachNet(schematic, pins.at("RESET"), "V_HI");
    AttachNet(schematic, pins.at("OUT"), "OUT_NET");

    AddDcDrive(schematic, 0, "V_HI", 7.0);
    AddDcDrive(schematic, 10, "V_LO", 2.0);
    // TRIG below 2 + 5/3 = 3.67 V forces OUT high (+7 V)
    AddDcDrive(schematic, 20, "TRIG_IN", 2.5);
    AddDcDrive(schematic, 30, "THRES_IN", 2.5);

    const Core::OperatingPointRun op = backend.RunOperatingPoint(schematic.GetCircuit(), std::nullopt, false);
    INFO(std::format("{} error: {}", engine_name, op.Result ? std::string{} : op.Result.error()));
    REQUIRE(op.Result.has_value());

    const double ctrl = op.Result->NodeVoltages[NodeOfNet(schematic, "CTRL_NET")];
    const double out = op.Result->NodeVoltages[NodeOfNet(schematic, "OUT_NET")];
    CAPTURE(engine_name, ctrl, out);
    // Internal 3 x 5 kOhm divider puts CTRL at 2 + (2/3) * 5 = 5.333 V
    CHECK_THAT(ctrl, Catch::Matchers::WithinAbs(2.0 + 2.0 * 5.0 / 3.0, 0.05));
    CHECK(out > 6.5);
}

} // namespace

TEST_CASE("The 555 timer ready block loads with its eight standard pins on the expected edges", "[timer555]") {
    CHECK(GUI::FindReadyBlocks("555").size() == 1);
    CHECK(GUI::FindReadyBlocks("ne555").size() == 1);
    CHECK(GUI::FindReadyBlocks("timer").size() == 1);

    const auto group = GUI::MakeReadyBlock(FindTimerBlock());
    REQUIRE(group);
    REQUIRE(group->Elements.size() == 1);
    REQUIRE(group->Subcircuits.size() == 1);
    const auto &instance = static_cast<const Core::SubcircuitInstance &>(group->Elements.front()->GetComponent());
    CHECK(instance.GetDefinitionName() == "TIMER_555");
    CHECK(instance.GetPins().size() == 8);
    CHECK(instance.GetPinSide("VCC") == Core::PinSide::TOP);
    CHECK(instance.GetPinSide("GND") == Core::PinSide::BOTTOM);
    CHECK(instance.GetPinSide("TRIG") == Core::PinSide::LEFT);
    CHECK(instance.GetPinSide("THRES") == Core::PinSide::LEFT);
    CHECK(instance.GetPinSide("CTRL") == Core::PinSide::LEFT);
    CHECK(instance.GetPinSide("RESET") == Core::PinSide::LEFT);
    CHECK(instance.GetPinSide("OUT") == Core::PinSide::RIGHT);
    CHECK(instance.GetPinSide("DISCH") == Core::PinSide::RIGHT);
}

TEST_CASE("The 555 astable example loads cleanly and oscillates near the textbook frequency and duty cycle",
          "[timer555]") {
    SECTION("Nodalys") {
        Core::NodalysBackend nodalys;
        CheckAstableOnBackend(nodalys, "Nodalys");
    }
    SECTION("ngspice") {
        Core::NgspiceBackend ngspice;
        CheckAstableOnBackend(ngspice, "ngspice");
    }
}

TEST_CASE("Active-low RESET overrides TRIG and forces OUT low and DISCH conducting on both engines", "[timer555]") {
    SECTION("Nodalys") {
        Core::NodalysBackend nodalys;
        CheckResetOverrideOnBackend(nodalys, "Nodalys");
    }
    SECTION("ngspice") {
        Core::NgspiceBackend ngspice;
        CheckResetOverrideOnBackend(ngspice, "ngspice");
    }
}

TEST_CASE("The 555 timer operates relative to its GND pin when lifted above node 0", "[timer555]") {
    SECTION("Nodalys") {
        Core::NodalysBackend nodalys;
        CheckLiftedGroundOnBackend(nodalys, "Nodalys");
    }
    SECTION("ngspice") {
        Core::NgspiceBackend ngspice;
        CheckLiftedGroundOnBackend(ngspice, "ngspice");
    }
}
