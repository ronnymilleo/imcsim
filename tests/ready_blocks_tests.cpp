/**
 * @file    ready_blocks_tests.cpp
 * @brief   Tests for the logic blocks that come with imcsim, read and run through ngspice.
 */

#include "circuit/components/clock.h"
#include "circuit/components/logic_input.h"
#include "circuit/components/net_label.h"
#include "circuit/components/resistor.h"
#include "circuit/components/source.h"
#include "circuit/components/subcircuit.h"
#include "circuit/components/vcc.h"
#include "circuit/components/voltage_source.h"
#include "digital_models.h"
#include "nodalys_in_use.h"
#include "schematic/element_factory.h"
#include "schematic/ready_blocks.h"
#include "schematic/schematic.h"
#include "simulation/circuit_checks.h"
#include "simulation/simulator.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <format>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

/// Where the parts that drive the block go, away from it.
constexpr int DRIVER_ROW = 100;
/// A voltage at or above this reads as a logic 1 of the 5 V blocks.
constexpr double HIGH_VOLTS = 3.5;

const GUI::ReadyBlock &FindBlock(const std::string_view title) {
    for (const GUI::ReadyBlock &block : GUI::GetReadyBlocks()) {
        if (block.Title == title) {
            return block;
        }
    }
    FAIL(std::format("No ready block is titled {}", title));
    return GUI::GetReadyBlocks().front();
}

/**
 * @struct  Bench
 * @brief   A schematic with one ready block in it, and the drivers of its inputs.
 */
struct Bench {
    GUI::Schematic Schematic;
    std::map<std::string, GUI::GridPoint> Pins; ///< The terminal of each pin of the block, by its name.
    std::size_t DriverCount = 0;
};

void Place(Bench &bench, const std::string_view title) {
    auto group = GUI::MakeReadyBlock(FindBlock(title));
    REQUIRE(group);
    REQUIRE(group->Elements.size() == 1);
    bench.Schematic.MergeSubcircuits(std::move(group->Subcircuits), group->Elements);
    bench.Schematic.AddElement(std::move(group->Elements.front()));
    const GUI::UIElement &block = *bench.Schematic.GetElements().back();
    const auto &instance = static_cast<const Core::SubcircuitInstance &>(block.GetComponent());
    const std::vector<GUI::GridPoint> terminals = block.GetTerminals();
    for (std::size_t pin = 0; pin < terminals.size(); ++pin) {
        bench.Pins[instance.GetPins()[pin]] = terminals[pin];
    }
}

/**
 * @brief   Joins a driver to a pin of the block through a pair of net labels.
 */
void Connect(Bench &bench, std::unique_ptr<GUI::UIElement> driver, const std::string &pin) {
    const std::string net = std::format("DRIVE_{}", pin);
    const GUI::GridPoint driver_point = driver->GetTerminals().front();
    bench.Schematic.AddElement(std::move(driver));
    for (const GUI::GridPoint point : {driver_point, bench.Pins.at(pin)}) {
        bench.Schematic.AddElement(GUI::CreateElement(Core::ComponentType::NET_LABEL, point, GUI::Rotation::R0));
        static_cast<Core::NetLabel &>(bench.Schematic.GetElements().back()->GetComponent()).SetNet(net);
    }
}

void DriveLogic(Bench &bench, const std::string &pin, const bool is_high) {
    auto input = GUI::CreateElement(Core::ComponentType::LOGIC_INPUT,
                                    {static_cast<int>(10 * bench.DriverCount++), DRIVER_ROW},
                                    GUI::Rotation::R0);
    static_cast<Core::LogicInput &>(input->GetComponent()).SetHigh(is_high);
    Connect(bench, std::move(input), pin);
}

void DriveClock(Bench &bench, const std::string &pin) {
    auto clock = GUI::CreateElement(Core::ComponentType::CLOCK,
                                    {static_cast<int>(10 * bench.DriverCount++), DRIVER_ROW},
                                    GUI::Rotation::R0);
    // 1 kHz with the first rising edge at 0.5 ms, so edges land at 0.5, 1.5, 2.5 ms...
    static_cast<Core::Clock &>(clock->GetComponent())
        .SetParameters({.Frequency = 1e3, .DutyCycle = 0.5, .LogicLevel = 5.0, .StartDelay = 0.5e-3});
    Connect(bench, std::move(clock), pin);
}

