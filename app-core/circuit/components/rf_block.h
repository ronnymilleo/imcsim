/**
 * @file    rf_block.h
 * @brief   Behavioral RF IC block with editable datasheet fields and RF stage presets.
 */

#ifndef IMCSIM_RF_BLOCK_H
#define IMCSIM_RF_BLOCK_H

#include "circuit/components/component.h"
#include <memory>
#include <optional>
#include <span>
#include <string_view>

namespace Core {

/**
 * @struct  RfBlockParameters
 * @brief   Datasheet specifications of a unilateral three-terminal RF IC block (`IN`, `OUT`, `REF`).
 * @details Models matched port impedances (\f$Z_{\text{in}}\f$, \f$Z_{\text{out}}\f$), matched power gain, two-port
 *          noise figure at 290 K, and optional input \f$P_{1\text{dB}}\f$ and \f$\text{IIP}_3\f$ compression limits.
 *          Local oscillator phase noise and DC supply current are carried for system-level RF chain budgets.
 */
struct RfBlockParameters {
    double GainDecibels = 15.0;
    double NoiseFigureDecibels = 3.0;
    std::optional<double> InputP1dBDbm = -10.0;
    std::optional<double> InputIip3Dbm = 0.0;
    double InputImpedanceOhms = 50.0;
    double OutputImpedanceOhms = 50.0;
    std::optional<double> LoPhaseNoiseDbcHz;
    double LoPhaseNoiseOffsetHz = 1e6;
    double SupplyCurrentAmps = 0.02;

    /**
     * @brief   Compares two RfBlockParameters values for equality.
     * @return  True when every field matches.
     */
    bool operator==(const RfBlockParameters &) const = default;
};

/**
 * @struct  RfBlockPreset
 * @brief   A ready-made RF IC datasheet preset (such as an LNA, driver, PA, or mixer).
 */
struct RfBlockPreset {
    const char *Name;
    const char *Description;
    RfBlockParameters Parameters;
};

/**
 * @class   RfBlock
 * @brief   Three-terminal behavioral RF IC block (`IN`, `OUT`, `REF`).
 */
class RfBlock : public Component {
public:
    RfBlock();
    ~RfBlock() override = default;

    std::unique_ptr<Component> Clone() const override;

    const RfBlockParameters &GetParameters() const;
    void SetParameters(const RfBlockParameters &parameters);
    static bool IsValidParameters(const RfBlockParameters &parameters);

private:
    RfBlockParameters m_Parameters;
};

// Presets
std::span<const RfBlockPreset> GetRfBlockPresets();
const RfBlockPreset *FindRfBlockPreset(std::string_view name);
const RfBlockPreset *MatchRfBlockPreset(const RfBlockParameters &parameters);

} // namespace Core

#endif // IMCSIM_RF_BLOCK_H
