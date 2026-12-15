/**
 * @file    op_amp.h
 * @brief   Operational amplifiers: an ideal one with a gain-bandwidth product, and Boyle macromodels of real parts.
 */

#ifndef IMCSIM_OP_AMP_H
#define IMCSIM_OP_AMP_H

#include "circuit/components/component.h"
#include "circuit/components/model_choice.h"
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Core {

/**
 * @enum    OpAmpInputStage
 * @brief   The transistors of the input pair of a macromodel op-amp.
 * @details An NPN pair, as in the uA741, needs its inputs some way above the negative supply. A PNP pair, as in the
 *          LM358, takes inputs down to the negative supply. A P-channel JFET pair, as in the TL072, draws a bias
 *          current of picoamperes.
 */
enum class OpAmpInputStage {
    NPN,
    PNP,
    JFET,
};

/**
 * @struct  OpAmpParameters
 * @brief   Datasheet specifications of an op-amp, from which its Boyle macromodel is built.
 * @details Headrooms are how close the output gets to each supply pin. The supply current is the quiescent
 *          current the part draws from its supply pins. The input offset voltage adds to the non-inverting input, so
 *          a positive one drives the output up when both inputs are at the same voltage.
 */
struct OpAmpParameters {
    OpAmpInputStage InputStage = OpAmpInputStage::NPN;
    double OpenLoopGainDecibels = 106.0;
    double GainBandwidth = 1e6;
    double SlewRate = 0.5; ///< Volts per microsecond, as datasheets give it.
    double PhaseMarginDegrees = 60.0;
    double InputBiasCurrent = 80e-9;
    double CommonModeRejectionDecibels = 90.0;
    double OutputResistance = 75.0;
    double ShortCircuitCurrent = 25e-3;
    double PositiveHeadroom = 1.0;
    double NegativeHeadroom = 1.0;
    double SupplyCurrent = 1.7e-3;
    double InputOffsetVoltage = 0.0;
};

/**
 * @struct  OpAmpModel
 * @brief   A ready op-amp model: the ideal amplifier, or a real part built as a Boyle macromodel.
 * @details Name identifies the model in files and in the editor; SpiceName names its subcircuit. The ideal model
 *          only uses the gain-bandwidth product each op-amp sets for itself; its parameters are where a custom
 *          op-amp starts from.
 */
struct OpAmpModel {
    const char *Name;
    const char *Description;
    const char *SpiceName;
    bool Ideal;
    OpAmpParameters Parameters;
};

inline constexpr const char *CUSTOM_OP_AMP_MODEL_NAME = CUSTOM_MODEL_NAME;

/**
 * @class   OpAmp
 * @brief   An operational amplifier with output, non-inverting input (+), inverting input (-), V+ and V- terminals,
 *          in that order.
 * @details It starts ideal: no input current, no output resistance, 100 dB of gain rolling off at a gain-bandwidth
 *          product of its own, and an output that saturates within about 10 mV of its supply pins, which only carry
 *          a small clamp current. A ready model or custom specifications instead make it a Boyle macromodel, with
 *          slew rate, input bias current, output resistance, current limit, an output swing short of the supplies
 *          and a supply current. It has no numeric value.
 */
class OpAmp : public Component {
public:
    OpAmp();
    ~OpAmp() override = default;

    // Copying
    std::unique_ptr<Component> Clone() const override;

    // Ready model
    const OpAmpModel *GetModel() const;
    void SetModel(const OpAmpModel &model);
    bool IsIdeal() const;
    double GetIdealBandwidth() const;
    void SetIdealBandwidth(double bandwidth);

    // Custom parameters
    bool IsCustom() const;
    void SetCustom();
    void SetCustomParameters(const OpAmpParameters &parameters);
    static bool IsValidParameters(const OpAmpParameters &parameters);

    // Simulation
    const OpAmpParameters &GetParameters() const;
    const char *GetModelName() const;
    std::string GetSpiceModelName() const;

    // Fidelity
    ComponentFidelity GetFidelity() const override;
    void SetFidelity(ComponentFidelity fidelity) override;

private:
    ModelChoice<OpAmpModel, OpAmpParameters> m_Choice;
    /// Last real model or custom specifications selected, restored when switching from Ideal back to Real.
    ModelChoice<OpAmpModel, OpAmpParameters> m_LastRealChoice;
    double m_IdealBandwidth;
};

// Models
std::span<const OpAmpModel> GetOpAmpModels(ComponentType type);
const OpAmpModel *FindOpAmpModel(ComponentType type, std::string_view name);
bool IsValidIdealBandwidth(double bandwidth);

// Input stages
std::span<const OpAmpInputStage> GetOpAmpInputStages();
const char *GetOpAmpInputStageName(OpAmpInputStage stage);
std::optional<OpAmpInputStage> FindOpAmpInputStage(std::string_view name);

// Netlist
std::string FormatIdealOpAmp(const OpAmp &op_amp, const std::vector<int> &nodes, int internal_node);
std::string FormatIdealOpAmpModel();
const char *GetIdealOpAmpModelName();
std::string FormatOpAmpSubcircuit(std::string_view name, const OpAmpParameters &parameters);

} // namespace Core

#endif // IMCSIM_OP_AMP_H