void DrivePwl(Bench &bench, const std::string &pin, const Core::PWLParameters &pwl) {
    const int x = static_cast<int>(10 * bench.DriverCount++);
    auto source = GUI::CreateElement(Core::ComponentType::VOLTAGE_SOURCE, {x, DRIVER_ROW}, GUI::Rotation::R0);
    auto &vsrc = static_cast<Core::VoltageSource &>(source->GetComponent());
    vsrc.SetSourceType(Core::Source::SourceType::PWL);
    vsrc.SetPWL(pwl);
    const GUI::GridPoint neg = source->GetTerminals()[1];
    bench.Schematic.AddElement(GUI::CreateElement(Core::ComponentType::GROUND, neg, GUI::Rotation::R0));
    Connect(bench, std::move(source), pin);
}

void AttachBiasResistor(Bench &bench, const std::string &pin, const double supply_volts, const double ohms) {
    const int x = static_cast<int>(10 * bench.DriverCount++);
    auto vcc = GUI::CreateElement(Core::ComponentType::VCC, {x, DRIVER_ROW - 20}, GUI::Rotation::R0);
    static_cast<Core::VCC &>(vcc->GetComponent()).SetValue(supply_volts);
    const GUI::GridPoint vcc_pt = vcc->GetTerminals().front();
    bench.Schematic.AddElement(std::move(vcc));

    auto resistor = GUI::CreateElement(Core::ComponentType::RESISTOR, {x, DRIVER_ROW - 12}, GUI::Rotation::R0);
    resistor->GetComponent().SetValue(ohms);
    const GUI::GridPoint r0 = resistor->GetTerminals()[0];
    const GUI::GridPoint r1 = resistor->GetTerminals()[1];
    bench.Schematic.AddElement(std::move(resistor));

    const std::string sup_net = std::format("SUP_{}", bench.DriverCount);
    for (const GUI::GridPoint pt : {vcc_pt, r0}) {
        bench.Schematic.AddElement(GUI::CreateElement(Core::ComponentType::NET_LABEL, pt, GUI::Rotation::R0));
        static_cast<Core::NetLabel &>(bench.Schematic.GetElements().back()->GetComponent()).SetNet(sup_net);
    }
    const std::string out_net = std::format("LOAD_{}", pin);
    for (const GUI::GridPoint pt : {r1, bench.Pins.at(pin)}) {
        bench.Schematic.AddElement(GUI::CreateElement(Core::ComponentType::NET_LABEL, pt, GUI::Rotation::R0));
        static_cast<Core::NetLabel &>(bench.Schematic.GetElements().back()->GetComponent()).SetNet(out_net);
    }
}

double SamplePinAt(Bench &bench, const Core::Transient &result, const std::string &pin, const double target_time) {
    const std::optional<int> node = bench.Schematic.GetConnectivity().GetNode(bench.Pins.at(pin));
    REQUIRE(node);
    const auto &volts = result.NodeVoltages[static_cast<std::size_t>(*node)];
    std::size_t best = 0;
    double best_err = std::abs(result.Times[0] - target_time);
    for (std::size_t i = 1; i < result.Times.size(); ++i) {
        const double err = std::abs(result.Times[i] - target_time);
        if (err < best_err) {
            best_err = err;
            best = i;
        }
    }
    return volts[best];
}

/**
 * @brief   Drives the pins PREFIX0, PREFIX1... with the bits of a number, the least significant on PREFIX0.
 */
void DriveNumber(Bench &bench, const std::string_view prefix, const int value, const int bit_count) {
    for (int bit = 0; bit < bit_count; ++bit) {
        DriveLogic(bench, std::format("{}{}", prefix, bit), ((value >> bit) & 1) != 0);
    }
}

/**
 * @brief   Reads pins as the bits of a number, the first one the least significant.
 */
int ReadNumber(const std::vector<bool> &levels) {
    int value = 0;
    for (std::size_t bit = 0; bit < levels.size(); ++bit) {
        value |= levels[bit] ? 1 << bit : 0;
    }
    return value;
}

