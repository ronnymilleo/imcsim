/**
 * @file    bbd_clock_driver.cpp
 * @brief   Two-phase BBD clock driver (MN3101 / MN3102) devices, simulated natively by Nodalys from a built-in
 *          catalog or custom parameters.
 */

#include "circuit/components/bbd_clock_driver.h"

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

bool IsKnownOutputMode(const BbdClockOutputMode mode) {
    return mode == BbdClockOutputMode::FAST_CV || mode == BbdClockOutputMode::TWO_PHASE_CLOCK;
}

bool AreValidClockRanges(const BbdClockDriverParameters &p) {
    if (!IsKnownOutputMode(p.OutputMode)) {
        return false;
    }
    const bool has_valid_clock = IsPositive(p.MinClockHz) && IsPositive(p.MaxClockHz) && p.MaxClockHz >= p.MinClockHz;
    const bool has_valid_mod =
        IsFinite(p.ModMinVoltage) && IsFinite(p.ModMaxVoltage) && p.ModMaxVoltage > p.ModMinVoltage;
    const bool has_valid_cv =
        IsFinite(p.CvOutMinVoltage) && IsFinite(p.CvOutMaxVoltage) && p.CvOutMaxVoltage >= p.CvOutMinVoltage;
    return has_valid_clock && has_valid_mod && has_valid_cv;
}

bool AreValidElectricalParameters(const BbdClockDriverParameters &p) {
    const bool has_valid_vgg = IsPositive(p.VggRatio) && p.VggRatio <= 1.0;
    const bool has_valid_thresholds = IsFinite(p.OscLowThresholdRatio) && IsFinite(p.OscHighThresholdRatio)
                                   && p.OscLowThresholdRatio > 0.0 && p.OscLowThresholdRatio < p.OscHighThresholdRatio
                                   && p.OscHighThresholdRatio < 1.0;
    const std::array positive_fields = {p.OscDriveResistance, p.OutputResistance};
    return has_valid_vgg && has_valid_thresholds && std::ranges::all_of(positive_fields, IsPositive)
        && IsNonNegative(p.SupplyCurrent);
}

constexpr auto BBD_CLOCK_OUTPUT_MODES = std::to_array<BbdClockOutputMode>({
    BbdClockOutputMode::FAST_CV,
    BbdClockOutputMode::TWO_PHASE_CLOCK,
});

/// Default model first. Parameters calibrated to Panasonic MN3101 (PMOS) and MN3102 (low-voltage NMOS) datasheets.
constexpr auto BBD_CLOCK_DRIVER_MODELS = std::to_array<BbdClockDriverModel>({
    {"MN3101",
     "Two-phase clock generator/driver for PMOS BBDs (MN3005/MN3007/MN3008)",
     "BBDCLK_MN3101",
     {.OutputMode = BbdClockOutputMode::FAST_CV,
      .MinClockHz = 10e3,
      .MaxClockHz = 100e3,
      .ModMinVoltage = 0.0,
      .ModMaxVoltage = 5.0,
      .CvOutMinVoltage = 0.0,
      .CvOutMaxVoltage = 5.0,
      .VggRatio = 14.0 / 15.0,
      .OscLowThresholdRatio = 0.30,
      .OscHighThresholdRatio = 0.70,
      .OscDriveResistance = 500.0,
      .OutputResistance = 200.0,
      .SupplyCurrent = 2.0e-3},
     ComponentType::BBD_CLOCK_DRIVER},
    {"MN3102",
     "Two-phase clock generator/driver for low-voltage NMOS BBDs (MN3205/MN3207/MN3208)",
     "BBDCLK_MN3102",
     {.OutputMode = BbdClockOutputMode::FAST_CV,
      .MinClockHz = 10e3,
      .MaxClockHz = 100e3,
      .ModMinVoltage = 0.0,
      .ModMaxVoltage = 5.0,
      .CvOutMinVoltage = 0.0,
      .CvOutMaxVoltage = 5.0,
      .VggRatio = 14.0 / 15.0,
      .OscLowThresholdRatio = 0.30,
      .OscHighThresholdRatio = 0.70,
      .OscDriveResistance = 500.0,
      .OutputResistance = 200.0,
      .SupplyCurrent = 1.5e-3},
     ComponentType::BBD_CLOCK_DRIVER},
});

} // namespace

/**
 * @brief   Creates a BBD clock driver initialized with the default MN3101 model.
 */
BbdClockDriver::BbdClockDriver()
    : ModeledComponent(ComponentType::BBD_CLOCK_DRIVER, GetBbdClockDriverModels().front(), "BBDCLKCUSTOM_") {
}

/**
 * @brief   Copies the BBD clock driver with its name, model and custom parameters.
 * @return  An independent copy of this component.
 */
std::unique_ptr<Component> BbdClockDriver::Clone() const {
    return std::make_unique<BbdClockDriver>(*this);
}

