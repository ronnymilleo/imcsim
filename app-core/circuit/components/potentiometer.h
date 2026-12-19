/**
 * @file    potentiometer.h
 * @brief   A potentiometer in the simulation model.
 */

#ifndef IMCSIM_POTENTIOMETER_H
#define IMCSIM_POTENTIOMETER_H

#include "circuit/components/component.h"
#include <memory>
#include <optional>
#include <string_view>

namespace Core {

/**
 * @enum    PotentiometerTaper
 * @brief   Relationship between mechanical wiper position and track resistance ratio.
 */
enum class PotentiometerTaper {
    LINEAR,      ///< Proportional resistance change (B-taper): f(0.5) = 0.50.
    LOGARITHMIC, ///< Exponential audio curve (A-taper): f(0.5) = 0.10 (-20 dB).
    REVERSE_LOG, ///< Mirrored audio curve (C-taper): f(0.5) = 0.90.
};

/**
 * @class   Potentiometer
 * @brief   A resistor with a wiper that taps it at any point.
 * @details The value is the resistance between the two ends, terminals 1 and 2; the wiper is terminal 3. The wiper
 *          position goes from 0, at terminal 1, to 1, at terminal 2, and is mapped through the selected taper law to
 *          split the value into two resistors.
 */
class Potentiometer : public Component {
public:
    Potentiometer();
    ~Potentiometer() override = default;

    std::unique_ptr<Component> Clone() const override;

    PotentiometerTaper GetTaper() const;
    void SetTaper(PotentiometerTaper taper);
    double GetWiper() const;
    void SetWiper(double position);
    static bool IsValidWiper(double position);
    double GetEffectiveWiperFraction() const;
    double GetFirstTrackResistance() const;
    double GetSecondTrackResistance() const;

private:
    double m_Wiper;
    PotentiometerTaper m_Taper = PotentiometerTaper::LINEAR;
};

// Taper metadata and curve evaluation
const char *GetPotentiometerTaperName(PotentiometerTaper taper);
const char *GetPotentiometerTaperLabel(PotentiometerTaper taper);
std::optional<PotentiometerTaper> ParsePotentiometerTaper(std::string_view text);
double ComputeTaperFraction(double position, PotentiometerTaper taper);

} // namespace Core

#endif // IMCSIM_POTENTIOMETER_H