/**
 * @brief   The logic levels of some pins at the operating point.
 */
std::vector<bool> ReadLevels(Bench &bench, const std::vector<std::string> &pins) {
    const Core::Circuit circuit = bench.Schematic.GetCircuit();
    if (const auto problem = Core::CheckCircuit(circuit)) {
        FAIL(*problem);
    }
    const Core::OperatingPointRun run = Core::RunOperatingPoint(circuit);
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    std::vector<bool> levels;
    for (const std::string &pin : pins) {
        const std::optional<int> node = bench.Schematic.GetConnectivity().GetNode(bench.Pins.at(pin));
        REQUIRE(node);
        levels.push_back(run.Result->NodeVoltages[static_cast<std::size_t>(*node)] >= HIGH_VOLTS);
    }
    return levels;
}

/**
 * @brief   The logic levels of some pins at the end of a transient.
 */
std::vector<bool> ReadFinalLevels(Bench &bench, const std::vector<std::string> &pins, const double stop_time) {
    const Core::Circuit circuit = bench.Schematic.GetCircuit();
    if (const auto problem = Core::CheckCircuit(circuit)) {
        FAIL(*problem);
    }
    const Core::TransientRun run = Core::RunTransient(circuit, {.StopTime = stop_time, .TimeStep = 10e-6});
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    std::vector<bool> levels;
    for (const std::string &pin : pins) {
        const std::optional<int> node = bench.Schematic.GetConnectivity().GetNode(bench.Pins.at(pin));
        REQUIRE(node);
        levels.push_back(run.Result->NodeVoltages[static_cast<std::size_t>(*node)].back() >= HIGH_VOLTS);
    }
    return levels;
}

} // namespace

TEST_CASE("Every ready block reads as one instance of its definition, with inputs left and outputs right",
          "[ready_blocks]") {
    // The outputs of each block; every other pin is an input
    const std::map<std::string, std::set<std::string>, std::less<>> outputs = {
        {"4-bit counter", {"Q0", "Q1", "Q2", "Q3"}},
        {"4-bit shift register", {"Q0", "Q1", "Q2", "Q3"}},
        {"4-to-1 multiplexer", {"Y"}},
        {"2-to-4 decoder", {"Y0", "Y1", "Y2", "Y3"}},
        {"4-bit adder", {"S0", "S1", "S2", "S3", "COUT"}},
        {"4-bit comparator", {"GT", "EQ", "LT"}},
        {"1-to-4 demultiplexer", {"Y0", "Y1", "Y2", "Y3"}},
        {"BCD to 7-segment decoder", {"a", "b", "c", "d", "e", "f", "g"}},
        {"74HC595 8-bit shift register", {"Q0", "Q1", "Q2", "Q3", "Q4", "Q5", "Q6", "Q7", "Q7S"}},
        {"TPIC6B595 power shift register",
         {"DRAIN0", "DRAIN1", "DRAIN2", "DRAIN3", "DRAIN4", "DRAIN5", "DRAIN6", "DRAIN7", "Q7S"}},
    };
    REQUIRE(GUI::GetReadyBlocks().size() == outputs.size());
    for (const GUI::ReadyBlock &block : GUI::GetReadyBlocks()) {
        CAPTURE(block.Title);
        const auto group = GUI::MakeReadyBlock(block);
        REQUIRE(group);
        REQUIRE(group->Elements.size() == 1);
        REQUIRE(group->Subcircuits.size() == 1);
        const auto &instance = static_cast<const Core::SubcircuitInstance &>(group->Elements[0]->GetComponent());
        CHECK(instance.GetDefinitionName() == group->Subcircuits[0].Name);
        CHECK(group->Subcircuits[0].Name == block.Name);
        CHECK(instance.GetPins().size() == group->Subcircuits[0].Pins.size());
        const auto block_outputs = outputs.find(block.Title);
        REQUIRE(block_outputs != outputs.end());
        for (const std::string &pin : instance.GetPins()) {
            CAPTURE(pin);
            const bool is_output = block_outputs->second.contains(pin);
            CHECK(instance.GetPinSide(pin) == (is_output ? Core::PinSide::RIGHT : Core::PinSide::LEFT));
        }
    }
}

