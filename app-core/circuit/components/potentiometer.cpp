/**
 * @file    potentiometer.cpp
 * @brief   Single- and dual-gang potentiometers in the simulation model.
 */

#include "circuit/components/potentiometer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace Core {

namespace {

constexpr double DEFAULT_RESISTANCE = 10e3;
constexpr double DEFAULT_WIPER = 0.5;
/// The two halves of the track never get to 0 Ohm, which SPICE rejects, however close to an end the wiper is.
constexpr double MIN_TRACK_RESISTANCE = 1e-3;
/// Base of the smooth audio curve (81^0.5 - 1) / 80 = 0.10 (-20 dB at the midpoint).
constexpr double AUDIO_TAPER_BASE = 81.0;
constexpr double AUDIO_TAPER_DENOMINATOR = AUDIO_TAPER_BASE - 1.0;
/// Base of the symmetric S-curve: 0.5 * (16^(2 * 0.25) - 1) / 15 = 0.10 at 25% and 0.90 at 75%.
constexpr double W_TAPER_BASE = 16.0;
constexpr double W_TAPER_DENOMINATOR = W_TAPER_BASE - 1.0;

constexpr auto SINGLE_POTENTIOMETER_BRANCHES = std::to_array<PotentiometerBranch>({
    {.Suffix = "a", .FirstNode = 0, .SecondNode = 2, .IsSecondTrack = false},
    {.Suffix = "b", .FirstNode = 2, .SecondNode = 1, .IsSecondTrack = true},
});

constexpr auto DUAL_POTENTIOMETER_BRANCHES = std::to_array<PotentiometerBranch>({
    {.Suffix = "1a", .FirstNode = 0, .SecondNode = 2, .IsSecondTrack = false},
    {.Suffix = "1b", .FirstNode = 2, .SecondNode = 1, .IsSecondTrack = true},
    {.Suffix = "2a", .FirstNode = 3, .SecondNode = 5, .IsSecondTrack = false},
    {.Suffix = "2b", .FirstNode = 5, .SecondNode = 4, .IsSecondTrack = true},
});

/**
 * @brief   Evaluates the normalized exponential audio taper for a clamped position in [0, 1].
 */
double EvaluateAudioCurve(const double position) {
    if (position <= 0.0) {
        return 0.0;
    }
    if (position >= 1.0) {
        return 1.0;
    }
    return (std::pow(AUDIO_TAPER_BASE, position) - 1.0) / AUDIO_TAPER_DENOMINATOR;
}

/**
 * @brief   Evaluates the normalized C1-smooth symmetric S-curve (W-taper) for a clamped position in [0, 1].
 */
double EvaluateWTaperCurve(const double position) {
    if (position <= 0.0) {
        return 0.0;
    }
    if (position >= 1.0) {
        return 1.0;
    }
    if (position <= 0.5) {
        return 0.5 * (std::pow(W_TAPER_BASE, 2.0 * position) - 1.0) / W_TAPER_DENOMINATOR;
    }
    return 1.0 - 0.5 * (std::pow(W_TAPER_BASE, 2.0 * (1.0 - position)) - 1.0) / W_TAPER_DENOMINATOR;
}

} // namespace

/**
 * @brief   Creates a linear 10 kOhm single- or dual-gang potentiometer with its wiper in the middle.
 * @param[in] type  ComponentType::POTENTIOMETER or ComponentType::DUAL_POTENTIOMETER.
 */
Potentiometer::Potentiometer(const ComponentType type) : Component(type, DEFAULT_RESISTANCE), m_Wiper(DEFAULT_WIPER) {
}

/**
 * @brief   Copies the component with its name, value and settings.
 * @return  An independent component of the same kind.
 */
std::unique_ptr<Component> Potentiometer::Clone() const {
    return std::make_unique<Potentiometer>(*this);
}

/**
 * @brief   Returns the taper law mapping mechanical wiper position to track fraction.
 * @return  The active taper curve.
 */
PotentiometerTaper Potentiometer::GetTaper() const {
    return m_Taper;
}

/**
 * @brief   Sets the taper law mapping mechanical wiper position to track fraction.
 * @param[in] taper  New taper curve.
 */
void Potentiometer::SetTaper(const PotentiometerTaper taper) {
    m_Taper = taper;
}

/**
 * @brief   Returns where the wiper is.
 * @return  0 with the wiper on end 1, 1 with it on end 2.
 */
double Potentiometer::GetWiper() const {
    return m_Wiper;
}

/**
 * @brief   Moves the wiper.
 * @param[in] position  New position from 0 to 1; check it with IsValidWiper() first.
 */
void Potentiometer::SetWiper(const double position) {
    m_Wiper = position;
}

/**
 * @brief   Checks whether a wiper position is on the track.
 * @param[in] position  Candidate position.
 * @return  True from 0 to 1, both included.
 */
bool Potentiometer::IsValidWiper(const double position) {
    return position >= 0.0 && position <= 1.0;
}

/**
 * @brief   Returns the electrical fraction of each track after applying the taper law.
 * @return  Effective fraction between 0 and 1.
 */
double Potentiometer::GetEffectiveWiperFraction() const {
    return ComputeTaperFraction(m_Wiper, m_Taper);
}

/**
 * @brief   Returns the resistance of the first half of each track, between end 1 and the wiper.
 * @return  The tapered share of the value up to the wiper, clamped so neither half reaches 0 Ohm and both sum to the
 *          total resistance.
 */
