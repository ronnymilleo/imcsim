/**
 * @file    rf_cascade_tests.cpp
 * @brief   Tests for the closed-form figures of a chain of RF stages against hand-worked textbook formulas.
 */

#include "circuit/rf_cascade.h"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <expected>
#include <span>
#include <string>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;

namespace {

/// Decibel figures are compared to a thousandth of a dB, well under what any datasheet gives.
constexpr double DECIBEL_TOLERANCE = 1e-3;
/// Shares are fractions, compared to a part in a million.
constexpr double SHARE_TOLERANCE = 1e-6;

Core::Cascade Compute(const std::span<const Core::RfStage> stages) {
    const std::expected<Core::Cascade, std::string> cascade = Core::ComputeCascade(stages);
    REQUIRE(cascade.has_value());
    return *cascade;
}

Core::RfStage
MakeAmplifier(const double gain_decibels, const double noise_figure_decibels, const Core::ReferredPower intercept) {
    return {.Name = "Amplifier",
            .Kind = Core::RfStageKind::AMPLIFIER,
            .GainDecibels = gain_decibels,
            .NoiseFigureDecibels = noise_figure_decibels,
            .ThirdOrderIntercept = intercept,
            .CompressionPoint = std::nullopt};
}

Core::RfStage MakeLoss(const double loss_decibels) {
    return {.Name = "Cable",
            .Kind = Core::RfStageKind::PASSIVE_LOSS,
            .GainDecibels = -loss_decibels,
            .NoiseFigureDecibels = 0.0,
            .ThirdOrderIntercept = std::nullopt,
            .CompressionPoint = std::nullopt};
}

/// A receiver of three stages: an LNA (20 dB, NF 2 dB, IIP3 -10 dBm), a mixer (10 dB, NF 12 dB, IIP3 +5 dBm) and an IF
/// amplifier (30 dB, NF 8 dB, OIP3 +40 dBm, which is an IIP3 of +10 dBm).
const std::array<Core::RfStage, 3> RECEIVER = {
    MakeAmplifier(20.0, 2.0, {.PowerDbm = -10.0, .Reference = Core::PowerReference::INPUT}),
    MakeAmplifier(10.0, 12.0, {.PowerDbm = 5.0, .Reference = Core::PowerReference::INPUT}),
    MakeAmplifier(30.0, 8.0, {.PowerDbm = 40.0, .Reference = Core::PowerReference::OUTPUT}),
};

} // namespace

TEST_CASE("A three-stage receiver gets its noise figure by Friis and its IIP3 from the sum of reciprocals",
          "[rf_cascade]") {
    const Core::Cascade cascade = Compute(RECEIVER);
    // F = 1.585 + (15.85 - 1)/100 + (6.31 - 1)/1000 = 1.7387, which is 2.402 dB
    CHECK_THAT(cascade.Total.GainDecibels, WithinAbs(60.0, DECIBEL_TOLERANCE));
    CHECK_THAT(cascade.Total.NoiseFigureDecibels, WithinAbs(2.4022, DECIBEL_TOLERANCE));
    // 1/IIP3 = 1/0.1 + 100/3.162 + 1000/10 = 141.6 per mW, so IIP3 = -21.51 dBm and OIP3 = IIP3 + 60 dB
    REQUIRE(cascade.Total.InputInterceptDbm.has_value());
    REQUIRE(cascade.Total.OutputInterceptDbm.has_value());
    CHECK_THAT(*cascade.Total.InputInterceptDbm, WithinAbs(-21.5113, DECIBEL_TOLERANCE));
    CHECK_THAT(*cascade.Total.OutputInterceptDbm, WithinAbs(38.4887, DECIBEL_TOLERANCE));
    // No stage was given a P1dB
    CHECK_FALSE(cascade.Total.InputCompressionDbm.has_value());
    CHECK_FALSE(cascade.Total.OutputCompressionDbm.has_value());
}

