/**
 * @file    bbd.cpp
 * @brief   Bucket-brigade delay line (BBD) devices, simulated natively by Nodalys from a built-in catalog or custom
 *          parameters.
 */

#include "circuit/components/bbd.h"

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

bool IsFinite(const double value) {
    return std::isfinite(value);
}

bool IsKnownClockMode(const BbdClockMode mode) {
    return mode == BbdClockMode::INTERNAL_VCO || mode == BbdClockMode::EXTERNAL_CLOCK;
}

bool AreValidClockParameters(const BbdParameters &parameters) {
    if (parameters.StageCount <= 0 || !IsKnownClockMode(parameters.ClockMode)) {
        return false;
    }
    const bool has_valid_clock_range = IsPositive(parameters.MinClockHz) && IsPositive(parameters.MaxClockHz)
                                    && parameters.MaxClockHz >= parameters.MinClockHz;
    const bool has_valid_control_range = IsFinite(parameters.ControlMinVoltage)
                                      && IsFinite(parameters.ControlMaxVoltage)
                                      && parameters.ControlMaxVoltage > parameters.ControlMinVoltage;
    const bool has_valid_threshold =
        IsFinite(parameters.ClockThresholdVoltage) && IsNonNegative(parameters.ClockHysteresisVoltage);
    return has_valid_clock_range && has_valid_control_range && has_valid_threshold;
}

bool AreValidElectricalParameters(const BbdParameters &parameters) {
    if (!IsNonNegative(parameters.ChargeTransferLoss) || parameters.ChargeTransferLoss >= 1.0) {
        return false;
    }
    const std::array finite_fields = {parameters.DcGain, parameters.BiasRatio};
    const std::array positive_fields = {parameters.HeadroomRatio,
                                        parameters.InputResistance,
                                        parameters.OutputResistance};
    const std::array non_negative_fields = {parameters.InputCapacitance,
                                            parameters.SupplyCurrent,
                                            parameters.ClockFeedthroughVolts,
                                            parameters.NoiseDensityVPerSqrtHz};
    return std::ranges::all_of(finite_fields, IsFinite) && std::ranges::all_of(positive_fields, IsPositive)
        && std::ranges::all_of(non_negative_fields, IsNonNegative);
}

constexpr auto BBD_CLOCK_MODES = std::to_array<BbdClockMode>({
    BbdClockMode::INTERNAL_VCO,
    BbdClockMode::EXTERNAL_CLOCK,
});

