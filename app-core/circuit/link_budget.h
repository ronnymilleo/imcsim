/**
 * @file    link_budget.h
 * @brief   The closed-form budget of a radio link: the power received, the noise floor, the SNR and the margin.
 */

#ifndef IMCSIM_LINK_BUDGET_H
#define IMCSIM_LINK_BUDGET_H

#include <expected>
#include <string>
#include <variant>

namespace Core {

/// The standard noise temperature noise figures are defined at, in kelvin.
constexpr double STANDARD_NOISE_TEMPERATURE = 290.0;

/**
 * @struct  TransmitterSettings
 * @brief   What leaves the transmitting antenna.
 */
struct TransmitterSettings {
    double PowerDbm = 20.0;      ///< Power delivered to the antenna.
    double AntennaGainDbi = 0.0; ///< Gain of the antenna over an isotropic one.
};

/**
 * @struct  FreeSpacePath
 * @brief   A line of sight with nothing in the way, whose loss follows from the distance and the frequency.
 */
struct FreeSpacePath {
    double Distance = 1000.0; ///< Distance between the antennas, in meters.
    double Frequency = 2.4e9; ///< Carrier frequency, in Hz.
};

/**
 * @struct  GivenPathLoss
 * @brief   A path whose loss is known, from a measurement or a propagation model.
 */
struct GivenPathLoss {
    double LossDecibels = 100.0;
};

/// The path between the antennas, either way its loss is found.
using PropagationPath = std::variant<FreeSpacePath, GivenPathLoss>;

/**
 * @struct  ReceiverSettings
 * @brief   The receiving antenna and the receiver behind it.
 */
struct ReceiverSettings {
    double AntennaGainDbi = 0.0;      ///< Gain of the antenna over an isotropic one.
    double NoiseFigureDecibels = 3.0; ///< Noise figure of the receiver, such as that of its RF chain.
    double Bandwidth = 1e6;           ///< Noise bandwidth, in Hz.
    /// Noise temperature of the source the receiver sees, the antenna, in kelvin.
    double SourceTemperature = STANDARD_NOISE_TEMPERATURE;
    double RequiredSnrDecibels = 10.0; ///< SNR the demodulator needs.
};

/**
 * @struct  LinkSettings
 * @brief   Everything a link budget is worked out from, one struct per end of the link and one for the path.
 */
struct LinkSettings {
    TransmitterSettings Transmitter;
    PropagationPath Path = FreeSpacePath{};
    ReceiverSettings Receiver;
};

/**
 * @struct  LinkBudget
 * @brief   The figures of a link, from the power radiated to the margin left over the required SNR.
 */
struct LinkBudget {
    double RadiatedPowerDbm = 0.0; ///< EIRP, the transmitted power plus the antenna gain.
    double PathLossDecibels = 0.0;
    double ReceivedPowerDbm = 0.0; ///< At the receiver input, after the receiving antenna.
    double ThermalNoiseDbm = 0.0;  ///< kTB of the source temperature.
    double NoiseFloorDbm = 0.0;    ///< The noise at the receiver input, the source's and the receiver's own.
    double SnrDecibels = 0.0;
    double SensitivityDbm = 0.0; ///< The weakest signal that still gives the required SNR.
    double MarginDecibels = 0.0; ///< SNR above the required one; negative when the link fails.
};

// Figures
double ComputeFreeSpacePathLossDecibels(const FreeSpacePath &path);
[[nodiscard]] std::expected<LinkBudget, std::string> ComputeLinkBudget(const LinkSettings &settings);

} // namespace Core

#endif // IMCSIM_LINK_BUDGET_H