TEST_CASE("The part search finds the ready blocks by their titles", "[ready_blocks]") {
    CHECK(GUI::FindReadyBlocks("").size() == GUI::GetReadyBlocks().size());
    const std::vector<const GUI::ReadyBlock *> counters = GUI::FindReadyBlocks("Counter");
    REQUIRE(counters.size() == 1);
    CHECK(counters[0]->Title == "4-bit counter");
    CHECK(GUI::FindReadyBlocks("4to1").size() == 1);
    // The definition name counts too, and DEMUX_1TO4 holds "mux" as well
    const std::vector<const GUI::ReadyBlock *> muxes = GUI::FindReadyBlocks("mux");
    REQUIRE(muxes.size() == 2);
    CHECK(muxes[0]->Title == "4-to-1 multiplexer");
    CHECK(muxes[1]->Title == "1-to-4 demultiplexer");
    CHECK(GUI::FindReadyBlocks("7seg").size() == 1);
    CHECK(GUI::FindReadyBlocks("74hc595").size() == 1);
    CHECK(GUI::FindReadyBlocks("tpic").size() == 1);
    CHECK(GUI::FindReadyBlocks("595").size() == 2);
    CHECK(GUI::FindReadyBlocks("resistor").empty());
}

TEST_CASE("The decoder raises the output its address selects, and none when disabled", "[ready_blocks][digital]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    for (int address = 0; address < 4; ++address) {
        for (const bool is_enabled : {true, false}) {
            CAPTURE(address, is_enabled);
            Bench bench;
            Place(bench, "2-to-4 decoder");
            DriveLogic(bench, "A0", (address & 1) != 0);
            DriveLogic(bench, "A1", (address & 2) != 0);
            DriveLogic(bench, "EN", is_enabled);
            const std::vector<bool> outputs = ReadLevels(bench, {"Y0", "Y1", "Y2", "Y3"});
            for (int output = 0; output < 4; ++output) {
                CHECK(outputs[static_cast<std::size_t>(output)] == (is_enabled && output == address));
            }
        }
    }
}

TEST_CASE("The multiplexer passes the input its select lines name", "[ready_blocks][digital]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    // Data inputs 1, 0, 1, 1, so every select gives a different answer from its neighbor
    const std::vector<bool> data = {true, false, true, true};
    for (int select = 0; select < 4; ++select) {
        CAPTURE(select);
        Bench bench;
        Place(bench, "4-to-1 multiplexer");
        for (std::size_t input = 0; input < data.size(); ++input) {
            DriveLogic(bench, std::format("D{}", input), data[input]);
        }
        DriveLogic(bench, "S0", (select & 1) != 0);
        DriveLogic(bench, "S1", (select & 2) != 0);
        CHECK(ReadLevels(bench, {"Y"}) == std::vector<bool>{data[static_cast<std::size_t>(select)]});
    }
}

TEST_CASE("The counter counts the rising edges of its clock in binary", "[ready_blocks][digital]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    Bench bench;
    Place(bench, "4-bit counter");
    DriveClock(bench, "CLK");
    // Nine rising edges by 8.9 ms: 0.5, 1.5 ... 8.5 ms, so Q3 Q2 Q1 Q0 read 1001
    CHECK(ReadFinalLevels(bench, {"Q0", "Q1", "Q2", "Q3"}, 8.9e-3) == std::vector<bool>{true, false, false, true});
}

TEST_CASE("The shift register moves its input one stage on at each rising edge", "[ready_blocks][digital]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    Bench bench;
    Place(bench, "4-bit shift register");
    DriveLogic(bench, "IN", true);
    DriveClock(bench, "CLK");
    // Two edges by 2 ms move the 1 into Q0 and then Q1
    CHECK(ReadFinalLevels(bench, {"Q0", "Q1", "Q2", "Q3"}, 2e-3) == std::vector<bool>{true, true, false, false});
}

