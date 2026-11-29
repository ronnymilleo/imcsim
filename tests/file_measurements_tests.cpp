/**
 * @file    file_measurements_tests.cpp
 * @brief   Tests for saving what the plots show and the readings of a schematic to JSON and loading them back.
 */

#include "schematic/schematic_file.h"
#include "schematic_loading.h"
#include "test_printers.h"
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

TEST_CASE("Measurements load back unchanged, and files without them leave the key out", "[file_measurements]") {
    const GUI::SavedMeasurements measurements{.Voltages = {{2, 3}, {-1, 0}}, .Currents = {"R1", "Q1.C"}};
    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic({}, {}, {}, measurements));
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Measurements == measurements);

    CHECK(GUI::SaveSchematic({}, {}, {}, {}).find("\"measurements\"") == std::string::npos);
}

TEST_CASE("Math channels load back unchanged, operation and expression alike", "[file_measurements]") {
    const GUI::SavedMeasurements measurements{
        .Voltages = {},
        .Currents = {},
        .MathChannels = {{.Name = "M1", .First = "V(OUT)", .Operator = GUI::MathOperator::MULTIPLY, .Second = "I(R1)"},
                         {.Name = "M3",
                          .Shown = false,
                          .UsesExpression = true,
                          .First = "V(1)",
                          .Second = "V(2)",
                          .Expression = "ddt(V(OUT))"}}};
    const GUI::LoadedSchematic loaded = LoadOrFail(GUI::SaveSchematic({}, {}, {}, measurements));
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Measurements == measurements);
}

TEST_CASE("Math channels that cannot be read are skipped with a warning", "[file_measurements]") {
    // No name, an operator that is none of the four, and an entry that is no object
    // The JSON holds )" inside V(1)", so the raw strings take a delimiter
    const std::string text = R"json({"format": "imcsim-schematic", "version": 1, "measurements": {"math": [)json"
                             R"json({"name": "M1", "expression": "V(1)", "uses_expression": true},)json"
                             R"json({"first": "V(1)"}, {"name": "M2", "operator": "%"}, 4]}})json";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.size() == 1);
    REQUIRE(loaded.Measurements.MathChannels.size() == 1);
    CHECK(loaded.Measurements.MathChannels[0].Expression == "V(1)");
    // Fields left out keep those of a new channel
    CHECK(loaded.Measurements.MathChannels[0].Shown);
    CHECK(loaded.Measurements.MathChannels[0].Operator == GUI::MathOperator::SUBTRACT);
}

TEST_CASE("Measurements that cannot be read are skipped with a warning", "[file_measurements]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "measurements": )"
                             R"({"voltages": [[1, 2], [1.5, 2], "x"], "currents": ["R1", 3]}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.size() == 2);
    CHECK(loaded.Measurements.Voltages == std::vector<GUI::GridPoint>{{1, 2}});
    CHECK(loaded.Measurements.Currents == std::vector<std::string>{"R1"});
}

TEST_CASE("Readings load back unchanged, with their nodes, currents and reference nodes", "[file_measurements]") {
    const GUI::SavedMeasurements measurements{
        .Voltages = {},
        .Currents = {},
        .MathChannels = {},
        .Buses = {},
        .Readings = {{.Node = GUI::GridPoint{4, 0}, .Kind = GUI::MeasureKind::RISE_TIME},
                     {.Current = "Q1.C", .Kind = GUI::MeasureKind::DC_CURRENT},
                     {.Node = GUI::GridPoint{4, 0},
                      .Kind = GUI::MeasureKind::PROPAGATION_DELAY,
                      .ReferenceNode = GUI::GridPoint{-2, 0}}}};
    const std::string text = GUI::SaveSchematic({}, {}, {}, measurements);
    CHECK(text.find("\"propagation_delay\"") != std::string::npos);

    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Measurements == measurements);
}

TEST_CASE("A file from before the readings opens with none", "[file_measurements]") {
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "measurements": )"
                             R"({"voltages": [[1, 2]], "currents": ["R1"]}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.empty());
    CHECK(loaded.Measurements.Readings.empty());
}

TEST_CASE("Readings that cannot be read, such as one of a quantity no version knows, are skipped with a warning",
          "[file_measurements]") {
    // An unknown quantity, a delay without its reference node, a reading of nothing and an entry that is no object
    const std::string text = R"({"format": "imcsim-schematic", "version": 1, "measurements": {"readings": [)"
                             R"({"kind": "mean", "node": [1, 2]}, {"kind": "jitter", "node": [1, 2]},)"
                             R"({"kind": "propagation_delay", "node": [1, 2]}, {"kind": "rms"}, 4]}})";
    const GUI::LoadedSchematic loaded = LoadOrFail(text);
    CHECK(loaded.Warnings.size() == 1);
    CHECK(loaded.Measurements.Readings
          == std::vector<GUI::SavedReading>{{.Node = GUI::GridPoint{1, 2}, .Kind = GUI::MeasureKind::MEAN}});
}