/// Default model first. Parameters calibrated to Panasonic MN300x/MN320x and Reticon SAD1024 datasheet specs.
constexpr auto BBD_MODELS = std::to_array<BbdModel>({
    {"MN3007",
     "1024-stage low-noise PMOS BBD (10-100 kHz, 5.12-51.2 ms, dual output)",
     "BBD_MN3007",
     {.StageCount = 1024,
      .ClockMode = BbdClockMode::INTERNAL_VCO,
      .MinClockHz = 10e3,
      .MaxClockHz = 100e3,
      .ControlMinVoltage = 0.0,
      .ControlMaxVoltage = 5.0,
      .ClockThresholdVoltage = 2.5,
      .ClockHysteresisVoltage = 0.2,
      .ChargeTransferLoss = 1e-4,
      .DcGain = 0.95,
      .BiasRatio = 0.45,
      .HeadroomRatio = 0.25,
      .InputResistance = 100e3,
      .InputCapacitance = 10e-12,
      .OutputResistance = 2e3,
      .SupplyCurrent = 8e-3,
      .ClockFeedthroughVolts = 5e-3,
      .NoiseDensityVPerSqrtHz = 150e-9},
     ComponentType::BBD},
    {"MN3207",
     "1024-stage low-voltage NMOS BBD (10-100 kHz, 5.12-51.2 ms, dual output)",
     "BBD_MN3207",
     {.StageCount = 1024,
      .ClockMode = BbdClockMode::INTERNAL_VCO,
      .MinClockHz = 10e3,
      .MaxClockHz = 100e3,
      .ControlMinVoltage = 0.0,
      .ControlMaxVoltage = 5.0,
      .ClockThresholdVoltage = 2.5,
      .ClockHysteresisVoltage = 0.2,
      .ChargeTransferLoss = 1.2e-4,
      .DcGain = 0.94,
      .BiasRatio = 0.42,
      .HeadroomRatio = 0.20,
      .InputResistance = 100e3,
      .InputCapacitance = 10e-12,
      .OutputResistance = 2e3,
      .SupplyCurrent = 6e-3,
      .ClockFeedthroughVolts = 6e-3,
      .NoiseDensityVPerSqrtHz = 180e-9},
     ComponentType::BBD},
    {"MN3005",
     "4096-stage long-delay PMOS BBD (10-100 kHz, 20.48-204.8 ms, dual output)",
     "BBD_MN3005",
     {.StageCount = 4096,
      .ClockMode = BbdClockMode::INTERNAL_VCO,
      .MinClockHz = 10e3,
      .MaxClockHz = 100e3,
      .ControlMinVoltage = 0.0,
      .ControlMaxVoltage = 5.0,
      .ClockThresholdVoltage = 2.5,
      .ClockHysteresisVoltage = 0.2,
      .ChargeTransferLoss = 1e-4,
      .DcGain = 0.95,
      .BiasRatio = 0.45,
      .HeadroomRatio = 0.25,
      .InputResistance = 100e3,
      .InputCapacitance = 10e-12,
      .OutputResistance = 2e3,
      .SupplyCurrent = 10e-3,
      .ClockFeedthroughVolts = 5e-3,
      .NoiseDensityVPerSqrtHz = 200e-9},
     ComponentType::BBD},
    {"MN3205",
     "4096-stage low-voltage NMOS BBD (10-100 kHz, 20.48-204.8 ms, dual output)",
     "BBD_MN3205",
     {.StageCount = 4096,
      .ClockMode = BbdClockMode::INTERNAL_VCO,
      .MinClockHz = 10e3,
      .MaxClockHz = 100e3,
      .ControlMinVoltage = 0.0,
      .ControlMaxVoltage = 5.0,
      .ClockThresholdVoltage = 2.5,
      .ClockHysteresisVoltage = 0.2,
      .ChargeTransferLoss = 1.2e-4,
      .DcGain = 0.94,
      .BiasRatio = 0.42,
      .HeadroomRatio = 0.20,
      .InputResistance = 100e3,
      .InputCapacitance = 10e-12,
      .OutputResistance = 2e3,
      .SupplyCurrent = 8e-3,
      .ClockFeedthroughVolts = 6e-3,
      .NoiseDensityVPerSqrtHz = 220e-9},
     ComponentType::BBD},
    {"MN3008",
     "2048-stage medium-delay PMOS BBD (10-100 kHz, 10.24-102.4 ms, dual output)",
     "BBD_MN3008",
     {.StageCount = 2048,
      .ClockMode = BbdClockMode::INTERNAL_VCO,
      .MinClockHz = 10e3,
      .MaxClockHz = 100e3,
      .ControlMinVoltage = 0.0,
      .ControlMaxVoltage = 5.0,
      .ClockThresholdVoltage = 2.5,
      .ClockHysteresisVoltage = 0.2,
      .ChargeTransferLoss = 1e-4,
      .DcGain = 0.95,
      .BiasRatio = 0.45,
      .HeadroomRatio = 0.25,
      .InputResistance = 100e3,
      .InputCapacitance = 10e-12,
      .OutputResistance = 2e3,
      .SupplyCurrent = 8e-3,
      .ClockFeedthroughVolts = 5e-3,
      .NoiseDensityVPerSqrtHz = 175e-9},
     ComponentType::BBD},
    {"MN3208",
     "2048-stage low-voltage NMOS BBD (10-100 kHz, 10.24-102.4 ms, dual output)",
     "BBD_MN3208",
     {.StageCount = 2048,
      .ClockMode = BbdClockMode::INTERNAL_VCO,
      .MinClockHz = 10e3,
      .MaxClockHz = 100e3,
      .ControlMinVoltage = 0.0,
      .ControlMaxVoltage = 5.0,
      .ClockThresholdVoltage = 2.5,
      .ClockHysteresisVoltage = 0.2,
      .ChargeTransferLoss = 1.2e-4,
      .DcGain = 0.94,
      .BiasRatio = 0.42,
      .HeadroomRatio = 0.20,
      .InputResistance = 100e3,
      .InputCapacitance = 10e-12,
      .OutputResistance = 2e3,
      .SupplyCurrent = 6e-3,
      .ClockFeedthroughVolts = 6e-3,
      .NoiseDensityVPerSqrtHz = 200e-9},
     ComponentType::BBD},
    {"SAD1024",
     "512-stage per section dual-channel BBD (10-200 kHz, 1.28-25.6 ms)",
     "BBD_SAD1024",
     {.StageCount = 512,
      .ClockMode = BbdClockMode::INTERNAL_VCO,
      .MinClockHz = 10e3,
      .MaxClockHz = 200e3,
      .ControlMinVoltage = 0.0,
      .ControlMaxVoltage = 5.0,
      .ClockThresholdVoltage = 2.5,
      .ClockHysteresisVoltage = 0.2,
      .ChargeTransferLoss = 1.5e-4,
      .DcGain = 0.95,
      .BiasRatio = 0.45,
      .HeadroomRatio = 0.22,
      .InputResistance = 100e3,
      .InputCapacitance = 10e-12,
      .OutputResistance = 2e3,
      .SupplyCurrent = 12e-3,
      .ClockFeedthroughVolts = 7e-3,
      .NoiseDensityVPerSqrtHz = 160e-9},
     ComponentType::BBD},
});

} // namespace

/**
 * @brief   Creates a BBD initialized with the default MN3007 model.
 */
Bbd::Bbd() : ModeledComponent(ComponentType::BBD, GetBbdModels().front(), "BBDCUSTOM_") {
}

/**
 * @brief   Copies the BBD with its name, model and custom parameters.
 * @return  An independent copy of this component.
 */
std::unique_ptr<Component> Bbd::Clone() const {
    return std::make_unique<Bbd>(*this);
}

