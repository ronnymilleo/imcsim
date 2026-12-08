/**
 * @file    link_budget.cpp
 * @brief   The closed-form budget of a radio link: the power received, the noise floor, the SNR and the margin.
 */

#include "circuit/link_budget.h"

#include "circuit/decibels.h"
#include <cmath>
#include <numbers>
#include <optional>
#include <type_traits>
#include <utility>

namespace Core {

namespace {

/// Boltzmann's constant, in J/K.
constexpr double BOLTZMANN_CONSTANT = 1.380649e-23;
/// Speed of light in vacuum, in m/s.
constexpr double SPEED_OF_LIGHT = 299792458.0;
/// The reference of dBm, in watts.
constexpr double MILLIWATT = 1e-3;

/**
 * @brief   Checks the path for figures no link could have.
 * @return  Why the path cannot be used, or none when it can.
 */
std::optional<std::string> FindPathError(const PropagationPath &path) {
    return std::visit(
        [](const auto &shape) -> std::optional<std::string> {
            using Shape = std::decay_t<decltype(shape)>;
            if constexpr (std::is_same_v<Shape, FreeSpacePath>) {
                if (!(shape.Distance > 0.0) || !(shape.Frequency > 0.0)) {
                    return "The distance and the frequency must be above zero";
                }
            } else if (!std::isfinite(shape.LossDecibels)) {
                return "The path loss must be a number";
            }
            return std::nullopt;
        },
        path);
}

/**
 * @brief   Checks the receiver for figures no receiver could have.
 * @return  Why the receiver cannot be used, or none when it can.
 */
std::optional<std::string> FindReceiverError(const ReceiverSettings &receiver) {
    if (!(receiver.Bandwidth > 0.0)) {
        return "The bandwidth must be above zero";
    }
    if (!(receiver.SourceTemperature > 0.0)) {
        return "The source temperature must be above 0 K";
    }
    if (!(receiver.NoiseFigureDecibels >= 0.0)) {
        return "The noise figure cannot be below 0 dB";
    }
    return std::nullopt;
}

double ComputePathLossDecibels(const PropagationPath &path) {
    return std::visit(
        [](const auto &shape) {
            using Shape = std::decay_t<decltype(shape)>;
            if constexpr (std::is_same_v<Shape, FreeSpacePath>) {
                return ComputeFreeSpacePathLossDecibels(shape);
            } else {
                return shape.LossDecibels;
            }
        },
        path);
}

/**
 * @brief   The noise power in a bandwidth at a noise temperature, \f$kTB\f$, in dBm.
 */
double ComputeNoisePowerDbm(const double bandwidth, const double temperature) {
    return DecibelsFromPowerRatio(BOLTZMANN_CONSTANT * temperature * bandwidth / MILLIWATT);
}

} // namespace

/**
 * @brief   The loss between two isotropic antennas in free space, by Friis's transmission formula.
 * @param[in] path  Distance and frequency of the link.
 * @return  \f$20 \log_{10}(4 \pi d f / c)\f$, in dB; about 100 dB for 1 km at 2.4 GHz.
 * @note    It holds in the far field, many wavelengths away; closer than \f$\lambda / 4\pi\f$ it goes negative.
 */
double ComputeFreeSpacePathLossDecibels(const FreeSpacePath &path) {
    const double ratio = 4.0 * std::numbers::pi * path.Distance * path.Frequency / SPEED_OF_LIGHT;
    return DecibelsFromPowerRatio(ratio * ratio);
}

/**
 * @brief   Works out a link from the transmitter to the margin over the SNR the receiver needs.
 * @param[in] settings  The transmitter, the path and the receiver.
 * @return  The budget; the error says which setting no link could have.
 * @details The received power is \f$P_t + G_t - L + G_r\f$. The noise at the receiver input is that of the source at
 *          its temperature plus the receiver's own, \f$k B (T_s + (F - 1) T_0)\f$ with \f$T_0\f$ = 290 K, which is
 *          \f$kT_0B\f$ + NF when the source is at 290 K. The sensitivity is the noise floor plus the required SNR,
 *          and the margin the SNR above the required one.
 */
std::expected<LinkBudget, std::string> ComputeLinkBudget(const LinkSettings &settings) {
    if (std::optional<std::string> error = FindPathError(settings.Path)) {
        return std::unexpected(std::move(*error));
    }
    const ReceiverSettings &receiver = settings.Receiver;
    if (std::optional<std::string> error = FindReceiverError(receiver)) {
        return std::unexpected(std::move(*error));
    }
    const double radiated_power_dbm = settings.Transmitter.PowerDbm + settings.Transmitter.AntennaGainDbi;
    const double path_loss_decibels = ComputePathLossDecibels(settings.Path);
    const double received_power_dbm = radiated_power_dbm - path_loss_decibels + receiver.AntennaGainDbi;
    const double receiver_temperature =
        (PowerRatioFromDecibels(receiver.NoiseFigureDecibels) - 1.0) * STANDARD_NOISE_TEMPERATURE;
    const double noise_floor_dbm =
        ComputeNoisePowerDbm(receiver.Bandwidth, receiver.SourceTemperature + receiver_temperature);
    const double snr_decibels = received_power_dbm - noise_floor_dbm;
    return LinkBudget{.RadiatedPowerDbm = radiated_power_dbm,
                      .PathLossDecibels = path_loss_decibels,
                      .ReceivedPowerDbm = received_power_dbm,
                      .ThermalNoiseDbm = ComputeNoisePowerDbm(receiver.Bandwidth, receiver.SourceTemperature),
                      .NoiseFloorDbm = noise_floor_dbm,
                      .SnrDecibels = snr_decibels,
                      .SensitivityDbm = noise_floor_dbm + receiver.RequiredSnrDecibels,
                      .MarginDecibels = snr_decibels - receiver.RequiredSnrDecibels};
}

} // namespace Core
