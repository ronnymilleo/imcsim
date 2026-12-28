/**
 * @file    comparator.cpp
 * @brief   Analog voltage comparator (LM311 / LM393 / TLV3501) devices, simulated natively by Nodalys from a built-in
 *          catalog or custom parameters.
 */

#include "circuit/components/comparator.h"

#include "circuit/components/model_catalog.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace Core {

namespace {

constexpr std::array COMPARATOR_OUTPUT_STAGES = {
    ComparatorOutputStage::OPEN_COLLECTOR,
    ComparatorOutputStage::PUSH_PULL,
};

bool IsPositive(const double value) {
    return std::isfinite(value) && value > 0.0;
}

bool IsNonNegative(const double value) {
    return std::isfinite(value) && value >= 0.0;
}

bool IsKnownOutputStage(const ComparatorOutputStage stage) {
    return stage == ComparatorOutputStage::OPEN_COLLECTOR || stage == ComparatorOutputStage::PUSH_PULL;
}

/// Default model first. Parameters calibrated to TI LM311, LM393, and TLV3501 datasheets.
constexpr auto COMPARATOR_MODELS = std::to_array<ComparatorModel>({
    {"LM311",
     "High-gain fast open-collector comparator, 165 ns",
     "COMP_LM311",
     {.OutputStage = ComparatorOutputStage::OPEN_COLLECTOR,
      .OpenLoopGain = 200.0e3,
      .InputResistance = 10.0e6,
      .SinkResistance = 10.0,
      .MaxSinkCurrent = 50.0e-3,
      .PullUpLeakageResistance = 100.0e6,
      .NegativeHeadroom = 0.2,
      .PositiveHeadroom = 0.2,
      .HysteresisVoltage = 0.0,
      .PropagationDelaySeconds = 165.0e-9,
      .SupplyCurrent = 5.1e-3},
     ComponentType::COMPARATOR},
    {"LM393",
     "Dual low-power open-collector comparator, 300 ns",
     "COMP_LM393",
     {.OutputStage = ComparatorOutputStage::OPEN_COLLECTOR,
      .OpenLoopGain = 200.0e3,
      .InputResistance = 10.0e6,
      .SinkResistance = 15.0,
      .MaxSinkCurrent = 16.0e-3,
      .PullUpLeakageResistance = 100.0e6,
      .NegativeHeadroom = 0.25,
      .PositiveHeadroom = 0.2,
      .HysteresisVoltage = 0.0,
      .PropagationDelaySeconds = 300.0e-9,
      .SupplyCurrent = 0.4e-3},
     ComponentType::COMPARATOR},
    {"TLV3501",
     "Rail-to-rail high-speed push-pull comparator with hysteresis, 4.5 ns",
     "COMP_TLV3501",
     {.OutputStage = ComparatorOutputStage::PUSH_PULL,
      .OpenLoopGain = 100.0e3,
      .InputResistance = 100.0e6,
      .SinkResistance = 15.0,
      .MaxSinkCurrent = 40.0e-3,
      .PullUpLeakageResistance = 100.0e6,
      .NegativeHeadroom = 0.05,
      .PositiveHeadroom = 0.05,
      .HysteresisVoltage = 6.0e-3,
      .PropagationDelaySeconds = 4.5e-9,
      .SupplyCurrent = 3.2e-3},
     ComponentType::COMPARATOR},
});

} // namespace

/**
 * @brief   Creates a comparator initialized with the default LM311 open-collector model.
 */
Comparator::Comparator()
    : ModeledComponent(ComponentType::COMPARATOR, GetComparatorModels().front(), "COMPCUSTOM_"),
      m_OutputStage(GetComparatorModels().front().Parameters.OutputStage) {
}

/**
 * @brief   Copies the comparator with its name, model, output-stage override, and custom parameters.
 * @return  An independent copy of this component.
 */
std::unique_ptr<Component> Comparator::Clone() const {
    return std::make_unique<Comparator>(*this);
}

/**
 * @brief   Selects a built-in comparator model and adopts that model's default output stage.
 * @param[in] model  Catalog entry to apply.
 */
void Comparator::SetModel(const ComparatorModel &model) {
    ModeledComponent::SetModel(model);
    m_OutputStage = model.Parameters.OutputStage;
}

/**
 * @brief   Returns the active output stage topology (open-collector or push-pull).
 * @return  The active ComparatorOutputStage.
 */
ComparatorOutputStage Comparator::GetOutputStage() const {
    return m_OutputStage;
}

/**
 * @brief   Sets the output stage topology without forcing the selected model to `Custom`.
 * @param[in] stage  Desired output stage topology.
 */
void Comparator::SetOutputStage(const ComparatorOutputStage stage) {
    if (IsKnownOutputStage(stage)) {
        m_OutputStage = stage;
    }
}

/**
 * @brief   Returns the model parameters overlaid with the active output stage setting.
 * @return  Parameters ready to pass to Nodalys or format into an exported netlist.
 */