/**
 * @brief   Checks whether candidate BBD parameters can be simulated safely by Nodalys.
 * @param[in] parameters  Candidate timing, transfer, impedance and noise parameters.
 * @return  True when all fields match Nodalys's domain constraints.
 */
bool Bbd::IsValidParameters(const BbdParameters &parameters) {
    return AreValidClockParameters(parameters) && AreValidElectricalParameters(parameters);
}

/**
 * @brief   Reports whether a component type is a bucket-brigade delay line.
 * @param[in] type  Kind of component.
 * @return  True for ComponentType::BBD.
 */
bool IsBbd(const ComponentType type) {
    return type == ComponentType::BBD;
}

/**
 * @brief   Lists the built-in bucket-brigade delay line models.
 * @return  Available models, default (MN3007) first.
 */
std::span<const BbdModel> GetBbdModels() {
    return BBD_MODELS;
}

/**
 * @brief   Finds a built-in BBD model by name.
 * @param[in] type  Kind of component; only ComponentType::BBD has models.
 * @param[in] name  Model name as in BbdModel::Name, case sensitive.
 * @return  Matching model, or nullptr when not found.
 */
const BbdModel *FindBbdModel(const ComponentType type, const std::string_view name) {
    return FindModelByName<BbdModel>(GetModelsOfType<BbdModel>(BBD_MODELS, type), name);
}

/**
 * @brief   Lists all supported BBD clocking modes.
 * @return  Internal VCO and external clock modes.
 */
std::span<const BbdClockMode> GetBbdClockModes() {
    return BBD_CLOCK_MODES;
}

/**
 * @brief   Returns the serialized identifier for a BBD clock mode.
 * @param[in] mode  Clock mode to serialize.
 * @return  `"internal_vco"` or `"external_clock"`.
 */
const char *GetBbdClockModeName(const BbdClockMode mode) {
    switch (mode) {
    case BbdClockMode::EXTERNAL_CLOCK:
        return "external_clock";
    case BbdClockMode::INTERNAL_VCO:
    default:
        return "internal_vco";
    }
}

/**
 * @brief   Returns the human-readable combo label for a BBD clock mode.
 * @param[in] mode  Clock mode to display.
 * @return  `"Internal VCO (CV)"` or `"External Clock (CLK)"`.
 */
const char *GetBbdClockModeLabel(const BbdClockMode mode) {
    switch (mode) {
    case BbdClockMode::EXTERNAL_CLOCK:
        return "External Clock (CLK)";
    case BbdClockMode::INTERNAL_VCO:
    default:
        return "Internal VCO (CV)";
    }
}

/**
 * @brief   Returns the short schematic pin label for the BBD control terminal.
 * @param[in] mode  Active clocking mode.
 * @return  `"CV"` for internal VCO mode, or `"CLK"` for external clock mode.
 */
const char *GetBbdClockPinLabel(const BbdClockMode mode) {
    switch (mode) {
    case BbdClockMode::EXTERNAL_CLOCK:
        return "CLK";
    case BbdClockMode::INTERNAL_VCO:
    default:
        return "CV";
    }
}

/**
 * @brief   Parses a serialized BBD clock mode name.
 * @param[in] text  Text returned by GetBbdClockModeName(), case sensitive.
 * @return  Matching mode, or no value for an unknown string.
 */
std::optional<BbdClockMode> ParseBbdClockMode(const std::string_view text) {
    if (text == "internal_vco") {
        return BbdClockMode::INTERNAL_VCO;
    }
    if (text == "external_clock") {
        return BbdClockMode::EXTERNAL_CLOCK;
    }
    return std::nullopt;
}

/**
 * @brief   Returns the descriptive SPICE subcircuit name emitted for a BBD in exported netlists.
 * @return  Null-terminated subcircuit name `"imcsim_bbd"`.
 */
const char *GetBbdSubcircuitName() {
    return "imcsim_bbd";
}

/**
 * @brief   Formats the descriptive subcircuit block emitted in exported netlists for a BBD.
 * @return  The `.subckt` block including trailing newline.
 * @note    Nodalys simulates the BBD natively without parsing this subcircuit, and ngspice refuses it.
 */
std::string FormatBbdSubcircuit() {
    return ".subckt imcsim_bbd in ctrl vdd gnd out1 out2 params: N=1024 MODE=internal_vco FMIN=10k FMAX=100k "
           "VCTRL_MIN=0 VCTRL_MAX=5 VTH=2.5 VHYST=0.2 CTE=1e-4 GAIN=0.95 BIAS=0.45 HR=0.25 RIN=100k CIN=10p ROUT=2k "
           "IQ=8m FT=5m NOISE=150n\n"
           "* Descriptive placeholder; simulated natively by Nodalys only.\n"
           "Rin in gnd {RIN}\n"
           "Cin in gnd {CIN}\n"
           "Rout1 out1 gnd {ROUT}\n"
           "Rout2 out2 gnd {ROUT}\n"
           "Iq vdd gnd {IQ}\n"
           ".ends imcsim_bbd\n";
}

} // namespace Core