TEST_CASE("Each row holds the chain up to its stage, and the last row is the total", "[rf_cascade]") {
    const Core::Cascade cascade = Compute(RECEIVER);
    REQUIRE(cascade.Rows.size() == 3);
    const Core::ChainFigures &first = cascade.Rows[0].UpToStage;
    CHECK_THAT(first.GainDecibels, WithinAbs(20.0, DECIBEL_TOLERANCE));
    CHECK_THAT(first.NoiseFigureDecibels, WithinAbs(2.0, DECIBEL_TOLERANCE));
    REQUIRE(first.InputInterceptDbm.has_value());
    CHECK_THAT(*first.InputInterceptDbm, WithinAbs(-10.0, DECIBEL_TOLERANCE));
    // LNA and mixer: F = 1.585 + 14.85/100 = 1.7333, and 1/IIP3 = 10 + 31.62 per mW
    const Core::ChainFigures &second = cascade.Rows[1].UpToStage;
    CHECK_THAT(second.GainDecibels, WithinAbs(30.0, DECIBEL_TOLERANCE));
    CHECK_THAT(second.NoiseFigureDecibels, WithinAbs(2.3888, DECIBEL_TOLERANCE));
    REQUIRE(second.InputInterceptDbm.has_value());
    CHECK_THAT(*second.InputInterceptDbm, WithinAbs(-16.1935, DECIBEL_TOLERANCE));
    CHECK(cascade.Rows[2].UpToStage.NoiseFigureDecibels == cascade.Total.NoiseFigureDecibels);
}

TEST_CASE("The shares tell the LNA sets the noise and the IF amplifier the linearity", "[rf_cascade]") {
    const Core::Cascade cascade = Compute(RECEIVER);
    // Shares of F - 1 = 0.7387: 0.585 from the LNA, 0.1485 from the mixer and 0.0053 from the IF amplifier
    CHECK_THAT(cascade.Rows[0].Shares.Noise, WithinAbs(0.791796, SHARE_TOLERANCE));
    CHECK_THAT(cascade.Rows[1].Shares.Noise, WithinAbs(0.201017, SHARE_TOLERANCE));
    CHECK_THAT(cascade.Rows[2].Shares.Noise, WithinAbs(0.007188, SHARE_TOLERANCE));
    // Shares of 1/IIP3 = 141.6: 10, 31.6 and 100
    CHECK_THAT(cascade.Rows[0].Shares.Intercept, WithinAbs(0.070610, SHARE_TOLERANCE));
    CHECK_THAT(cascade.Rows[1].Shares.Intercept, WithinAbs(0.223289, SHARE_TOLERANCE));
    CHECK_THAT(cascade.Rows[2].Shares.Intercept, WithinAbs(0.706101, SHARE_TOLERANCE));
    CHECK(cascade.Rows[0].Shares.Compression == 0.0);
}

TEST_CASE("A loss ahead of the LNA adds its whole loss to the noise figure", "[rf_cascade]") {
    // The textbook case for keeping the LNA at the antenna: 3 dB of cable before a 1 dB LNA give 4 dB
    const std::array stages = {
        MakeLoss(3.0),
        MakeAmplifier(20.0, 1.0, {.PowerDbm = 0.0, .Reference = Core::PowerReference::INPUT}),
    };
    const Core::Cascade cascade = Compute(stages);
    CHECK_THAT(cascade.Rows[0].UpToStage.NoiseFigureDecibels, WithinAbs(3.0, DECIBEL_TOLERANCE));
    CHECK_THAT(cascade.Total.NoiseFigureDecibels, WithinAbs(4.0, DECIBEL_TOLERANCE));
    CHECK_THAT(cascade.Total.GainDecibels, WithinAbs(17.0, DECIBEL_TOLERANCE));
    // The loss raises the IIP3 of the chain by as much as it lowers the signal reaching the LNA
    REQUIRE(cascade.Total.InputInterceptDbm.has_value());
    CHECK_THAT(*cascade.Total.InputInterceptDbm, WithinAbs(3.0, DECIBEL_TOLERANCE));
    // The cable never compresses, so the LNA sets all the linearity
    CHECK(cascade.Rows[0].Shares.Intercept == 0.0);
    CHECK_THAT(cascade.Rows[1].Shares.Intercept, WithinAbs(1.0, SHARE_TOLERANCE));
}

