/**
 * @file    compander.cpp
 * @brief   Dual compander (NE570 / SA571 / V571) devices, simulated natively by Nodalys from a built-in catalog or
 *          custom parameters.
 */

#include "circuit/components/compander.h"

#include "circuit/components/model_catalog.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace Core {

namespace {

bool IsPositive(const double value) {
    return std::isfinite(value) && value > 0.0;
}

bool IsNonNegative(const double value) {
    return std::isfinite(value) && value >= 0.0;
}

bool IsKnownMode(const CompanderMode mode) {
    return mode == CompanderMode::COMPRESSOR || mode == CompanderMode::EXPANDER;
}

constexpr auto COMPANDER_MODES = std::to_array<CompanderMode>({
    CompanderMode::COMPRESSOR,
    CompanderMode::EXPANDER,
});

/// Default model first. Parameters calibrated to Signetics/Philips NE570, SA571, and Coolaudio V571 datasheets.
constexpr auto COMPANDER_MODELS = std::to_array<CompanderModel>({
    {"NE570",
     "Dual gain-control compander (2:1 / 1:2), 6-24 V low-distortion",
     "COMP_NE570",
     {.Mode = CompanderMode::COMPRESSOR,
      .ReferenceVoltage = 0.775,
      .MaxGain = 100.0,
      .RectifierResistance = 10.0e3,
      .InputResistance = 20.0e3,
      .OutputResistance = 100.0,
      .BiasRatio = 0.5,
      .Headroom = 0.7,
      .SupplyCurrent = 1.6e-3},
     ComponentType::COMPANDER},
    {"SA571",
     "Low-voltage dual compander for 9 V analog BBD pedals",
     "COMP_SA571",
     {.Mode = CompanderMode::COMPRESSOR,
      .ReferenceVoltage = 0.775,
      .MaxGain = 80.0,
      .RectifierResistance = 10.0e3,
      .InputResistance = 20.0e3,
      .OutputResistance = 100.0,
      .BiasRatio = 0.5,
      .Headroom = 0.6,
      .SupplyCurrent = 1.6e-3},
     ComponentType::COMPANDER},
    {"V571",
     "Modern dual compander clone of NE570/SA571 for BBD delays",
     "COMP_V571",
     {.Mode = CompanderMode::COMPRESSOR,
      .ReferenceVoltage = 0.775,
      .MaxGain = 100.0,
      .RectifierResistance = 10.0e3,
      .InputResistance = 20.0e3,
      .OutputResistance = 80.0,
      .BiasRatio = 0.5,
      .Headroom = 0.65,
      .SupplyCurrent = 1.8e-3},
     ComponentType::COMPANDER},
});

} // namespace

/**
 * @brief   Creates a compander initialized with the default NE570 model in 2:1 compressor mode.
 */
Compander::Compander() : ModeledComponent(ComponentType::COMPANDER, GetCompanderModels().front(), "COMPCUSTOM_") {
}

/**
 * @brief   Copies the compander with its name, model, operating mode, and custom parameters.
 * @return  An independent copy of this component.
 */
std::unique_ptr<Component> Compander::Clone() const {
    return std::make_unique<Compander>(*this);
}

/**
 * @brief   Returns the active compander operating mode (`COMPRESSOR` or `EXPANDER`).
 * @return  The current operating mode, independent of whether a built-in or custom model is selected.
 */
CompanderMode Compander::GetMode() const {
    return m_Mode;
}

/**
 * @brief   Selects compressor (2:1) or expander (1:2) operation without forcing the model to `Custom`.
 * @param[in] mode  Operating mode to select; unrecognized values are ignored.
 */
void Compander::SetMode(const CompanderMode mode) {
    if (IsKnownMode(mode)) {
        m_Mode = mode;
    }
}

/**
 * @brief   Returns the model parameters overlaid with the active operating mode.
 * @return  Parameters ready to pass to Nodalys or format into an exported netlist.
 */
CompanderParameters Compander::GetEffectiveParameters() const {
    CompanderParameters parameters = GetParameters();
    parameters.Mode = m_Mode;
    return parameters;
}

/**
 * @brief   Checks whether candidate compander parameters can be simulated safely by Nodalys.
 * @param[in] parameters  Candidate mode, reference voltage, gain floor, impedances, bias, headroom, and supply
 *                        current parameters.
 * @return  True when all fields match Nodalys's domain constraints.
 */
