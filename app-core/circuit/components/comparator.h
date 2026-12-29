/**
 * @file    comparator.h
 * @brief   Analog voltage comparator (LM311 / LM393 / TLV3501) devices, simulated natively by Nodalys from a built-in
 *          catalog or custom parameters.
 */

#ifndef IMCSIM_COMPARATOR_H
#define IMCSIM_COMPARATOR_H

#include "circuit/components/component.h"
#include "circuit/components/modeled_component.h"
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace Core {

/**
 * @enum    ComparatorOutputStage
 * @brief   Output driver topology of an analog voltage comparator.
 */
enum class ComparatorOutputStage {
    OPEN_COLLECTOR, ///< Pulls `OUT` down to `VEE + NegativeHeadroom` when low; releases to high-Z leakage when high.
    PUSH_PULL,      ///< Drives `OUT` actively between `VEE + NegativeHeadroom` and `VDD - PositiveHeadroom`.
};

/**
 * @struct  ComparatorParameters
 * @brief   Electrical parameters for an analog voltage comparator (such as LM311 / LM393 / TLV3501).
 * @details Mirrors `Nodalys::ComparatorParameters` field-for-field so `Core` stays decoupled from the simulation
 *          engine.
 */
struct ComparatorParameters {
    ComparatorOutputStage OutputStage = ComparatorOutputStage::OPEN_COLLECTOR; ///< Active output stage topology.
    double OpenLoopGain = 200.0e3;             ///< Small-signal differential voltage gain at threshold, V/V.
    double InputResistance = 10.0e6;           ///< Differential input resistance between `IN+` and `IN-`, in Ohms.
    double SinkResistance = 10.0;              ///< On-state output resistance of the sink (and source) driver, in Ohms.
    double MaxSinkCurrent = 50.0e-3;           ///< Smooth current limit of the sink (and push-pull source), in Amperes.
    double PullUpLeakageResistance = 100.0e6;  ///< Off-state leakage resistance from `OUT` to `VEE`, in Ohms.
    double NegativeHeadroom = 0.2;             ///< Low-state saturation voltage above `VEE`, in Volts.
    double PositiveHeadroom = 0.2;             ///< High-state drop below `VDD` (push-pull stage), in Volts.
    double HysteresisVoltage = 0.0;            ///< Built-in input hysteresis band width, in Volts.
    double PropagationDelaySeconds = 165.0e-9; ///< First-order switching propagation delay, in seconds.
    double SupplyCurrent = 5.1e-3;             ///< Quiescent supply current from `VDD` to `VEE`, in Amperes.

    /**
     * @brief   Compares two ComparatorParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const ComparatorParameters &) const = default;
};

/**
 * @struct  ComparatorModel
 * @brief   A built-in datasheet-calibrated analog voltage comparator model.
 */
struct ComparatorModel {
    const char *Name;
    const char *Description;
    const char *SpiceName;
    ComparatorParameters Parameters;
    ComponentType Type;
};

inline constexpr const char *CUSTOM_COMPARATOR_MODEL_NAME = CUSTOM_MODEL_NAME;

/**
 * @class   Comparator
 * @brief   A five-terminal analog voltage comparator with `IN+`, `IN-`, `VDD`, `VEE`, and `OUT` terminals, in that
 *          order.
 * @details Stores the `OutputStage` independently so toggling between Open-collector and Push-pull preserves the
 *          selected built-in model (such as `LM311`) instead of forcing `Custom`. Only Nodalys simulates it natively;
 *          ngspice refuses it, and exported netlists show an instance of the descriptive `imcsim_comparator`
 *          subcircuit.
 */
class Comparator : public ModeledComponent<ComparatorModel, ComparatorParameters> {
public:
    Comparator();
    ~Comparator() override = default;

    // Copying
    std::unique_ptr<Component> Clone() const override;

    // Model selection
    void SetModel(const ComparatorModel &model);

    // Output stage
    [[nodiscard]] ComparatorOutputStage GetOutputStage() const;
    void SetOutputStage(ComparatorOutputStage stage);
    [[nodiscard]] ComparatorParameters GetEffectiveParameters() const;

    // Custom parameters
    static bool IsValidParameters(const ComparatorParameters &parameters);

private:
    ComparatorOutputStage m_OutputStage = ComparatorOutputStage::OPEN_COLLECTOR;
};

// Comparator devices
bool IsComparator(ComponentType type);
std::span<const ComparatorModel> GetComparatorModels();
const ComparatorModel *FindComparatorModel(ComponentType type, std::string_view name);

// Output stages
std::span<const ComparatorOutputStage> GetComparatorOutputStages();
const char *GetComparatorOutputStageName(ComparatorOutputStage stage);
const char *GetComparatorOutputStageLabel(ComparatorOutputStage stage);
[[nodiscard]] std::optional<ComparatorOutputStage> ParseComparatorOutputStage(std::string_view text);

// Netlist
const char *GetComparatorSubcircuitName();
std::string FormatComparatorSubcircuit();

} // namespace Core

#endif // IMCSIM_COMPARATOR_H
