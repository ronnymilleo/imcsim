/**
 * @file    rf_chain_table_tests.cpp
 * @brief   Tests for the changes to the list of stages that the buttons of the RF chain table ask for.
 */

#include "windows/rf_chain_table.h"
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <vector>

namespace {

std::vector<Core::RfStage> MakeChain(const std::vector<std::string> &names) {
    std::vector<Core::RfStage> stages;
    for (const std::string &name : names) {
        Core::RfStage stage;
        stage.Name = name;
        stages.push_back(stage);
    }
    return stages;
}

std::vector<std::string> ListNames(const std::vector<Core::RfStage> &stages) {
    std::vector<std::string> names;
    for (const Core::RfStage &stage : stages) {
        names.push_back(stage.Name);
    }
    return names;
}

} // namespace

TEST_CASE("Adding a stage puts a numbered amplifier at the end of the chain", "[rf_chain_table]") {
    std::vector<Core::RfStage> stages = MakeChain({"LNA", "Mixer"});
    GUI::ApplyStageEdit(stages, {.Kind = GUI::StageEditKind::ADD, .Index = 0});
    REQUIRE(stages.size() == 3);
    CHECK(stages.back().Name == "Stage 3");
    CHECK(stages.back().Kind == Core::RfStageKind::AMPLIFIER);
}

TEST_CASE("Moving a stage swaps it with its neighbour, and a move past either end changes nothing",
          "[rf_chain_table]") {
    std::vector<Core::RfStage> stages = MakeChain({"LNA", "Filter", "Mixer"});
    GUI::ApplyStageEdit(stages, {.Kind = GUI::StageEditKind::MOVE_UP, .Index = 1});
    CHECK(ListNames(stages) == std::vector<std::string>{"Filter", "LNA", "Mixer"});
    GUI::ApplyStageEdit(stages, {.Kind = GUI::StageEditKind::MOVE_DOWN, .Index = 1});
    CHECK(ListNames(stages) == std::vector<std::string>{"Filter", "Mixer", "LNA"});
    GUI::ApplyStageEdit(stages, {.Kind = GUI::StageEditKind::MOVE_UP, .Index = 0});
    GUI::ApplyStageEdit(stages, {.Kind = GUI::StageEditKind::MOVE_DOWN, .Index = 2});
    CHECK(ListNames(stages) == std::vector<std::string>{"Filter", "Mixer", "LNA"});
}

TEST_CASE("Removing a stage drops it, and an index out of the chain changes nothing", "[rf_chain_table]") {
    std::vector<Core::RfStage> stages = MakeChain({"LNA", "Filter", "Mixer"});
    GUI::ApplyStageEdit(stages, {.Kind = GUI::StageEditKind::REMOVE, .Index = 1});
    CHECK(ListNames(stages) == std::vector<std::string>{"LNA", "Mixer"});
    GUI::ApplyStageEdit(stages, {.Kind = GUI::StageEditKind::REMOVE, .Index = 5});
    CHECK(stages.size() == 2);
}