TEST_CASE("RESET clears the counter and the shift register", "[ready_blocks][digital]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    for (const std::string_view title : {"4-bit counter", "4-bit shift register"}) {
        CAPTURE(title);
        Bench bench;
        Place(bench, title);
        if (title == "4-bit shift register") {
            DriveLogic(bench, "IN", true);
        }
        DriveLogic(bench, "RESET", true);
        DriveClock(bench, "CLK");
        CHECK(ReadFinalLevels(bench, {"Q0", "Q1", "Q2", "Q3"}, 3e-3) == std::vector<bool>{false, false, false, false});
    }
}

TEST_CASE("The adder adds two numbers and a carry, carrying out past 15", "[ready_blocks][digital]") {
    SKIP_WITHOUT_DIGITAL_MODELS();

    struct Sum {
        int A;
        int B;
        bool HasCarryIn;
    };

    // The last two carry out, and the carry in of 7 + 8 + 1 runs through every stage
    for (const Sum sum : {Sum{5, 9, false}, Sum{3, 4, true}, Sum{15, 1, false}, Sum{7, 8, true}}) {
        CAPTURE(sum.A, sum.B, sum.HasCarryIn);
        Bench bench;
        Place(bench, "4-bit adder");
        DriveNumber(bench, "A", sum.A, 4);
        DriveNumber(bench, "B", sum.B, 4);
        DriveLogic(bench, "CIN", sum.HasCarryIn);
        const int expected = sum.A + sum.B + (sum.HasCarryIn ? 1 : 0);
        CHECK(ReadNumber(ReadLevels(bench, {"S0", "S1", "S2", "S3", "COUT"})) == expected);
    }
}

TEST_CASE("The comparator tells whether A is greater than, equal to or less than B", "[ready_blocks][digital]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    // 8 against 7 is decided by the top bit alone, 2 against 3 by the bottom one
    for (const auto [a, b] : {std::pair{9, 5}, std::pair{5, 9}, std::pair{6, 6}, std::pair{8, 7}, std::pair{2, 3}}) {
        CAPTURE(a, b);
        Bench bench;
        Place(bench, "4-bit comparator");
        DriveNumber(bench, "A", a, 4);
        DriveNumber(bench, "B", b, 4);
        CHECK(ReadLevels(bench, {"GT", "EQ", "LT"}) == std::vector<bool>{a > b, a == b, a < b});
    }
}

TEST_CASE("The demultiplexer sends its input to the output its select lines name", "[ready_blocks][digital]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    for (int select = 0; select < 4; ++select) {
        for (const bool is_high : {true, false}) {
            CAPTURE(select, is_high);
            Bench bench;
            Place(bench, "1-to-4 demultiplexer");
            DriveLogic(bench, "D", is_high);
            DriveNumber(bench, "S", select, 2);
            const std::vector<bool> outputs = ReadLevels(bench, {"Y0", "Y1", "Y2", "Y3"});
            for (int output = 0; output < 4; ++output) {
                CHECK(outputs[static_cast<std::size_t>(output)] == (is_high && output == select));
            }
        }
    }
}

TEST_CASE("The BCD decoder lights the segments of each digit and none past 9", "[ready_blocks][digital]") {
    SKIP_WITHOUT_DIGITAL_MODELS();
    // Segments a to g of 0 to 9, with the tails on 6 and 9
    const std::map<int, std::string> lit = {
        {0, "abcdef"},
        {1, "bc"},
        {2, "abdeg"},
        {3, "abcdg"},
        {4, "bcfg"},
        {5, "acdfg"},
        {6, "acdefg"},
        {7, "abc"},
        {8, "abcdefg"},
        {9, "abcdfg"},
        {10, ""},
        {15, ""},
    };
    for (const auto &[digit, segments] : lit) {
        CAPTURE(digit);
        Bench bench;
        Place(bench, "BCD to 7-segment decoder");
        DriveNumber(bench, "D", digit, 4);
        const std::vector<bool> levels = ReadLevels(bench, {"a", "b", "c", "d", "e", "f", "g"});
        std::string read;
        for (std::size_t segment = 0; segment < levels.size(); ++segment) {
            if (levels[segment]) {
                read += static_cast<char>('a' + segment);
            }
        }
        CHECK(read == segments);
    }
}