TEST_CASE("One stage is its own cascade, with its P1dB referred to both ports", "[rf_cascade]") {
    Core::RfStage amplifier = MakeAmplifier(15.0, 1.5, {.PowerDbm = 30.0, .Reference = Core::PowerReference::OUTPUT});
    amplifier.CompressionPoint = Core::ReferredPower{.PowerDbm = 20.0, .Reference = Core::PowerReference::OUTPUT};
    const Core::Cascade cascade = Compute(std::array{amplifier});
    REQUIRE(cascade.Rows.size() == 1);
    CHECK_THAT(cascade.Total.NoiseFigureDecibels, WithinAbs(1.5, DECIBEL_TOLERANCE));
    REQUIRE(cascade.Total.InputInterceptDbm.has_value());
    REQUIRE(cascade.Total.OutputInterceptDbm.has_value());
    CHECK_THAT(*cascade.Total.InputInterceptDbm, WithinAbs(15.0, DECIBEL_TOLERANCE));
    CHECK_THAT(*cascade.Total.OutputInterceptDbm, WithinAbs(30.0, DECIBEL_TOLERANCE));
    // OP1dB = IP1dB + G - 1 dB, as the gain has dropped by 1 dB there
    REQUIRE(cascade.Total.InputCompressionDbm.has_value());
    REQUIRE(cascade.Total.OutputCompressionDbm.has_value());
    CHECK_THAT(*cascade.Total.InputCompressionDbm, WithinAbs(6.0, DECIBEL_TOLERANCE));
    CHECK_THAT(*cascade.Total.OutputCompressionDbm, WithinAbs(20.0, DECIBEL_TOLERANCE));
    CHECK_THAT(cascade.Rows[0].Shares.Noise, WithinAbs(1.0, SHARE_TOLERANCE));
    CHECK_THAT(cascade.Rows[0].Shares.Compression, WithinAbs(1.0, SHARE_TOLERANCE));
}

TEST_CASE("A chain with no stage is a plain connection", "[rf_cascade]") {
    const Core::Cascade cascade = Compute({});
    CHECK(cascade.Rows.empty());
    CHECK(cascade.Total.GainDecibels == 0.0);
    CHECK(cascade.Total.NoiseFigureDecibels == 0.0);
    CHECK_FALSE(cascade.Total.InputInterceptDbm.has_value());
    CHECK_FALSE(cascade.Total.InputCompressionDbm.has_value());
}

TEST_CASE("A passive loss ignores the noise figure and linearity it was given", "[rf_cascade]") {
    Core::RfStage filter = MakeLoss(2.0);
    filter.NoiseFigureDecibels = 10.0;
    filter.ThirdOrderIntercept = Core::ReferredPower{.PowerDbm = -20.0, .Reference = Core::PowerReference::INPUT};
    const std::expected<Core::ChainFigures, std::string> figures = Core::ComputeStageFigures(filter);
    REQUIRE(figures.has_value());
    CHECK(figures->NoiseFigureDecibels == 2.0);
    CHECK_FALSE(figures->InputInterceptDbm.has_value());
}

TEST_CASE("A stage no chain could have is refused, naming the stage", "[rf_cascade]") {
    SECTION("A noise figure below 0 dB") {
        const std::array stages = {
            RECEIVER[0],
            MakeAmplifier(10.0, -1.0, {.PowerDbm = 0.0, .Reference = Core::PowerReference::INPUT}),
        };
        const std::expected<Core::Cascade, std::string> cascade = Core::ComputeCascade(stages);
        REQUIRE_FALSE(cascade.has_value());
        CHECK_THAT(cascade.error(), ContainsSubstring("Stage 2 (Amplifier)"));
        CHECK_THAT(cascade.error(), ContainsSubstring("noise figure"));
    }
    SECTION("A passive loss with gain") {
        const std::array stages = {MakeLoss(-3.0)};
        const std::expected<Core::Cascade, std::string> cascade = Core::ComputeCascade(stages);
        REQUIRE_FALSE(cascade.has_value());
        CHECK_THAT(cascade.error(), ContainsSubstring("Stage 1 (Cable)"));
    }
}
