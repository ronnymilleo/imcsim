/**
 * @file    ota.cpp
 * @brief   Operational transconductance amplifier (LM13700 / CA3080 / CA3094) devices, simulated natively by Nodalys
 *          from a built-in catalog or custom parameters.
 */

#include "circuit/components/ota.h"

#include "circuit/components/model_catalog.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>

namespace Core {

namespace {

/// Maximum per-diode linearizing bias current `I_D` (matches the 2 mA TI `SNOSBW2` pin rating), in Amperes.
constexpr double MAX_DIODE_BIAS_CURRENT_AMPS = 1.0e-3;

bool IsPositive(const double value) {
    return std::isfinite(value) && value > 0.0;
}

bool IsNonNegative(const double value) {
    return std::isfinite(value) && value >= 0.0;
}

/// Default model first. Parameters calibrated to TI LM13700, Intersil CA3080, and Intersil CA3094 datasheets.
constexpr auto OTA_MODELS = std::to_array<OtaModel>({
    {"LM13700",
     "Dual operational transconductance amplifier with linearizing diodes, +/-18 V",
     "OTA_LM13700",
     {.TransconductancePerAmp = 19.2,
      .BiasPinDrop = 1.2,
      .BiasPinResistance = 100.0,
      .MaxBiasCurrent = 2.0e-3,
      .InputResistance = 100.0e3,
      .OutputResistance = 50.0e6,
      .Headroom = 1.2,
      .SupplyCurrent = 1.3e-3,
      .BiasPinDropTempco = -4.0e-3,
      .LinearizingDiodes = false},
     ComponentType::OTA},
    {"CA3080",
     "Classic single operational transconductance amplifier (1 Vbe bias pin)",
     "OTA_CA3080",
     {.TransconductancePerAmp = 19.2,
      .BiasPinDrop = 0.65,
      .BiasPinResistance = 100.0,
      .MaxBiasCurrent = 2.0e-3,
      .InputResistance = 100.0e3,
      .OutputResistance = 50.0e6,
      .Headroom = 1.0,
      .SupplyCurrent = 0.8e-3,
      .BiasPinDropTempco = -2.0e-3,
      .LinearizingDiodes = false},
     ComponentType::OTA},
    {"CA3094",
     "Programmable operational transconductance amplifier with higher output drive",
     "OTA_CA3094",
     {.TransconductancePerAmp = 19.2,
      .BiasPinDrop = 1.2,
      .BiasPinResistance = 100.0,
      .MaxBiasCurrent = 2.0e-3,
      .InputResistance = 100.0e3,
      .OutputResistance = 5.0e6,
      .Headroom = 1.2,
      .SupplyCurrent = 1.0e-3,
      .BiasPinDropTempco = -4.0e-3,
      .LinearizingDiodes = false},
     ComponentType::OTA},
});

} // namespace

/**
 * @brief   Creates an OTA initialized with the default LM13700 model and linearizing diodes off.
 */
Ota::Ota() : ModeledComponent(ComponentType::OTA, GetOtaModels().front(), "OTACUSTOM_") {
}

/**
 * @brief   Copies the OTA with its name, model, linearizing-diode state, and custom parameters.
 * @return  An independent copy of this component.
 */
std::unique_ptr<Component> Ota::Clone() const {
    return std::make_unique<Ota>(*this);
}

/**
 * @brief   Reports whether the differential input linearizing diodes are enabled.
 * @return  True when enabled, expanding the linear input range by roughly 3x.
 */
bool Ota::HasLinearizingDiodes() const {
    return m_HasLinearizingDiodes;
}

/**
 * @brief   Enables or disables the input linearizing diodes without forcing the model to `Custom`.
 * @param[in] enabled  True to enable linearizing diodes, false to disable them.
 */
void Ota::SetLinearizingDiodes(const bool enabled) {
    m_HasLinearizingDiodes = enabled;
}

/**
 * @brief   Returns the model parameters overlaid with the active linearizing-diode setting.
 * @return  Parameters ready to pass to Nodalys or format into an exported netlist.
 */
OtaParameters Ota::GetEffectiveParameters() const {
    OtaParameters parameters = GetParameters();
    parameters.LinearizingDiodes = m_HasLinearizingDiodes;
    return parameters;
}

/**
 * @brief   Checks whether candidate OTA parameters can be simulated safely by Nodalys.
 * @param[in] parameters  Candidate transconductance, bias pin, impedance, headroom, and supply current parameters.
 * @return  True when all fields match Nodalys's domain constraints.
 */
bool Ota::IsValidParameters(const OtaParameters &parameters) {
    const std::array positive_fields = {
        parameters.TransconductancePerAmp,
        parameters.BiasPinResistance,
        parameters.MaxBiasCurrent,
        parameters.InputResistance,
        parameters.OutputResistance,
    };
    const std::array non_negative_fields = {
        parameters.BiasPinDrop,
        parameters.Headroom,
        parameters.SupplyCurrent,
        parameters.InputCapacitance,
        parameters.OutputCapacitance,
        parameters.DiodeBiasCurrent,
        parameters.NoiseDensityVPerSqrtHz,
    };
    const std::array finite_fields = {
        parameters.BiasPinDropTempco,
        parameters.InputOffsetVoltage,
        parameters.InputBiasCurrent,
        parameters.InputOffsetCurrent,
    };
    const bool valid_diode_bias = parameters.DiodeBiasCurrent <= MAX_DIODE_BIAS_CURRENT_AMPS
                               && !(parameters.DiodeBiasCurrent > 0.0 && parameters.LinearizingDiodes);
    return std::ranges::all_of(positive_fields, IsPositive) && std::ranges::all_of(non_negative_fields, IsNonNegative)
        && std::ranges::all_of(finite_fields, [](const double value) { return std::isfinite(value); })
        && valid_diode_bias;
}

/**
 * @brief   Reports whether a component type is an operational transconductance amplifier.
 * @param[in] type  Kind of component.
 * @return  True for ComponentType::OTA.
 */
bool IsOta(const ComponentType type) {
    return type == ComponentType::OTA;
}

/**
 * @brief   Lists the built-in operational transconductance amplifier models.
 * @return  Available models, default (LM13700) first.
 */
std::span<const OtaModel> GetOtaModels() {
    return OTA_MODELS;
}

/**
 * @brief   Finds a built-in OTA model by name.
 * @param[in] type  Kind of component; only ComponentType::OTA has models.
 * @param[in] name  Model name as in OtaModel::Name, case sensitive.
 * @return  Matching model, or nullptr when not found.
 */
const OtaModel *FindOtaModel(const ComponentType type, const std::string_view name) {
    return FindModelByName<OtaModel>(GetModelsOfType<OtaModel>(OTA_MODELS, type), name);
}

/**
 * @brief   Returns the descriptive SPICE subcircuit name emitted for an OTA in exported netlists.
 * @return  Null-terminated subcircuit name `"imcsim_ota"`.
 */
const char *GetOtaSubcircuitName() {
    return "imcsim_ota";
}

/**
 * @brief   Formats the descriptive subcircuit block emitted in exported netlists for an OTA.
 * @return  The `.subckt` block including trailing newline.
 * @note    Nodalys simulates the OTA natively without parsing this subcircuit, and ngspice refuses it.
 */
std::string FormatOtaSubcircuit() {
    return ".subckt imcsim_ota inp inn iabc vdd vee out params: GMK=19.2 VBIAS=1.2 RBIAS=100 IABCMAX=2m "
           "RIN=100k ROUT=50Meg VHR=1.2 IQ=1.3m VBIASTC=0 CIN=0 COUT=0 IDIODE=0 VOS=0 IB=0 IOS=0 NOISE=0 LINDIODES=0\n"
           "* Descriptive placeholder; simulated natively by Nodalys only.\n"
           "Rin inp inn {RIN}\n"
           "Rout1 out vdd {2*ROUT}\n"
           "Rout2 out vee {2*ROUT}\n"
           "Iq vdd vee {IQ}\n"
           ".ends imcsim_ota\n";
}

} // namespace Core