ComparatorParameters Comparator::GetEffectiveParameters() const {
    ComparatorParameters parameters = GetParameters();
    parameters.OutputStage = m_OutputStage;
    return parameters;
}

/**
 * @brief   Checks whether candidate comparator parameters can be simulated safely by Nodalys.
 * @param[in] parameters  Candidate comparator parameters.
 * @return  True when all fields match Nodalys's domain constraints.
 */
bool Comparator::IsValidParameters(const ComparatorParameters &parameters) {
    if (!IsKnownOutputStage(parameters.OutputStage)) {
        return false;
    }
    const std::array positive_fields = {
        parameters.OpenLoopGain,
        parameters.InputResistance,
        parameters.SinkResistance,
        parameters.MaxSinkCurrent,
        parameters.PullUpLeakageResistance,
    };
    const std::array non_negative_fields = {
        parameters.NegativeHeadroom,
        parameters.PositiveHeadroom,
        parameters.HysteresisVoltage,
        parameters.PropagationDelaySeconds,
        parameters.SupplyCurrent,
    };
    return std::ranges::all_of(positive_fields, IsPositive) && std::ranges::all_of(non_negative_fields, IsNonNegative);
}

/**
 * @brief   Reports whether a component type is an analog voltage comparator.
 * @param[in] type  Kind of component.
 * @return  True for ComponentType::COMPARATOR.
 */
bool IsComparator(const ComponentType type) {
    return type == ComponentType::COMPARATOR;
}

/**
 * @brief   Lists the built-in analog voltage comparator models.
 * @return  Available models, default (LM311) first.
 */
std::span<const ComparatorModel> GetComparatorModels() {
    return COMPARATOR_MODELS;
}

/**
 * @brief   Finds a built-in comparator model by name.
 * @param[in] type  Kind of component; only ComponentType::COMPARATOR has models.
 * @param[in] name  Model name as in ComparatorModel::Name, case sensitive.
 * @return  Matching model, or nullptr when not found.
 */
const ComparatorModel *FindComparatorModel(const ComponentType type, const std::string_view name) {
    return FindModelByName<ComparatorModel>(GetModelsOfType<ComparatorModel>(COMPARATOR_MODELS, type), name);
}

/**
 * @brief   Lists all supported comparator output stages.
 * @return  Open-collector and push-pull stages.
 */
std::span<const ComparatorOutputStage> GetComparatorOutputStages() {
    return COMPARATOR_OUTPUT_STAGES;
}

/**
 * @brief   Returns the serialized identifier for a comparator output stage.
 * @param[in] stage  Output stage to serialize.
 * @return  `"open_collector"` or `"push_pull"`.
 */
const char *GetComparatorOutputStageName(const ComparatorOutputStage stage) {
    switch (stage) {
    case ComparatorOutputStage::PUSH_PULL:
        return "push_pull";
    case ComparatorOutputStage::OPEN_COLLECTOR:
    default:
        return "open_collector";
    }
}

/**
 * @brief   Returns the user-facing label for a comparator output stage.
 * @param[in] stage  Output stage to label.
 * @return  Human-readable label string.
 */
const char *GetComparatorOutputStageLabel(const ComparatorOutputStage stage) {
    switch (stage) {
    case ComparatorOutputStage::PUSH_PULL:
        return "Push-pull";
    case ComparatorOutputStage::OPEN_COLLECTOR:
    default:
        return "Open-collector";
    }
}

/**
 * @brief   Parses a serialized comparator output stage identifier.
 * @param[in] text  Serialized stage string.
 * @return  Matching ComparatorOutputStage, or std::nullopt when unrecognized.
 */
std::optional<ComparatorOutputStage> ParseComparatorOutputStage(const std::string_view text) {
    if (text == "open_collector") {
        return ComparatorOutputStage::OPEN_COLLECTOR;
    }
    if (text == "push_pull") {
        return ComparatorOutputStage::PUSH_PULL;
    }
    return std::nullopt;
}

/**
 * @brief   Returns the descriptive SPICE subcircuit name emitted for a comparator in exported netlists.
 * @return  Null-terminated subcircuit name `"imcsim_comparator"`.
 */
const char *GetComparatorSubcircuitName() {
    return "imcsim_comparator";
}

/**
 * @brief   Formats the descriptive subcircuit block emitted in exported netlists for a comparator.
 * @return  The `.subckt` block including trailing newline.
 * @note    Nodalys simulates the comparator natively without parsing this subcircuit, and ngspice refuses it.
 */
std::string FormatComparatorSubcircuit() {
    return ".subckt imcsim_comparator inp inn vdd vee out params: STAGE=0 AVOL=200k RIN=10Meg RSINK=10 ISINK=50m "
           "RLEAK=100Meg VNH=0.2 VPH=0.2 VHYST=0 TPD=165n IQ=5.1m\n"
           "* Descriptive placeholder; simulated natively by Nodalys only.\n"
           "Rin inp inn {RIN}\n"
           "Rleak out vee {RLEAK}\n"
           "Iq vdd vee {IQ}\n"
           ".ends imcsim_comparator\n";
}

} // namespace Core
