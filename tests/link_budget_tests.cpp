/**
 * @file    link_budget_tests.cpp
 * @brief   Tests for the closed-form budget of a radio link against hand-worked textbook values.
 */

#include "circuit/link_budget.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cmath>
#include <expected>
#include <string>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;

namespace {

/// Decibel figures are compared to a thousandth of a dB.
constexpr double DECIBEL_TOLERANCE = 1e-3;
/// kT0 in a 1 Hz band, the -174 dBm/Hz every link budget starts from.
constexpr double THERMAL_NOISE_DENSITY_DBM = -173.975;

Core::LinkBudget Compute(const Core::LinkSettings &settings) {
    const std::expected<Core::LinkBudget, std::string> budget = Core::ComputeLinkBudget(settings);
    REQUIRE(budget.has_value());
    return *budget;
}

} // namespace

TEST_CASE("Free space loses 100 dB over 1 km at 2.4 GHz and 6 dB more for each doubling of distance", "[link_budget]") {
    // 20 log10(4 pi d f / c), or 32.45 + 20 log10(f in MHz) + 20 log10(d in km)
    CHECK_THAT(Core::ComputeFreeSpacePathLossDecibels({.Distance = 1000.0, .Frequency = 2.4e9}),
               WithinAbs(100.052, DECIBEL_TOLERANCE));
    CHECK_THAT(Core::ComputeFreeSpacePathLossDecibels({.Distance = 2000.0, .Frequency = 2.4e9}),
               WithinAbs(100.052 + 20.0 * std::log10(2.0), DECIBEL_TOLERANCE));
}

TEST_CASE("A link at 290 K has a noise floor of kTB plus the noise figure, and the SNR left over sets the margin",
          "[link_budget]") {
    const Core::LinkSettings settings{
        .Transmitter = {.PowerDbm = 20.0, .AntennaGainDbi = 3.0},
        .Path = Core::FreeSpacePath{.Distance = 1000.0, .Frequency = 2.4e9},
        .Receiver = {.AntennaGainDbi = 2.0,
                     .NoiseFigureDecibels = 3.0,
                     .Bandwidth = 1e6,
                     .SourceTemperature = Core::STANDARD_NOISE_TEMPERATURE,
                     .RequiredSnrDecibels = 10.0},
    };
    const Core::LinkBudget budget = Compute(settings);
    CHECK_THAT(budget.RadiatedPowerDbm, WithinAbs(23.0, DECIBEL_TOLERANCE));
    CHECK_THAT(budget.PathLossDecibels, WithinAbs(100.052, DECIBEL_TOLERANCE));
    // 23 dBm EIRP - 100.05 dB + 2 dBi
    CHECK_THAT(budget.ReceivedPowerDbm, WithinAbs(-75.052, DECIBEL_TOLERANCE));
    // -174 dBm/Hz + 60 dB for 1 MHz, then + 3 dB of noise figure
    CHECK_THAT(budget.ThermalNoiseDbm, WithinAbs(THERMAL_NOISE_DENSITY_DBM + 60.0, DECIBEL_TOLERANCE));
    CHECK_THAT(budget.NoiseFloorDbm, WithinAbs(THERMAL_NOISE_DENSITY_DBM + 63.0, DECIBEL_TOLERANCE));
    CHECK_THAT(budget.SnrDecibels, WithinAbs(35.923, DECIBEL_TOLERANCE));
    CHECK_THAT(budget.SensitivityDbm, WithinAbs(THERMAL_NOISE_DENSITY_DBM + 73.0, DECIBEL_TOLERANCE));
    CHECK_THAT(budget.MarginDecibels, WithinAbs(25.923, DECIBEL_TOLERANCE));
}

TEST_CASE("A cold antenna lowers the noise floor, and a noiseless receiver leaves only its kTB", "[link_budget]") {
    // An antenna that looks at the sky at 50 K, 7.6 dB colder than 290 K
    Core::LinkSettings settings{.Transmitter = {},
                                .Path = Core::GivenPathLoss{.LossDecibels = 120.0},
                                .Receiver = {.AntennaGainDbi = 0.0,
                                             .NoiseFigureDecibels = 0.0,
                                             .Bandwidth = 1.0,
                                             .SourceTemperature = 50.0,
                                             .RequiredSnrDecibels = 0.0}};
    const Core::LinkBudget noiseless = Compute(settings);
    const double cold_noise_dbm = THERMAL_NOISE_DENSITY_DBM + 10.0 * std::log10(50.0 / 290.0);
    CHECK_THAT(noiseless.ThermalNoiseDbm, WithinAbs(cold_noise_dbm, DECIBEL_TOLERANCE));
    CHECK_THAT(noiseless.NoiseFloorDbm, WithinAbs(cold_noise_dbm, DECIBEL_TOLERANCE));
    CHECK_THAT(noiseless.PathLossDecibels, WithinAbs(120.0, DECIBEL_TOLERANCE));
    // A 3 dB receiver adds 290 K of its own: 340 K in all, not kTB + 3 dB
    settings.Receiver.NoiseFigureDecibels = 10.0 * std::log10(2.0);
    const Core::LinkBudget noisy = Compute(settings);
    CHECK_THAT(noisy.NoiseFloorDbm,
               WithinAbs(THERMAL_NOISE_DENSITY_DBM + 10.0 * std::log10(340.0 / 290.0), DECIBEL_TOLERANCE));
}

TEST_CASE("A link with a setting no link could have is refused with the reason", "[link_budget]") {
    Core::LinkSettings settings;
    SECTION("A distance of zero") {
        settings.Path = Core::FreeSpacePath{.Distance = 0.0, .Frequency = 1e9};
        const std::expected<Core::LinkBudget, std::string> budget = Core::ComputeLinkBudget(settings);
        REQUIRE_FALSE(budget.has_value());
        CHECK_THAT(budget.error(), ContainsSubstring("distance"));
    }
    SECTION("A bandwidth of zero") {
        settings.Receiver.Bandwidth = 0.0;
        const std::expected<Core::LinkBudget, std::string> budget = Core::ComputeLinkBudget(settings);
        REQUIRE_FALSE(budget.has_value());
        CHECK_THAT(budget.error(), ContainsSubstring("bandwidth"));
    }
}