double Potentiometer::GetFirstTrackResistance() const {
    return ComputeFirstTrackResistance(GetValue(), GetEffectiveWiperFraction());
}

/**
 * @brief   Returns the resistance of the second half of each track, between the wiper and end 2.
 * @return  The remainder of the total resistance past the wiper, never less than the end clamp.
 */
double Potentiometer::GetSecondTrackResistance() const {
    return GetValue() - GetFirstTrackResistance();
}

/**
 * @brief   Tells whether a kind of component is a Potentiometer, so it can be cast to one.
 * @param[in] type  Kind of component.
 * @return  True for single- and dual-gang potentiometers.
 */
bool IsPotentiometer(const ComponentType type) {
    return type == ComponentType::POTENTIOMETER || type == ComponentType::DUAL_POTENTIOMETER;
}

/**
 * @brief   Tells whether a kind of component is a dual-gang potentiometer.
 * @param[in] type  Kind of component.
 * @return  True only for ComponentType::DUAL_POTENTIOMETER.
 */
bool IsDualPotentiometer(const ComponentType type) {
    return type == ComponentType::DUAL_POTENTIOMETER;
}

/**
 * @brief   Lists the track resistor branches of a single- or dual-gang potentiometer in terminal order.
 * @param[in] type  Kind of component.
 * @return  Two branches (`a`, `b`) for a single potentiometer, four (`1a`, `1b`, `2a`, `2b`) for a dual-gang
 *          potentiometer, or an empty span otherwise.
 */
std::span<const PotentiometerBranch> GetPotentiometerBranches(const ComponentType type) {
    if (type == ComponentType::POTENTIOMETER) {
        return SINGLE_POTENTIOMETER_BRANCHES;
    }
    if (type == ComponentType::DUAL_POTENTIOMETER) {
        return DUAL_POTENTIOMETER_BRANCHES;
    }
    return {};
}

/**
 * @brief   Returns the stable identifier used in netlists and JSON files for a taper.
 * @param[in] taper  Taper curve to name.
 * @return  "linear", "log", "reverse_log", or "w_taper".
 */
const char *GetPotentiometerTaperName(const PotentiometerTaper taper) {
    switch (taper) {
    case PotentiometerTaper::LINEAR:
        return "linear";
    case PotentiometerTaper::LOGARITHMIC:
        return "log";
    case PotentiometerTaper::REVERSE_LOG:
        return "reverse_log";
    case PotentiometerTaper::W_TAPER:
        return "w_taper";
    default:
        return "linear";
    }
}

/**
 * @brief   Returns the human-readable label for a taper curve shown in the UI.
 * @param[in] taper  Taper curve to label.
 * @return  "Linear (B)", "Logarithmic (A)", "Reverse-log (C)", or "S-curve (W)".
 */
const char *GetPotentiometerTaperLabel(const PotentiometerTaper taper) {
    switch (taper) {
    case PotentiometerTaper::LINEAR:
        return "Linear (B)";
    case PotentiometerTaper::LOGARITHMIC:
        return "Logarithmic (A)";
    case PotentiometerTaper::REVERSE_LOG:
        return "Reverse-log (C)";
    case PotentiometerTaper::W_TAPER:
        return "S-curve (W)";
    default:
        return "Linear (B)";
    }
}

/**
 * @brief   Parses a serialized taper identifier into a PotentiometerTaper value.
 * @param[in] text  Serialized taper name ("linear", "log", "reverse_log", or "w_taper").
 * @return  The matching taper, or std::nullopt when the text is unrecognized.
 */
std::optional<PotentiometerTaper> ParsePotentiometerTaper(const std::string_view text) {
    if (text == "linear") {
        return PotentiometerTaper::LINEAR;
    }
    if (text == "log") {
        return PotentiometerTaper::LOGARITHMIC;
    }
    if (text == "reverse_log") {
        return PotentiometerTaper::REVERSE_LOG;
    }
    if (text == "w_taper") {
        return PotentiometerTaper::W_TAPER;
    }
    return std::nullopt;
}

/**
 * @brief   Maps a mechanical wiper position to the electrical track resistance fraction.
 * @param[in] position  Mechanical wiper position, clamped to [0, 1].
 * @param[in] taper     Taper law to evaluate.
 * @return  Strictly monotonic fraction in [0, 1] with exact endpoints 0 and 1.
 */
double ComputeTaperFraction(const double position, const PotentiometerTaper taper) {
    const double clamped = std::clamp(position, 0.0, 1.0);
    switch (taper) {
    case PotentiometerTaper::LINEAR:
        return clamped;
    case PotentiometerTaper::LOGARITHMIC:
        return EvaluateAudioCurve(clamped);
    case PotentiometerTaper::REVERSE_LOG:
        return 1.0 - EvaluateAudioCurve(1.0 - clamped);
    case PotentiometerTaper::W_TAPER:
        return EvaluateWTaperCurve(clamped);
    default:
        return clamped;
    }
}

/**
 * @brief   Computes the clamped first track half resistance for a given total resistance and taper fraction.
 * @param[in] total_resistance    Total end-to-end resistance in ohms.
 * @param[in] effective_fraction  Tapered wiper fraction in [0, 1].
 * @return  First half resistance clamped so neither half reaches 0 Ohm and both sum to total_resistance.
 */
double ComputeFirstTrackResistance(const double total_resistance, const double effective_fraction) {
    const double min_track = std::min(MIN_TRACK_RESISTANCE, total_resistance * 0.5);
    return std::clamp(total_resistance * effective_fraction, min_track, total_resistance - min_track);
}

} // namespace Core
