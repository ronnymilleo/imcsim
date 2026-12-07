/**
 * @file    bus_net_tests.cpp
 * @brief   Tests for physical bus specification parsing, expansion, and bus tap selector parsing.
 */

#include "circuit/bus_net.h"

#include "circuit/components/net_label.h"
#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <string>
#include <vector>

TEST_CASE("ParseIndexedNet parses valid indexed nets and rejects malformed names", "[bus_net]") {
    const std::optional<Core::BusBit> q0 = Core::ParseIndexedNet("Q[0]");
    REQUIRE(q0);
    CHECK(q0->Base == "Q");
    CHECK(q0->Index == 0);

    const std::optional<Core::BusBit> col63 = Core::ParseIndexedNet("COL_A[63]");
    REQUIRE(col63);
    CHECK(col63->Base == "COL_A");
    CHECK(col63->Index == 63);

    CHECK_FALSE(Core::ParseIndexedNet("Q[64]"));
    CHECK_FALSE(Core::ParseIndexedNet("Q[-1]"));
    CHECK_FALSE(Core::ParseIndexedNet("1A[0]"));
    CHECK_FALSE(Core::ParseIndexedNet("Q[]"));
    CHECK_FALSE(Core::ParseIndexedNet("Q[0]x"));
    CHECK_FALSE(Core::ParseIndexedNet("Q[0..3]"));
}

TEST_CASE("ParseBusSpec and ExpandBusSpec support ranges, colons, descending slices, and mixed lists", "[bus_net]") {
    const std::optional<Core::BusSpec> q8 = Core::ParseBusSpec("Q[0..7]");
    REQUIRE(q8);
    CHECK(Core::IsBusSpec("Q[0..7]"));
    CHECK(Core::GetSingleBusBase(*q8) == "Q");
    CHECK(Core::ExpandBusSpec(*q8)
          == std::vector<std::string>{"Q[0]", "Q[1]", "Q[2]", "Q[3]", "Q[4]", "Q[5]", "Q[6]", "Q[7]"});

    const std::optional<Core::BusSpec> desc = Core::ParseBusSpec("COL[3:0]");
    REQUIRE(desc);
    CHECK(Core::IsBusSpec("COL[3:0]"));
    CHECK(Core::ExpandBusSpec(*desc) == std::vector<std::string>{"COL[3]", "COL[2]", "COL[1]", "COL[0]"});

    const std::optional<Core::BusSpec> mixed = Core::ParseBusSpec("A[0..1],B[2..3],SER,SRCLK");
    REQUIRE(mixed);
    CHECK(Core::IsBusSpec("A[0..1],B[2..3],SER,SRCLK"));
    CHECK_FALSE(Core::GetSingleBusBase(*mixed).has_value());
    CHECK(Core::ExpandBusSpec(*mixed) == std::vector<std::string>{"A[0]", "A[1]", "B[2]", "B[3]", "SER", "SRCLK"});

    // A single indexed bit or scalar net is valid as a member, not as a multi-bit bus spec
    CHECK(Core::ParseBusSpec("Q[0]").has_value());
    CHECK_FALSE(Core::IsBusSpec("Q[0]"));
    CHECK_FALSE(Core::IsBusSpec("SRCLK"));

    CHECK_FALSE(Core::ParseBusSpec(""));
    CHECK_FALSE(Core::ParseBusSpec("Q[0..64]"));
    CHECK_FALSE(Core::ParseBusSpec("A[0..31],B[0..32]"));
    CHECK_FALSE(Core::ParseBusSpec(std::string(Core::MAX_BUS_SPEC_LENGTH + 1, 'A')));
}

TEST_CASE("NetLabel distinguishes scalar nets, indexed bits, and multi-bit bus specifications", "[bus_net]") {
    CHECK(Core::NetLabel::IsValidNet("Q[0]"));
    CHECK(Core::NetLabel::IsValidNet("COL[63]"));
    CHECK_FALSE(Core::NetLabel::IsValidNet("Q[0..7]"));
    CHECK_FALSE(Core::NetLabel::IsValidNet("Q[64]"));
    CHECK_FALSE(Core::NetLabel::IsValidNet("1A[0]"));

    CHECK(Core::NetLabel::IsValidLabel("VOUT"));
    CHECK(Core::NetLabel::IsValidLabel("Q[0]"));
    CHECK(Core::NetLabel::IsValidLabel("Q[0..7]"));
    CHECK(Core::NetLabel::IsValidLabel("SER,SRCLK,RCLK"));
    CHECK_FALSE(Core::NetLabel::IsValidLabel("two words"));
}

TEST_CASE("ParseBusTapTarget classifies shorthand indices, slices, explicit bits, and explicit specs", "[bus_net]") {
    const std::optional<Core::BusTapTarget> bit = Core::ParseBusTapTarget("3");
    REQUIRE(bit);
    CHECK(bit->Type == Core::BusTapTarget::Kind::BIT_INDEX);
    CHECK(bit->Start == 3);

    const std::optional<Core::BusTapTarget> slice = Core::ParseBusTapTarget("7:4");
    REQUIRE(slice);
    CHECK(slice->Type == Core::BusTapTarget::Kind::SLICE_INDEX);
    CHECK(slice->Start == 7);
    CHECK(slice->End == 4);

    const std::optional<Core::BusTapTarget> full_bit = Core::ParseBusTapTarget("COL[2]");
    REQUIRE(full_bit);
    CHECK(full_bit->Type == Core::BusTapTarget::Kind::FULL_BIT);
    CHECK(Core::ExpandBusSpec(full_bit->Spec) == std::vector<std::string>{"COL[2]"});

    const std::optional<Core::BusTapTarget> scalar = Core::ParseBusTapTarget("SRCLK");
    REQUIRE(scalar);
    CHECK(scalar->Type == Core::BusTapTarget::Kind::FULL_BIT);
    CHECK(Core::ExpandBusSpec(scalar->Spec) == std::vector<std::string>{"SRCLK"});

    const std::optional<Core::BusTapTarget> full_spec = Core::ParseBusTapTarget("COL[0..3]");
    REQUIRE(full_spec);
    CHECK(full_spec->Type == Core::BusTapTarget::Kind::FULL_SPEC);
    CHECK(Core::ExpandBusSpec(full_spec->Spec) == std::vector<std::string>{"COL[0]", "COL[1]", "COL[2]", "COL[3]"});

    CHECK_FALSE(Core::ParseBusTapTarget(""));
    CHECK_FALSE(Core::ParseBusTapTarget("64"));
    CHECK_FALSE(Core::ParseBusTapTarget("0..64"));
    CHECK_FALSE(Core::ParseBusTapTarget("Q[]"));
}