TEST_CASE("The 74HC595 ready block shifts, latches, clears on SRCLR_N, and tri-states on OE_N under Nodalys",
          "[ready_blocks][digital][nodalys]") {
    const TestSupport::NodalysInUse nodalys;
    Bench bench;
    Place(bench, "74HC595 8-bit shift register");
    AttachBiasResistor(bench, "Q7", 2.5, 100e3);

    // Shift in {1, 0, 1, 1, 0, 0, 1, 0} over 8 pulses at 1..8 us -> {Q0..Q7} = {0, 1, 0, 0, 1, 1, 0, 1}
    DrivePwl(bench,
             "SER",
             {.Points = {{0.0, 0.0},
                         {0.8e-6, 5.0},
                         {1.5e-6, 5.0},
                         {1.6e-6, 0.0},
                         {2.5e-6, 0.0},
                         {2.6e-6, 5.0},
                         {4.5e-6, 5.0},
                         {4.6e-6, 0.0},
                         {6.5e-6, 0.0},
                         {6.6e-6, 5.0},
                         {7.5e-6, 5.0},
                         {7.6e-6, 0.0},
                         {15.0e-6, 0.0}}});
    std::vector<Core::PWLPoint> srclk_pts{{0.0, 0.0}};
    for (int k = 1; k <= 8; ++k) {
        const double t = static_cast<double>(k) * 1e-6;
        srclk_pts.push_back({t - 0.01e-6, 0.0});
        srclk_pts.push_back({t, 5.0});
        srclk_pts.push_back({t + 0.2e-6, 5.0});
        srclk_pts.push_back({t + 0.21e-6, 0.0});
    }
    srclk_pts.push_back({15.0e-6, 0.0});
    DrivePwl(bench, "SRCLK", {.Points = srclk_pts});
    DrivePwl(bench,
             "RCLK",
             {.Points = {{0.0, 0.0},
                         {8.99e-6, 0.0},
                         {9.0e-6, 5.0},
                         {9.2e-6, 5.0},
                         {9.21e-6, 0.0},
                         {11.99e-6, 0.0},
                         {12.0e-6, 5.0},
                         {12.2e-6, 5.0},
                         {12.21e-6, 0.0},
                         {15.0e-6, 0.0}}});
    DrivePwl(
        bench,
        "SRCLR_N",
        {.Points = {{0.0, 5.0}, {10.49e-6, 5.0}, {10.5e-6, 0.0}, {10.8e-6, 0.0}, {10.81e-6, 5.0}, {15.0e-6, 5.0}}});
    DrivePwl(bench,
             "OE_N",
             {.Points = {{0.0, 0.0}, {9.79e-6, 0.0}, {9.8e-6, 5.0}, {10.2e-6, 5.0}, {10.21e-6, 0.0}, {15.0e-6, 0.0}}});

    const Core::Circuit circuit = bench.Schematic.GetCircuit();
    REQUIRE_FALSE(Core::CheckCircuit(circuit).has_value());
    const Core::TransientRun run = Core::RunTransient(circuit, {.StopTime = 13.0e-6, .TimeStep = 50e-9});
    REQUIRE(run.Result.has_value());

    // Before RCLK (8.5 us): Q7 still 0 V while Q7S is already 5 V
    CHECK(SamplePinAt(bench, *run.Result, "Q7", 8.5e-6) < 0.2);
    CHECK(SamplePinAt(bench, *run.Result, "Q7S", 8.5e-6) > 4.5);

    // After RCLK (9.5 us): Q0..Q7 match latched byte
    const std::array<bool, 8> expected = {false, true, false, false, true, true, false, true};
    for (std::size_t i = 0; i < 8; ++i) {
        CAPTURE(i);
        const double v = SamplePinAt(bench, *run.Result, std::format("Q{}", i), 9.5e-6);
        CHECK((v >= HIGH_VOLTS) == expected[i]);
    }

    // OE_N high (10.0 us): Q7 releases to 2.5 V bias while Q7S stays 5 V push-pull
    CHECK_THAT(SamplePinAt(bench, *run.Result, "Q7", 10.0e-6), Catch::Matchers::WithinAbs(2.5, 0.1));
    CHECK(SamplePinAt(bench, *run.Result, "Q7S", 10.0e-6) > 4.5);

    // SRCLR_N pulse (11.2 us): clears Q7S to 0 V while latch holds Q7 high until next RCLK at 12 us
    CHECK(SamplePinAt(bench, *run.Result, "Q7S", 11.2e-6) < 0.2);
    CHECK(SamplePinAt(bench, *run.Result, "Q7", 11.2e-6) > 4.5);
    CHECK(SamplePinAt(bench, *run.Result, "Q7", 12.5e-6) < 0.2);
}

