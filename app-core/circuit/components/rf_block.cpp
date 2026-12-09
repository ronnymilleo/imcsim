/**
 * @file    rf_block.cpp
 * @brief   Behavioral RF IC block with editable datasheet fields and RF stage presets.
 */

#include "circuit/components/rf_block.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace Core {

namespace {

constexpr auto RF_BLOCK_PRESETS = std::to_array<RfBlockPreset>({
    {
        .Name = "LNA",
        .Description = "Low-noise front-end amplifier (18 dB gain, 1.2 dB NF)",
        .Parameters =
            {
                .GainDecibels = 18.0,
                .NoiseFigureDecibels = 1.2,
                .InputP1dBDbm = -12.0,
                .InputIip3Dbm = -2.0,
                .InputImpedanceOhms = 50.0,
                .OutputImpedanceOhms = 50.0,
                .LoPhaseNoiseDbcHz = std::nullopt,
                .LoPhaseNoiseOffsetHz = 1e6,
                .SupplyCurrentAmps = 0.015,
            },
    },
    {
        .Name = "Wideband Driver",
        .Description = "Linear wideband gain block (15 dB gain, +5 dBm IP1dB)",
        .Parameters =
            {
                .GainDecibels = 15.0,
                .NoiseFigureDecibels = 4.0,
                .InputP1dBDbm = 5.0,
                .InputIip3Dbm = 16.0,
                .InputImpedanceOhms = 50.0,
                .OutputImpedanceOhms = 50.0,
                .LoPhaseNoiseDbcHz = std::nullopt,
                .LoPhaseNoiseOffsetHz = 1e6,
                .SupplyCurrentAmps = 0.06,
            },
    },
    {
        .Name = "Power Amplifier",
        .Description = "High-linearity output stage (20 dB gain, +12 dBm IP1dB)",
        .Parameters =
            {
                .GainDecibels = 20.0,
                .NoiseFigureDecibels = 5.0,
                .InputP1dBDbm = 12.0,
                .InputIip3Dbm = 22.0,
                .InputImpedanceOhms = 50.0,
                .OutputImpedanceOhms = 50.0,
                .LoPhaseNoiseDbcHz = std::nullopt,
                .LoPhaseNoiseOffsetHz = 1e6,
                .SupplyCurrentAmps = 0.25,
            },
    },
    {
        .Name = "Mixer",
        .Description = "Active frequency-converting stage with LO phase noise",
        .Parameters =
            {
                .GainDecibels = 8.0,
                .NoiseFigureDecibels = 9.0,
                .InputP1dBDbm = -5.0,
                .InputIip3Dbm = 6.0,
                .InputImpedanceOhms = 50.0,
                .OutputImpedanceOhms = 50.0,
                .LoPhaseNoiseDbcHz = -115.0,
                .LoPhaseNoiseOffsetHz = 1e6,
                .SupplyCurrentAmps = 0.045,
            },
    },
});

bool IsFinitePositive(const double value) {
    return std::isfinite(value) && value > 0.0;
}

bool IsFiniteNonNegative(const double value) {
    return std::isfinite(value) && value >= 0.0;
}

bool IsValidDecibels(const double decibels) {
    return std::isfinite(decibels) && std::isfinite(std::pow(10.0, decibels / 10.0));
}

bool IsValidOptionalDecibels(const std::optional<double> &decibels) {
    return !decibels || IsValidDecibels(*decibels);
}

bool IsValidGainAndPorts(const RfBlockParameters &parameters) {
    return IsValidDecibels(parameters.GainDecibels) && IsFiniteNonNegative(parameters.NoiseFigureDecibels)
        && IsValidDecibels(parameters.NoiseFigureDecibels) && IsFinitePositive(parameters.InputImpedanceOhms)
        && IsFinitePositive(parameters.OutputImpedanceOhms);
}

bool IsValidLinearityAndBias(const RfBlockParameters &parameters) {
    const bool valid_lo = !parameters.LoPhaseNoiseDbcHz || std::isfinite(*parameters.LoPhaseNoiseDbcHz);
    return IsValidOptionalDecibels(parameters.InputP1dBDbm) && IsValidOptionalDecibels(parameters.InputIip3Dbm)
        && valid_lo && IsFinitePositive(parameters.LoPhaseNoiseOffsetHz)
        && IsFiniteNonNegative(parameters.SupplyCurrentAmps);
}

} // namespace

/**
 * @brief   Creates an RF IC block with default datasheet parameters (15 dB gain, 3 dB NF, 50 Ohm ports).
 */
RfBlock::RfBlock() : Component(ComponentType::RF_BLOCK, 0.0) {
}

/**
 * @brief   Copies the RF IC block with its name and datasheet parameters.
 * @return  An independent component of the same kind.
 */
std::unique_ptr<Component> RfBlock::Clone() const {
    return std::make_unique<RfBlock>(*this);
}

/**
 * @brief   Returns the datasheet parameters of the RF IC block.
 * @return  Gain, noise figure, compression, port impedances, LO phase noise, and supply current.
 */
const RfBlockParameters &RfBlock::GetParameters() const {
    return m_Parameters;
}

/**
 * @brief   Updates the datasheet parameters when they pass validation.
 * @param[in] parameters  Candidate parameters; check with IsValidParameters() first.
 */
void RfBlock::SetParameters(const RfBlockParameters &parameters) {
    if (IsValidParameters(parameters)) {
        m_Parameters = parameters;
    }
}

/**
 * @brief   Checks whether a set of RF IC block parameters can be simulated.
 * @param[in] parameters  Candidate datasheet parameters.
 * @return  True when impedances and LO offset are positive, NF and supply current are non-negative, and every active
 *          figure is finite without overflowing power conversions.
 */
bool RfBlock::IsValidParameters(const RfBlockParameters &parameters) {
    return IsValidGainAndPorts(parameters) && IsValidLinearityAndBias(parameters);
}

/**
 * @brief   Lists the built-in RF IC block presets.
 * @return  Read-only span of LNA, Wideband Driver, Power Amplifier, and Mixer presets.
 */
std::span<const RfBlockPreset> GetRfBlockPresets() {
    return RF_BLOCK_PRESETS;
}

/**
 * @brief   Finds a built-in RF IC block preset by exact name.
 * @param[in] name  Preset name to look up.
 * @return  Matching preset, or null when not found.
 */
const RfBlockPreset *FindRfBlockPreset(const std::string_view name) {
    const auto found = std::ranges::find(RF_BLOCK_PRESETS, name, &RfBlockPreset::Name);
    return found != RF_BLOCK_PRESETS.end() ? &*found : nullptr;
}

/**
 * @brief   Finds the built-in preset whose parameters match `parameters`, if any.
 * @param[in] parameters  Parameter set to compare.
 * @return  Matching preset, or null when the parameters were edited to custom values.
 */
const RfBlockPreset *MatchRfBlockPreset(const RfBlockParameters &parameters) {
    const auto found = std::ranges::find(RF_BLOCK_PRESETS, parameters, &RfBlockPreset::Parameters);
    return found != RF_BLOCK_PRESETS.end() ? &*found : nullptr;
}

} // namespace Core