bool Compander::IsValidParameters(const CompanderParameters &parameters) {
    if (!IsKnownMode(parameters.Mode)) {
        return false;
    }
    const std::array positive_fields = {
        parameters.ReferenceVoltage,
        parameters.RectifierResistance,
        parameters.InputResistance,
        parameters.OutputResistance,
    };
    const bool has_valid_max_gain = std::isfinite(parameters.MaxGain) && parameters.MaxGain >= 1.0;
    const bool has_valid_bias =
        std::isfinite(parameters.BiasRatio) && parameters.BiasRatio > 0.0 && parameters.BiasRatio < 1.0;
    return std::ranges::all_of(positive_fields, IsPositive) && has_valid_max_gain && has_valid_bias
        && IsNonNegative(parameters.Headroom) && IsNonNegative(parameters.SupplyCurrent);
}

/**
 * @brief   Reports whether a component type is a dual compander section.
 * @param[in] type  Kind of component.
 * @return  True for ComponentType::COMPANDER.
 */
bool IsCompander(const ComponentType type) {
    return type == ComponentType::COMPANDER;
}

/**
 * @brief   Lists the built-in dual compander models.
 * @return  Available models, default (NE570) first.
 */
std::span<const CompanderModel> GetCompanderModels() {
    return COMPANDER_MODELS;
}

/**
 * @brief   Finds a built-in compander model by name.
 * @param[in] type  Kind of component; only ComponentType::COMPANDER has models.
 * @param[in] name  Model name as in CompanderModel::Name, case sensitive.
 * @return  Matching model, or nullptr when not found.
 */
const CompanderModel *FindCompanderModel(const ComponentType type, const std::string_view name) {
    return FindModelByName<CompanderModel>(GetModelsOfType<CompanderModel>(COMPANDER_MODELS, type), name);
}

/**
 * @brief   Lists all supported compander operating modes.
 * @return  Compressor (2:1) and expander (1:2) modes.
 */
std::span<const CompanderMode> GetCompanderModes() {
    return COMPANDER_MODES;
}

/**
 * @brief   Returns the serialized identifier for a compander operating mode.
 * @param[in] mode  Operating mode to serialize.
 * @return  `"compressor"` or `"expander"`.
 */
const char *GetCompanderModeName(const CompanderMode mode) {
    switch (mode) {
    case CompanderMode::EXPANDER:
        return "expander";
    case CompanderMode::COMPRESSOR:
    default:
        return "compressor";
    }
}

/**
 * @brief   Returns the human-readable combo label for a compander operating mode.
 * @param[in] mode  Operating mode to display.
 * @return  `"Compressor (2:1)"` or `"Expander (1:2)"`.
 */
const char *GetCompanderModeLabel(const CompanderMode mode) {
    switch (mode) {
    case CompanderMode::EXPANDER:
        return "Expander (1:2)";
    case CompanderMode::COMPRESSOR:
    default:
        return "Compressor (2:1)";
    }
}

/**
 * @brief   Parses a serialized compander operating mode name.
 * @param[in] text  Text returned by GetCompanderModeName(), case sensitive.
 * @return  Matching mode, or no value for an unknown string.
 */
std::optional<CompanderMode> ParseCompanderMode(const std::string_view text) {
    if (text == "compressor") {
        return CompanderMode::COMPRESSOR;
    }
    if (text == "expander") {
        return CompanderMode::EXPANDER;
    }
    return std::nullopt;
}

/**
 * @brief   Returns the descriptive SPICE subcircuit name emitted for a compander in exported netlists.
 * @return  Null-terminated subcircuit name `"imcsim_compander"`.
 */
const char *GetCompanderSubcircuitName() {
    return "imcsim_compander";
}

/**
 * @brief   Formats the descriptive subcircuit block emitted in exported netlists for a compander.
 * @return  The `.subckt` block including trailing newline.
 * @note    Nodalys simulates the compander natively without parsing this subcircuit, and ngspice refuses it.
 */
std::string FormatCompanderSubcircuit() {
    return ".subckt imcsim_compander in crect vdd gnd out vref params: MODE=compressor VREF0=0.775 GMAX=100 "
           "RRECT=10k RIN=20k ROUT=100 BIAS=0.5 VHR=0.7 IQ=1.6m\n"
           "* Descriptive placeholder; simulated natively by Nodalys only.\n"
           "Rin in vref {RIN}\n"
           "Rrect crect gnd {RRECT}\n"
           "Rout out gnd {ROUT}\n"
           "Rvref vref gnd {ROUT}\n"
           "Iq vdd gnd {IQ}\n"
           ".ends imcsim_compander\n";
}

} // namespace Core