TEST_CASE("The TPIC6B595 ready block sinks 12 V loads via VDMOS open-drain outputs under Nodalys",
          "[ready_blocks][digital][nodalys]") {
    const TestSupport::NodalysInUse nodalys;
    Bench bench;
    Place(bench, "TPIC6B595 power shift register");
    for (int i = 0; i < 8; ++i) {
        AttachBiasResistor(bench, std::format("DRAIN{}", i), 12.0, 1000.0);
    }

    // Shift alternating 1/0 pattern so DRAIN7=1 (sinks), DRAIN6=0 (off -> 12 V)
    DrivePwl(bench, "SER", {.Points = {{0.0, 5.0}, {1.5e-6, 5.0}, {1.6e-6, 0.0}, {12.0e-6, 0.0}}});
    std::vector<Core::PWLPoint> srclk_pts{{0.0, 0.0}};
    for (int k = 1; k <= 8; ++k) {
        const double t = static_cast<double>(k) * 1e-6;
        srclk_pts.push_back({t - 0.01e-6, 0.0});
        srclk_pts.push_back({t, 5.0});
        srclk_pts.push_back({t + 0.2e-6, 5.0});
        srclk_pts.push_back({t + 0.21e-6, 0.0});
    }
    srclk_pts.push_back({12.0e-6, 0.0});
    DrivePwl(bench, "SRCLK", {.Points = srclk_pts});
    DrivePwl(bench,
             "RCLK",
             {.Points = {{0.0, 0.0}, {8.99e-6, 0.0}, {9.0e-6, 5.0}, {9.2e-6, 5.0}, {9.21e-6, 0.0}, {12.0e-6, 0.0}}});
    DriveLogic(bench, "SRCLR_N", true);
    DrivePwl(bench, "G_N", {.Points = {{0.0, 0.0}, {9.99e-6, 0.0}, {10.0e-6, 5.0}, {12.0e-6, 5.0}}});

    const Core::Circuit circuit = bench.Schematic.GetCircuit();
    REQUIRE_FALSE(Core::CheckCircuit(circuit).has_value());
    const Core::TransientRun run = Core::RunTransient(circuit, {.StopTime = 11.0e-6, .TimeStep = 50e-9});
    REQUIRE(run.Result.has_value());

    // Before RCLK (8.5 us): Q7S = 5 V while DRAIN7 remains released at 12 V
    CHECK(SamplePinAt(bench, *run.Result, "Q7S", 8.5e-6) > 4.5);
    CHECK(SamplePinAt(bench, *run.Result, "DRAIN7", 8.5e-6) > 11.5);

    // After RCLK with G_N low (9.5 us): DRAIN7 sinks low through 2N7002 VDMOS while DRAIN6 stays near 12 V
    CHECK(SamplePinAt(bench, *run.Result, "DRAIN7", 9.5e-6) < 0.25);
    CHECK(SamplePinAt(bench, *run.Result, "DRAIN6", 9.5e-6) > 11.5);

    // G_N high (10.5 us): releases DRAIN7 back to 12 V while Q7S remains 5 V push-pull
    CHECK(SamplePinAt(bench, *run.Result, "DRAIN7", 10.5e-6) > 11.5);
    CHECK(SamplePinAt(bench, *run.Result, "Q7S", 10.5e-6) > 4.5);
}

