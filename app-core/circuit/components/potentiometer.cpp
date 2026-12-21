/**
 * @file    potentiometer.cpp
 * @brief   A potentiometer in the simulation model.
 */

#include "circuit/components/potentiometer.h"

#include <algorithm>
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

} // namespace

/**
 * @brief   Creates a linear 10 kOhm potentiometer with its wiper in the middle.
 */
Potentiometer::Potentiometer() : Component(ComponentType::POTENTIOMETER, DEFAULT_RESISTANCE), m_Wiper(DEFAULT_WIPER) {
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
 * @return  0 with the wiper on terminal 1, 1 with it on terminal 2.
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
 * @brief   Returns the electrical fraction of the track after applying the taper law.
 * @return  Effective fraction between 0 and 1.
 */
double Potentiometer::GetEffectiveWiperFraction() const {
    return ComputeTaperFraction(m_Wiper, m_Taper);
}

/**
 * @brief   Returns the resistance of the track between terminal 1 and the wiper.
 * @return  The tapered share of the value up to the wiper, clamped so neither half reaches 0 Ohm and both sum to the
 *          total resistance.
 */
double Potentiometer::GetFirstTrackResistance() const {
    const double total = GetValue();
    const double min_track = std::min(MIN_TRACK_RESISTANCE, total * 0.5);
    return std::clamp(total * GetEffectiveWiperFraction(), min_track, total - min_track);
}

/**
 * @brief   Returns the resistance of the track between the wiper and terminal 2.
 * @return  The remainder of the total resistance past the wiper, never less than the end clamp.
 */
double Potentiometer::GetSecondTrackResistance() const {
    return GetValue() - GetFirstTrackResistance();
}

/**
 * @brief   Returns the stable identifier used in netlists and JSON files for a taper.
 * @param[in] taper  Taper curve to name.
 * @return  "linear", "log", or "reverse_log".
 */
const char *GetPotentiometerTaperName(const PotentiometerTaper taper) {
    switch (taper) {
    case PotentiometerTaper::LINEAR:
        return "linear";
    case PotentiometerTaper::LOGARITHMIC:
        return "log";
    case PotentiometerTaper::REVERSE_LOG:
        return "reverse_log";
    default:
        return "linear";
    }
}

/**
 * @brief   Returns the human-readable label for a taper curve shown in the UI.
 * @param[in] taper  Taper curve to label.
 * @return  "Linear (B)", "Logarithmic (A)", or "Reverse-log (C)".
 */
const char *GetPotentiometerTaperLabel(const PotentiometerTaper taper) {
    switch (taper) {
    case PotentiometerTaper::LINEAR:
        return "Linear (B)";
    case PotentiometerTaper::LOGARITHMIC:
        return "Logarithmic (A)";
    case PotentiometerTaper::REVERSE_LOG:
        return "Reverse-log (C)";
    default:
        return "Linear (B)";
    }
}

/**
 * @brief   Parses a serialized taper identifier into a PotentiometerTaper value.
 * @param[in] text  Serialized taper name ("linear", "log", or "reverse_log").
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
    default:
        return clamped;
    }
}

} // namespace Core
