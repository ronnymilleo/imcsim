/**
 * @file    potentiometer.h
 * @brief   Single- and dual-gang potentiometers in the simulation model.
 */

#ifndef IMCSIM_POTENTIOMETER_H
#define IMCSIM_POTENTIOMETER_H

#include "circuit/components/component.h"
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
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
    W_TAPER,     ///< Symmetric S-curve (W-taper): f(0.25) = 0.10, f(0.5) = 0.50, f(0.75) = 0.90.
};

/**
 * @struct  PotentiometerBranch
 * @brief   One track half resistor inside a single- or dual-gang potentiometer.
 */
struct PotentiometerBranch {
    std::string_view Suffix; ///< Element suffix after "R-<name>", such as "a" or "2b".
    std::size_t FirstNode;   ///< Terminal index of this branch's first end.
    std::size_t SecondNode;  ///< Terminal index of this branch's second end.
    bool IsSecondTrack;      ///< False for end 1 to wiper, true for wiper to end 2.
};

/**
 * @class   Potentiometer
 * @brief   A single- or dual-gang resistor with a shared wiper that taps each track at the same position.
 * @details The value is the resistance between the two ends of each track. Terminal order is `(A, B, W)` for
 *          `POTENTIOMETER` and `(A1, A2, W1, B1, B2, W2)` for `DUAL_POTENTIOMETER`. The wiper position goes from 0,
 *          at end 1, to 1, at end 2, and is mapped through the selected taper law to split each track into two
 *          resistors.
 */
class Potentiometer : public Component {
public:
    explicit Potentiometer(ComponentType type = ComponentType::POTENTIOMETER);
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

// Classification and branch layout
bool IsPotentiometer(ComponentType type);
bool IsDualPotentiometer(ComponentType type);
std::span<const PotentiometerBranch> GetPotentiometerBranches(ComponentType type);

// Taper metadata and curve evaluation
const char *GetPotentiometerTaperName(PotentiometerTaper taper);
const char *GetPotentiometerTaperLabel(PotentiometerTaper taper);
std::optional<PotentiometerTaper> ParsePotentiometerTaper(std::string_view text);
double ComputeTaperFraction(double position, PotentiometerTaper taper);
double ComputeFirstTrackResistance(double total_resistance, double effective_fraction);

} // namespace Core

#endif // IMCSIM_POTENTIOMETER_H