TEST_CASE("Two cascaded 74HC595 ready blocks shift 16 bits through Q7S under Nodalys",
          "[ready_blocks][digital][nodalys]") {
    const TestSupport::NodalysInUse nodalys;
    Bench bench;
    Place(bench, "74HC595 8-bit shift register");

    // Place a second instance of SHIFT_REGISTER_74HC595 shifted to the right and wire X1.Q7S -> X2.SER
    auto group2 = GUI::MakeReadyBlock(FindBlock("74HC595 8-bit shift register"));
    REQUIRE(group2);
    REQUIRE(group2->Elements.size() == 1);
    group2->Elements.front()->SetPosition({40, 0});
    group2->Elements.front()->GetComponent().SetName("X2");
    bench.Schematic.MergeSubcircuits(std::move(group2->Subcircuits), group2->Elements);
    bench.Schematic.AddElement(std::move(group2->Elements.front()));
    const GUI::UIElement &block2 = *bench.Schematic.GetElements().back();
    const auto &inst2 = static_cast<const Core::SubcircuitInstance &>(block2.GetComponent());
    const std::vector<GUI::GridPoint> terms2 = block2.GetTerminals();
    std::map<std::string, GUI::GridPoint> pins2;
    for (std::size_t pin = 0; pin < terms2.size(); ++pin) {
        pins2[inst2.GetPins()[pin]] = terms2[pin];
    }

    for (const auto &[pt1, pt2, net] : {
             std::tuple{bench.Pins.at("Q7S"), pins2.at("SER"), "CASCADE_7S"},
             std::tuple{bench.Pins.at("SRCLK"), pins2.at("SRCLK"), "SHARED_SRCLK"},
             std::tuple{bench.Pins.at("RCLK"), pins2.at("RCLK"), "SHARED_RCLK"},
             std::tuple{bench.Pins.at("SRCLR_N"), pins2.at("SRCLR_N"), "SHARED_CLR"},
             std::tuple{bench.Pins.at("OE_N"), pins2.at("OE_N"), "SHARED_OE"},
         }) {
        for (const GUI::GridPoint pt : {pt1, pt2}) {
            bench.Schematic.AddElement(GUI::CreateElement(Core::ComponentType::NET_LABEL, pt, GUI::Rotation::R0));
            static_cast<Core::NetLabel &>(bench.Schematic.GetElements().back()->GetComponent()).SetNet(net);
        }
    }

    DrivePwl(bench, "SER", {.Points = {{0.0, 5.0}, {1.5e-6, 5.0}, {1.6e-6, 0.0}, {12.0e-6, 0.0}}});
    std::vector<Core::PWLPoint> clk_pts{{0.0, 0.0}};
    for (int k = 1; k <= 10; ++k) {
        const double t = static_cast<double>(k) * 1e-6;
        clk_pts.push_back({t - 0.01e-6, 0.0});
        clk_pts.push_back({t, 5.0});
        clk_pts.push_back({t + 0.2e-6, 5.0});
        clk_pts.push_back({t + 0.21e-6, 0.0});
    }
    clk_pts.push_back({12.0e-6, 0.0});
    DrivePwl(bench, "SRCLK", {.Points = clk_pts});
    DrivePwl(
        bench,
        "RCLK",
        {.Points = {{0.0, 0.0}, {10.99e-6, 0.0}, {11.0e-6, 5.0}, {11.2e-6, 5.0}, {11.21e-6, 0.0}, {12.0e-6, 0.0}}});
    DriveLogic(bench, "SRCLR_N", true);
    DriveLogic(bench, "OE_N", false);

    const Core::Circuit circuit = bench.Schematic.GetCircuit();
    REQUIRE_FALSE(Core::CheckCircuit(circuit).has_value());
    const Core::TransientRun run = Core::RunTransient(circuit, {.StopTime = 11.5e-6, .TimeStep = 50e-9});
    REQUIRE(run.Result.has_value());

    const auto read_pin2 = [&](const std::string &pin) {
        const std::optional<int> node = bench.Schematic.GetConnectivity().GetNode(pins2.at(pin));
        REQUIRE(node);
        return run.Result->NodeVoltages[static_cast<std::size_t>(*node)].back();
    };
    CHECK(read_pin2("Q0") < 0.2);
    CHECK(read_pin2("Q1") > 4.5);
    CHECK(read_pin2("Q2") < 0.2);
}
