/**
 * @file    ota_buffer.cpp
 * @brief   Uncommitted LM13700 NPN Darlington output buffer, simulated natively by Nodalys and via a 2-NPN SPICE
 *          subcircuit in ngspice.
 */

#include "circuit/components/ota_buffer.h"

#include "circuit/components/model_catalog.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <memory>

namespace Core {

namespace {

bool IsPositive(const double value) {
    return std::isfinite(value) && value > 0.0;
}

bool IsNonNegative(const double value) {
    return std::isfinite(value) && value >= 0.0;
}

std::string
FormatDarlingtonModel(const std::string_view model_name, const OtaBufferParameters &parameters, const double area) {
    std::string card = std::format(".model {} NPN(IS={:.6g} BF={:.6g} BR=1 RB={:.6g} RC={:.6g} RE={:.6g} "
                                   "CJE={:.6g} CJC={:.6g} TF={:.6g}",
                                   model_name,
                                   parameters.SaturationCurrent * area,
                                   parameters.ForwardBeta,
                                   parameters.BaseResistance / area,
                                   parameters.CollectorResistance / area,
                                   parameters.EmitterResistance / area,
                                   parameters.EmitterCapacitance * area,
                                   parameters.CollectorCapacitance * area,
                                   parameters.TransitTime);
    if (parameters.EarlyVoltage > 0.0) {
        card += std::format(" VAF={:.6g}", parameters.EarlyVoltage);
    }
    if (parameters.ForwardKneeCurrent > 0.0) {
        card += std::format(" IKF={:.6g}", parameters.ForwardKneeCurrent * area);
    }
    card += ")\n";
    return card;
}

/// Default model first. Parameters calibrated to the TI LM13700 (SNOSBW2) uncommitted Darlington output buffers.
constexpr auto OTA_BUFFER_MODELS = std::to_array<OtaBufferModel>({
    {"LM13700",
     "Uncommitted NPN Darlington output buffer (LM13700 pins 7-8 / 9-10), 20 mA max",
     "OTA_BUF_LM13700",
     OtaBufferParameters{},
     ComponentType::OTA_BUFFER},
});

} // namespace

/**
 * @brief   Creates an OTA Darlington output buffer initialized with the default LM13700 model.
 */
OtaBuffer::OtaBuffer() : ModeledComponent(ComponentType::OTA_BUFFER, GetOtaBufferModels().front(), "OTABUFCUSTOM_") {
}

/**
 * @brief   Copies the buffer with its name, model, and custom parameters.
 * @return  An independent copy of this component.
 */
std::unique_ptr<Component> OtaBuffer::Clone() const {
    return std::make_unique<OtaBuffer>(*this);
}

/**
 * @brief   Checks whether candidate OTA buffer parameters can be simulated safely by Nodalys and ngspice.
 * @param[in] parameters  Candidate Gummel-Poon NPN, area scale, and output current rating parameters.
 * @return  True when all fields satisfy the domain constraints.
 */
bool OtaBuffer::IsValidParameters(const OtaBufferParameters &parameters) {
    const std::array positive_fields = {
        parameters.SaturationCurrent,
        parameters.ForwardBeta,
        parameters.OutputAreaScale,
        parameters.MaxOutputCurrent,
    };
    const std::array non_negative_fields = {
        parameters.EarlyVoltage,
        parameters.ForwardKneeCurrent,
        parameters.BaseResistance,
        parameters.CollectorResistance,
        parameters.EmitterResistance,
        parameters.EmitterCapacitance,
        parameters.CollectorCapacitance,
        parameters.TransitTime,
    };
    return std::ranges::all_of(positive_fields, IsPositive) && std::ranges::all_of(non_negative_fields, IsNonNegative);
}

/**
 * @brief   Reports whether a component type is an OTA Darlington output buffer.
 * @param[in] type  Kind of component.
 * @return  True for ComponentType::OTA_BUFFER.
 */
bool IsOtaBuffer(const ComponentType type) {
    return type == ComponentType::OTA_BUFFER;
}

/**
 * @brief   Lists the built-in OTA Darlington output buffer models.
 * @return  Available models, default (LM13700) first.
 */
std::span<const OtaBufferModel> GetOtaBufferModels() {
    return OTA_BUFFER_MODELS;
}

/**
 * @brief   Finds a built-in OTA Darlington output buffer model by name.
 * @param[in] type  Kind of component; only ComponentType::OTA_BUFFER has models.
 * @param[in] name  Model name as in OtaBufferModel::Name, case sensitive.
 * @return  Matching model, or nullptr when not found.
 */
const OtaBufferModel *FindOtaBufferModel(const ComponentType type, const std::string_view name) {
    return FindModelByName<OtaBufferModel>(GetModelsOfType<OtaBufferModel>(OTA_BUFFER_MODELS, type), name);
}

/**
 * @brief   Formats the self-contained 2-NPN SPICE subcircuit block emitted in netlists and run by ngspice.
 * @param[in] name        Subcircuit name used by the instance line.
 * @param[in] parameters  Physical NPN parameters and output transistor area scale.
 * @return  The `.subckt` block including explicit numeric `.model` cards and trailing newline.
 */
std::string FormatOtaBufferSubcircuit(const std::string_view name, const OtaBufferParameters &parameters) {
    // Explicit numeric .model cards avoid parameter substitution inside .model, which ngspice handles inconsistently
    return std::format(".subckt {} in vdd out\n"
                       "Q1 vdd in mid q_in\n"
                       "Q2 vdd mid out q_out\n",
                       name)
         + FormatDarlingtonModel("q_in", parameters, 1.0)
         + FormatDarlingtonModel("q_out", parameters, parameters.OutputAreaScale) + std::format(".ends {}\n", name);
}

} // namespace Core