/**
 * @brief   Checks whether candidate BBD clock driver parameters can be simulated safely by Nodalys.
 * @param[in] parameters  Candidate mode, frequency, threshold, impedance and supply current parameters.
 * @return  True when all fields match Nodalys's domain constraints.
 */
bool BbdClockDriver::IsValidParameters(const BbdClockDriverParameters &parameters) {
    return AreValidClockRanges(parameters) && AreValidElectricalParameters(parameters);
}

/**
 * @brief   Reports whether a component type is a two-phase BBD clock driver.
 * @param[in] type  Kind of component.
 * @return  True for ComponentType::BBD_CLOCK_DRIVER.
 */
bool IsBbdClockDriver(const ComponentType type) {
    return type == ComponentType::BBD_CLOCK_DRIVER;
}

/**
 * @brief   Lists the built-in two-phase BBD clock driver models.
 * @return  Available models, default (MN3101) first.
 */
std::span<const BbdClockDriverModel> GetBbdClockDriverModels() {
    return BBD_CLOCK_DRIVER_MODELS;
}

/**
 * @brief   Finds a built-in BBD clock driver model by name.
 * @param[in] type  Kind of component; only ComponentType::BBD_CLOCK_DRIVER has models.
 * @param[in] name  Model name as in BbdClockDriverModel::Name, case sensitive.
 * @return  Matching model, or nullptr when not found.
 */
const BbdClockDriverModel *FindBbdClockDriverModel(const ComponentType type, const std::string_view name) {
    return FindModelByName<BbdClockDriverModel>(GetModelsOfType<BbdClockDriverModel>(BBD_CLOCK_DRIVER_MODELS, type),
                                                name);
}

/**
 * @brief   Lists all supported BBD clock driver output modes.
 * @return  Fast CV and two-phase clock modes.
 */
std::span<const BbdClockOutputMode> GetBbdClockOutputModes() {
    return BBD_CLOCK_OUTPUT_MODES;
}

/**
 * @brief   Returns the serialized identifier for a BBD clock driver output mode.
 * @param[in] mode  Output mode to serialize.
 * @return  `"fast_cv"` or `"two_phase_clock"`.
 */
const char *GetBbdClockOutputModeName(const BbdClockOutputMode mode) {
    switch (mode) {
    case BbdClockOutputMode::TWO_PHASE_CLOCK:
        return "two_phase_clock";
    case BbdClockOutputMode::FAST_CV:
    default:
        return "fast_cv";
    }
}

/**
 * @brief   Returns the human-readable combo label for a BBD clock driver output mode.
 * @param[in] mode  Output mode to display.
 * @return  `"Fast CV (VCO)"` or `"Two-Phase Clock (RC Osc)"`.
 */
const char *GetBbdClockOutputModeLabel(const BbdClockOutputMode mode) {
    switch (mode) {
    case BbdClockOutputMode::TWO_PHASE_CLOCK:
        return "Two-Phase Clock (RC Osc)";
    case BbdClockOutputMode::FAST_CV:
    default:
        return "Fast CV (VCO)";
    }
}

/**
 * @brief   Parses a serialized BBD clock driver output mode name.
 * @param[in] text  Text returned by GetBbdClockOutputModeName(), case sensitive.
 * @return  Matching mode, or no value for an unknown string.
 */
std::optional<BbdClockOutputMode> ParseBbdClockOutputMode(const std::string_view text) {
    if (text == "fast_cv") {
        return BbdClockOutputMode::FAST_CV;
    }
    if (text == "two_phase_clock") {
        return BbdClockOutputMode::TWO_PHASE_CLOCK;
    }
    return std::nullopt;
}

/**
 * @brief   Returns the descriptive SPICE subcircuit name emitted for a BBD clock driver in exported netlists.
 * @return  Null-terminated subcircuit name `"imcsim_bbd_clock"`.
 */
const char *GetBbdClockSubcircuitName() {
    return "imcsim_bbd_clock";
}

/**
 * @brief   Formats the descriptive subcircuit block emitted in exported netlists for a BBD clock driver.
 * @return  The `.subckt` block including trailing newline.
 * @note    Nodalys simulates the clock driver natively without parsing this subcircuit, and ngspice refuses it.
 */
std::string FormatBbdClockSubcircuit() {
    return ".subckt imcsim_bbd_clock osc mod vdd gnd cp1 cp2 vgg params: MODE=fast_cv FMIN=10k FMAX=100k "
           "VMOD_MIN=0 VMOD_MAX=5 VCV_MIN=0 VCV_MAX=5 VGG_RATIO=0.9333 VLO=0.30 VHI=0.70 ROSC=500 ROUT=200 IQ=2m\n"
           "* Descriptive placeholder; simulated natively by Nodalys only.\n"
           "Rcp1 cp1 gnd {ROUT}\n"
           "Rcp2 cp2 gnd {ROUT}\n"
           "Rvgg vgg gnd {ROUT}\n"
           "Iq vdd gnd {IQ}\n"
           ".ends imcsim_bbd_clock\n";
}

} // namespace Core
