/**
 * @file    file_model_fields.cpp
 * @brief   Writes and reads the model of a diode, transistor or op-amp in the schematic file.
 */

#include "schematic/file_model_fields.h"

#include "circuit/components/bbd.h"
#include "circuit/components/bbd_clock_driver.h"
#include "circuit/components/bjt.h"
#include "circuit/components/charge_pump.h"
#include "circuit/components/compander.h"
#include "circuit/components/comparator.h"
#include "circuit/components/diode.h"
#include "circuit/components/dual_rail_charge_pump.h"
#include "circuit/components/igbt.h"
#include "circuit/components/jfet.h"
#include "circuit/components/linear_regulator.h"
#include "circuit/components/mosfet.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/ota.h"
#include "circuit/components/ota_buffer.h"
#include "circuit/components/pentode.h"
#include "circuit/components/triode.h"
#include "nlohmann/json.hpp"
#include "schematic/file_json.h"
#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <string_view>
#include <type_traits>

namespace GUI {

namespace {

/// Named after the SPICE diode parameters.
constexpr auto DIODE_KEYS = std::to_array<ParameterKey<Core::DiodeParameters>>({
    {"is", &Core::DiodeParameters::SaturationCurrent},
    {"n", &Core::DiodeParameters::EmissionCoefficient},
    {"rs", &Core::DiodeParameters::SeriesResistance},
    {"bv", &Core::DiodeParameters::BreakdownVoltage},
    {"ibv", &Core::DiodeParameters::BreakdownCurrent},
    {"cjo", &Core::DiodeParameters::JunctionCapacitance},
    {"vj", &Core::DiodeParameters::JunctionPotential},
    {"m", &Core::DiodeParameters::GradingCoefficient},
    {"tt", &Core::DiodeParameters::TransitTime},
    {"ifmax", &Core::DiodeParameters::MaxForwardCurrent},
    {"pmax", &Core::DiodeParameters::MaxPower},
});

constexpr auto BJT_KEYS = std::to_array<ParameterKey<Core::BJTParameters>>({
    {"is", &Core::BJTParameters::SaturationCurrent},
    {"bf", &Core::BJTParameters::ForwardBeta},
    {"br", &Core::BJTParameters::ReverseBeta},
    {"vaf", &Core::BJTParameters::EarlyVoltage},
    {"ikf", &Core::BJTParameters::ForwardKneeCurrent},
    {"ise", &Core::BJTParameters::LeakageSaturationCurrent},
    {"ne", &Core::BJTParameters::LeakageEmissionCoefficient},
    {"rb", &Core::BJTParameters::BaseResistance},
    {"rc", &Core::BJTParameters::CollectorResistance},
    {"re", &Core::BJTParameters::EmitterResistance},
    {"cje", &Core::BJTParameters::EmitterCapacitance},
    {"cjc", &Core::BJTParameters::CollectorCapacitance},
    {"tf", &Core::BJTParameters::TransitTime},
    {"vceo", &Core::BJTParameters::MaxCollectorEmitterVoltage},
    {"icmax", &Core::BJTParameters::MaxCollectorCurrent},
    {"pmax", &Core::BJTParameters::MaxPower},
});

constexpr auto MOSFET_KEYS = std::to_array<ParameterKey<Core::MOSFETParameters>>({
    {"vto", &Core::MOSFETParameters::ThresholdVoltage},
    {"kp", &Core::MOSFETParameters::Transconductance},
    {"lambda", &Core::MOSFETParameters::ChannelModulation},
    {"rd", &Core::MOSFETParameters::DrainResistance},
    {"rs", &Core::MOSFETParameters::SourceResistance},
    {"cgso", &Core::MOSFETParameters::GateSourceOverlap},
    {"cgdo", &Core::MOSFETParameters::GateDrainOverlap},
    {"w", &Core::MOSFETParameters::Width},
    {"l", &Core::MOSFETParameters::Length},
    {"is", &Core::MOSFETParameters::BodySaturationCurrent},
    {"n", &Core::MOSFETParameters::BodyEmissionCoefficient},
    {"rb", &Core::MOSFETParameters::BodySeriesResistance},
    {"cjo", &Core::MOSFETParameters::BodyJunctionCapacitance},
    {"vj", &Core::MOSFETParameters::BodyJunctionPotential},
    {"m", &Core::MOSFETParameters::BodyGradingCoefficient},
    {"tt", &Core::MOSFETParameters::BodyTransitTime},
    {"vdsmax", &Core::MOSFETParameters::MaxDrainSourceVoltage},
    {"vgsmax", &Core::MOSFETParameters::MaxGateSourceVoltage},
    {"idmax", &Core::MOSFETParameters::MaxDrainCurrent},
    {"pmax", &Core::MOSFETParameters::MaxPower},
    {"rg", &Core::MOSFETParameters::GateResistance},
    {"cgs", &Core::MOSFETParameters::GateSourceCapacitance},
    {"cgdmin", &Core::MOSFETParameters::GateDrainMinCapacitance},
    {"cgdmax", &Core::MOSFETParameters::GateDrainMaxCapacitance},
    {"a", &Core::MOSFETParameters::MillerShapeA},
});

constexpr auto JFET_KEYS = std::to_array<ParameterKey<Core::JFETParameters>>({
    {"vto", &Core::JFETParameters::ThresholdVoltage},
    {"beta", &Core::JFETParameters::Beta},
    {"lambda", &Core::JFETParameters::ChannelModulation},
    {"rd", &Core::JFETParameters::DrainResistance},
    {"rs", &Core::JFETParameters::SourceResistance},
    {"is", &Core::JFETParameters::GateSaturationCurrent},
    {"cgs", &Core::JFETParameters::GateSourceCapacitance},
    {"cgd", &Core::JFETParameters::GateDrainCapacitance},
    {"pb", &Core::JFETParameters::GateJunctionPotential},
    {"vdsmax", &Core::JFETParameters::MaxDrainSourceVoltage},
    {"vgsmax", &Core::JFETParameters::MaxGateSourceVoltage},
    {"idmax", &Core::JFETParameters::MaxDrainCurrent},
    {"pmax", &Core::JFETParameters::MaxPower},
});

constexpr auto IGBT_KEYS = std::to_array<ParameterKey<Core::IGBTParameters>>({
    {"vge_th", &Core::IGBTParameters::GateThresholdVoltage},
    {"gfs", &Core::IGBTParameters::Transconductance},
    {"gfs_current", &Core::IGBTParameters::TransconductanceCurrent},
    {"v0", &Core::IGBTParameters::OnThresholdVoltage},
    {"rce", &Core::IGBTParameters::OnResistance},
    {"cies", &Core::IGBTParameters::InputCapacitance},
    {"coes", &Core::IGBTParameters::OutputCapacitance},
    {"cres", &Core::IGBTParameters::ReverseTransferCapacitance},
    {"tail_share", &Core::IGBTParameters::TailFraction},
    {"tail_tau", &Core::IGBTParameters::TailTimeConstant},
    {"diode_vf", &Core::IGBTParameters::DiodeForwardVoltage},
    {"vcesmax", &Core::IGBTParameters::MaxCollectorEmitterVoltage},
    {"vgesmax", &Core::IGBTParameters::MaxGateEmitterVoltage},
    {"icmax", &Core::IGBTParameters::MaxCollectorCurrent},
    {"pmax", &Core::IGBTParameters::MaxPower},
});

constexpr auto TRIODE_KEYS = std::to_array<ParameterKey<Core::TriodeParameters>>({
    {"mu", &Core::TriodeParameters::Mu},
    {"ex", &Core::TriodeParameters::Exponent},
    {"kg1", &Core::TriodeParameters::Kg1},
    {"kp", &Core::TriodeParameters::Kp},
    {"kvb", &Core::TriodeParameters::Kvb},
    {"rgi", &Core::TriodeParameters::GridResistance},
    {"cgp", &Core::TriodeParameters::GridPlateCapacitance},
    {"cgk", &Core::TriodeParameters::GridCathodeCapacitance},
    {"cpk", &Core::TriodeParameters::PlateCathodeCapacitance},
    {"vamax", &Core::TriodeParameters::MaxPlateVoltage},
    {"iamax", &Core::TriodeParameters::MaxPlateCurrent},
    {"pamax", &Core::TriodeParameters::MaxPlatePower},
});

constexpr auto PENTODE_KEYS = std::to_array<ParameterKey<Core::PentodeParameters>>({
    {"mu", &Core::PentodeParameters::Mu},
    {"ex", &Core::PentodeParameters::Exponent},
    {"kg1", &Core::PentodeParameters::Kg1},
    {"kg2", &Core::PentodeParameters::Kg2},
    {"kp", &Core::PentodeParameters::Kp},
    {"kvb", &Core::PentodeParameters::Kvb},
    {"rgi", &Core::PentodeParameters::GridResistance},
    {"cg1p", &Core::PentodeParameters::ControlGridPlateCapacitance},
    {"cg1k", &Core::PentodeParameters::ControlGridCathodeCapacitance},
    {"cpk", &Core::PentodeParameters::PlateCathodeCapacitance},
    {"cg2k", &Core::PentodeParameters::ScreenGridCathodeCapacitance},
    {"vamax", &Core::PentodeParameters::MaxPlateVoltage},
    {"vg2max", &Core::PentodeParameters::MaxScreenVoltage},
    {"iamax", &Core::PentodeParameters::MaxPlateCurrent},
    {"pg2max", &Core::PentodeParameters::MaxScreenPower},
    {"pamax", &Core::PentodeParameters::MaxPlatePower},
});

constexpr auto BBD_KEYS = std::to_array<ParameterKey<Core::BbdParameters>>({
    {"min_clock_hz", &Core::BbdParameters::MinClockHz},
    {"max_clock_hz", &Core::BbdParameters::MaxClockHz},
    {"ctrl_min_v", &Core::BbdParameters::ControlMinVoltage},
    {"ctrl_max_v", &Core::BbdParameters::ControlMaxVoltage},
    {"clk_threshold_v", &Core::BbdParameters::ClockThresholdVoltage},
    {"clk_hysteresis_v", &Core::BbdParameters::ClockHysteresisVoltage},
    {"cte_loss", &Core::BbdParameters::ChargeTransferLoss},
    {"dc_gain", &Core::BbdParameters::DcGain},
    {"bias_ratio", &Core::BbdParameters::BiasRatio},
    {"headroom_ratio", &Core::BbdParameters::HeadroomRatio},
    {"rin", &Core::BbdParameters::InputResistance},
    {"cin", &Core::BbdParameters::InputCapacitance},
    {"rout", &Core::BbdParameters::OutputResistance},
    {"supply_current", &Core::BbdParameters::SupplyCurrent},
    {"clk_feedthrough_v", &Core::BbdParameters::ClockFeedthroughVolts},
    {"noise_density", &Core::BbdParameters::NoiseDensityVPerSqrtHz},
});

constexpr auto BBD_CLOCK_KEYS = std::to_array<ParameterKey<Core::BbdClockDriverParameters>>({
    {"min_clock_hz", &Core::BbdClockDriverParameters::MinClockHz},
    {"max_clock_hz", &Core::BbdClockDriverParameters::MaxClockHz},
    {"mod_min_v", &Core::BbdClockDriverParameters::ModMinVoltage},
    {"mod_max_v", &Core::BbdClockDriverParameters::ModMaxVoltage},
    {"cv_out_min_v", &Core::BbdClockDriverParameters::CvOutMinVoltage},
    {"cv_out_max_v", &Core::BbdClockDriverParameters::CvOutMaxVoltage},
    {"vgg_ratio", &Core::BbdClockDriverParameters::VggRatio},
    {"osc_low_ratio", &Core::BbdClockDriverParameters::OscLowThresholdRatio},
    {"osc_high_ratio", &Core::BbdClockDriverParameters::OscHighThresholdRatio},
    {"osc_drive_ohm", &Core::BbdClockDriverParameters::OscDriveResistance},
    {"rout", &Core::BbdClockDriverParameters::OutputResistance},
    {"supply_current", &Core::BbdClockDriverParameters::SupplyCurrent},
});

constexpr auto COMPANDER_KEYS = std::to_array<ParameterKey<Core::CompanderParameters>>({
    {"vref0", &Core::CompanderParameters::ReferenceVoltage},
    {"max_gain", &Core::CompanderParameters::MaxGain},
    {"rrect", &Core::CompanderParameters::RectifierResistance},
    {"rin", &Core::CompanderParameters::InputResistance},
    {"rout", &Core::CompanderParameters::OutputResistance},
    {"bias_ratio", &Core::CompanderParameters::BiasRatio},
    {"headroom", &Core::CompanderParameters::Headroom},
    {"supply_current", &Core::CompanderParameters::SupplyCurrent},
});

constexpr auto OTA_KEYS = std::to_array<ParameterKey<Core::OtaParameters>>({
    {"gmk", &Core::OtaParameters::TransconductancePerAmp},
    {"vbias", &Core::OtaParameters::BiasPinDrop},
    {"rbias", &Core::OtaParameters::BiasPinResistance},
    {"iabc_max", &Core::OtaParameters::MaxBiasCurrent},
    {"rin", &Core::OtaParameters::InputResistance},
    {"rout", &Core::OtaParameters::OutputResistance},
    {"headroom", &Core::OtaParameters::Headroom},
    {"supply_current", &Core::OtaParameters::SupplyCurrent},
    {"vbias_tc", &Core::OtaParameters::BiasPinDropTempco},
    {"cin", &Core::OtaParameters::InputCapacitance},
    {"cout", &Core::OtaParameters::OutputCapacitance},
    {"diode_bias_current", &Core::OtaParameters::DiodeBiasCurrent},
    {"vos", &Core::OtaParameters::InputOffsetVoltage},
    {"ib", &Core::OtaParameters::InputBiasCurrent},
    {"ios", &Core::OtaParameters::InputOffsetCurrent},
    {"noise_density", &Core::OtaParameters::NoiseDensityVPerSqrtHz},
});

constexpr auto OTA_BUFFER_KEYS = std::to_array<ParameterKey<Core::OtaBufferParameters>>({
    {"is", &Core::OtaBufferParameters::SaturationCurrent},
    {"bf", &Core::OtaBufferParameters::ForwardBeta},
    {"vaf", &Core::OtaBufferParameters::EarlyVoltage},
    {"ikf", &Core::OtaBufferParameters::ForwardKneeCurrent},
    {"rb", &Core::OtaBufferParameters::BaseResistance},
    {"rc", &Core::OtaBufferParameters::CollectorResistance},
    {"re", &Core::OtaBufferParameters::EmitterResistance},
    {"cje", &Core::OtaBufferParameters::EmitterCapacitance},
    {"cjc", &Core::OtaBufferParameters::CollectorCapacitance},
    {"tf", &Core::OtaBufferParameters::TransitTime},
    {"area_scale", &Core::OtaBufferParameters::OutputAreaScale},
    {"imax", &Core::OtaBufferParameters::MaxOutputCurrent},
});

constexpr auto COMPARATOR_KEYS = std::to_array<ParameterKey<Core::ComparatorParameters>>({
    {"open_loop_gain", &Core::ComparatorParameters::OpenLoopGain},
    {"input_resistance", &Core::ComparatorParameters::InputResistance},
    {"sink_resistance", &Core::ComparatorParameters::SinkResistance},
    {"max_sink_current", &Core::ComparatorParameters::MaxSinkCurrent},
    {"pull_up_leakage_resistance", &Core::ComparatorParameters::PullUpLeakageResistance},
    {"negative_headroom", &Core::ComparatorParameters::NegativeHeadroom},
    {"positive_headroom", &Core::ComparatorParameters::PositiveHeadroom},
    {"hysteresis_voltage", &Core::ComparatorParameters::HysteresisVoltage},
    {"propagation_delay", &Core::ComparatorParameters::PropagationDelaySeconds},
    {"supply_current", &Core::ComparatorParameters::SupplyCurrent},
});

constexpr auto LINEAR_REGULATOR_KEYS = std::to_array<ParameterKey<Core::LinearRegulatorParameters>>({
    {"vreg", &Core::LinearRegulatorParameters::RegulatedVoltage},
    {"vdo", &Core::LinearRegulatorParameters::DropoutVoltage},
    {"rout", &Core::LinearRegulatorParameters::OutputResistance},
    {"ilim", &Core::LinearRegulatorParameters::CurrentLimit},
    {"iq", &Core::LinearRegulatorParameters::QuiescentCurrent},
    {"psrr_db", &Core::LinearRegulatorParameters::PsrrDecibels},
});

constexpr auto CHARGE_PUMP_KEYS = std::to_array<ParameterKey<Core::ChargePumpParameters>>({
    {"fsw", &Core::ChargePumpParameters::SwitchingFrequencyHz},
    {"rout", &Core::ChargePumpParameters::OutputResistance},
    {"rsw", &Core::ChargePumpParameters::SwitchResistance},
    {"vd", &Core::ChargePumpParameters::DiodeDrop},
    {"iq", &Core::ChargePumpParameters::QuiescentCurrent},
    {"imax", &Core::ChargePumpParameters::MaxOutputCurrent},
});

constexpr auto DUAL_RAIL_CHARGE_PUMP_KEYS = std::to_array<ParameterKey<Core::DualRailChargePumpParameters>>({
    {"fsw", &Core::DualRailChargePumpParameters::SwitchingFrequencyHz},
    {"rout", &Core::DualRailChargePumpParameters::OutputResistance},
    {"rsw", &Core::DualRailChargePumpParameters::SwitchResistance},
    {"vd", &Core::DualRailChargePumpParameters::DiodeDrop},
    {"iq", &Core::DualRailChargePumpParameters::QuiescentCurrent},
    {"imax", &Core::DualRailChargePumpParameters::MaxOutputCurrent},
    {"cboost", &Core::DualRailChargePumpParameters::BoostCapacitance},
    {"kcross", &Core::DualRailChargePumpParameters::CrossCouplingFactor},
});

constexpr auto OP_AMP_KEYS = std::to_array<ParameterKey<Core::OpAmpParameters>>({
    {"avol_db", &Core::OpAmpParameters::OpenLoopGainDecibels},
    {"gbw", &Core::OpAmpParameters::GainBandwidth},
    {"slew_v_per_us", &Core::OpAmpParameters::SlewRate},
    {"phase_margin", &Core::OpAmpParameters::PhaseMarginDegrees},
    {"ib", &Core::OpAmpParameters::InputBiasCurrent},
    {"cmrr_db", &Core::OpAmpParameters::CommonModeRejectionDecibels},
    {"rout", &Core::OpAmpParameters::OutputResistance},
    {"isc", &Core::OpAmpParameters::ShortCircuitCurrent},
    {"headroom_positive", &Core::OpAmpParameters::PositiveHeadroom},
    {"headroom_negative", &Core::OpAmpParameters::NegativeHeadroom},
    {"iq", &Core::OpAmpParameters::SupplyCurrent},
    {"vos", &Core::OpAmpParameters::InputOffsetVoltage},
});

/**
 * @struct  ModelCodec
 * @brief   What the file format needs to know about the models of one kind of part: the keys of its custom
 *          parameters, the name that stands for them and where the ready models are looked up.
 */
template <typename Part, typename Model, typename Parameters, std::size_t Count>
struct ModelCodec {
    using PartType = Part;

    const std::array<ParameterKey<Parameters>, Count> &Keys;
    const char *CustomName;
    const Model *(*Find)(Core::ComponentType, std::string_view);
};

/**
 * @brief   Builds the codec of a part; only the part has to be spelled out, since the rest follows from the arguments.
 */
template <typename Part, typename Model, typename Parameters, std::size_t Count>
constexpr ModelCodec<Part, Model, Parameters, Count>
MakeModelCodec(const std::array<ParameterKey<Parameters>, Count> &keys,
               const char *custom_name,
               const Model *(*find)(Core::ComponentType, std::string_view)) {
    return {keys, custom_name, find};
}

constexpr auto DIODE_MODELS =
    MakeModelCodec<Core::Diode>(DIODE_KEYS, Core::CUSTOM_DIODE_MODEL_NAME, &Core::FindDiodeModel);
constexpr auto BJT_MODELS = MakeModelCodec<Core::BJT>(BJT_KEYS, Core::CUSTOM_BJT_MODEL_NAME, &Core::FindBJTModel);
constexpr auto MOSFET_MODELS =
    MakeModelCodec<Core::MOSFET>(MOSFET_KEYS, Core::CUSTOM_MOSFET_MODEL_NAME, &Core::FindMOSFETModel);
constexpr auto JFET_MODELS = MakeModelCodec<Core::JFET>(JFET_KEYS, Core::CUSTOM_JFET_MODEL_NAME, &Core::FindJFETModel);
constexpr auto IGBT_MODELS = MakeModelCodec<Core::IGBT>(IGBT_KEYS, Core::CUSTOM_IGBT_MODEL_NAME, &Core::FindIGBTModel);
constexpr auto TRIODE_MODELS =
    MakeModelCodec<Core::Triode>(TRIODE_KEYS, Core::CUSTOM_TRIODE_MODEL_NAME, &Core::FindTriodeModel);
constexpr auto PENTODE_MODELS =
    MakeModelCodec<Core::Pentode>(PENTODE_KEYS, Core::CUSTOM_PENTODE_MODEL_NAME, &Core::FindPentodeModel);
constexpr auto BBD_MODELS = MakeModelCodec<Core::Bbd>(BBD_KEYS, Core::CUSTOM_BBD_MODEL_NAME, &Core::FindBbdModel);
constexpr auto BBD_CLOCK_MODELS = MakeModelCodec<Core::BbdClockDriver>(BBD_CLOCK_KEYS,
                                                                       Core::CUSTOM_BBD_CLOCK_DRIVER_MODEL_NAME,
                                                                       &Core::FindBbdClockDriverModel);
constexpr auto COMPANDER_MODELS =
    MakeModelCodec<Core::Compander>(COMPANDER_KEYS, Core::CUSTOM_COMPANDER_MODEL_NAME, &Core::FindCompanderModel);
constexpr auto OTA_MODELS = MakeModelCodec<Core::Ota>(OTA_KEYS, Core::CUSTOM_OTA_MODEL_NAME, &Core::FindOtaModel);
constexpr auto OTA_BUFFER_MODELS =
    MakeModelCodec<Core::OtaBuffer>(OTA_BUFFER_KEYS, Core::CUSTOM_OTA_BUFFER_MODEL_NAME, &Core::FindOtaBufferModel);
constexpr auto COMPARATOR_MODELS =
    MakeModelCodec<Core::Comparator>(COMPARATOR_KEYS, Core::CUSTOM_COMPARATOR_MODEL_NAME, &Core::FindComparatorModel);
constexpr auto LINEAR_REGULATOR_MODELS = MakeModelCodec<Core::LinearRegulator>(LINEAR_REGULATOR_KEYS,
                                                                               Core::CUSTOM_LINEAR_REGULATOR_MODEL_NAME,
                                                                               &Core::FindLinearRegulatorModel);
constexpr auto CHARGE_PUMP_MODELS =
    MakeModelCodec<Core::ChargePump>(CHARGE_PUMP_KEYS, Core::CUSTOM_CHARGE_PUMP_MODEL_NAME, &Core::FindChargePumpModel);
constexpr auto DUAL_RAIL_CHARGE_PUMP_MODELS =
    MakeModelCodec<Core::DualRailChargePump>(DUAL_RAIL_CHARGE_PUMP_KEYS,
                                             Core::CUSTOM_DUAL_RAIL_CHARGE_PUMP_MODEL_NAME,
                                             &Core::FindDualRailChargePumpModel);
constexpr auto OP_AMP_MODELS =
    MakeModelCodec<Core::OpAmp>(OP_AMP_KEYS, Core::CUSTOM_OP_AMP_MODEL_NAME, &Core::FindOpAmpModel);

/**
 * @brief   Parts with a model save its name, plus their parameters when custom.
 */
template <const auto &Codec>
void WriteModel(const Core::Component &component, nlohmann::json &object) {
    const auto &part = static_cast<const typename std::remove_cvref_t<decltype(Codec)>::PartType &>(component);
    // A library model lives in the document, which the part names
    if (part.HasLibraryModel()) {
        object["library_model"] = part.GetLibraryModel();
        return;
    }
    object["model"] = part.GetModelName();
    if (part.IsCustom()) {
        WriteParametersObject(Codec.Keys, part.GetParameters(), "parameters", object);
    }
}

/**
 * @brief   The model it names may be missing from the document; the checks of a run say so.
 */
std::expected<void, std::string> ReadLibraryModel(const nlohmann::json &object, Core::Component &part) {
    const std::optional<std::string> library_model = ReadString(object, "library_model");
    if (!library_model || library_model->empty() || !part.TakesLibraryModel()) {
        return std::unexpected("has no valid library model");
    }
    part.SetLibraryModel(*library_model);
    return {};
}

template <const auto &Codec>
std::expected<void, std::string> ReadNamedModel(const std::string_view name, Core::Component &component) {
    auto &part = static_cast<typename std::remove_cvref_t<decltype(Codec)>::PartType &>(component);
    const auto *model = Codec.Find(part.GetType(), name);
    if (model == nullptr) {
        return std::unexpected("has no valid model");
    }
    part.SetModel(*model);
    return {};
}

/**
 * @brief   Missing custom parameters keep those of the default model of the part.
 */
template <const auto &Codec>
std::expected<void, std::string> ReadCustomModel(const nlohmann::json &object, Core::Component &component) {
    auto &part = static_cast<typename std::remove_cvref_t<decltype(Codec)>::PartType &>(component);
    auto parameters = part.GetParameters();
    if (const auto read = ReadParametersObject(Codec.Keys,
                                               object,
                                               "parameters",
                                               "has model parameters that are not an object",
                                               parameters);
        !read) {
        return read;
    }
    if (!part.IsValidParameters(parameters)) {
        return std::unexpected("has model parameters out of range");
    }
    part.SetCustomParameters(parameters);
    return {};
}

template <const auto &Codec>
std::expected<void, std::string> ReadModel(const nlohmann::json &object, Core::Component &component) {
    if (object.contains("library_model")) {
        return ReadLibraryModel(object, component);
    }
    const std::optional<std::string> model_name = ReadString(object, "model");
    if (!model_name) {
        return std::unexpected("has no valid model");
    }
    if (*model_name != Codec.CustomName) {
        return ReadNamedModel<Codec>(*model_name, component);
    }
    return ReadCustomModel<Codec>(object, component);
}

/**
 * @brief   Writes the model of a MOSFET, adding the VDMOS flag when custom parameters select Nodalys VDMOS.
 */
void WriteMOSFETModel(const Core::Component &component, nlohmann::json &object) {
    WriteModel<MOSFET_MODELS>(component, object);
    const auto &mosfet = static_cast<const Core::MOSFET &>(component);
    if (mosfet.IsCustom() && mosfet.GetParameters().IsVdmos) {
        object["parameters"]["vdmos"] = true;
    }
}

/**
 * @brief   Reads the model of a MOSFET, keeping custom VDMOS enabled when `"vdmos": true` is stored.
 */
std::expected<void, std::string> ReadMOSFETModel(const nlohmann::json &object, Core::Component &component) {
    if (const auto read = ReadModel<MOSFET_MODELS>(object, component); !read) {
        return read;
    }
    auto &mosfet = static_cast<Core::MOSFET &>(component);
    const auto parameters_object = object.find("parameters");
    if (!mosfet.IsCustom() || parameters_object == object.end()) {
        return {};
    }
    bool is_vdmos = false;
    const auto vdmos_read =
        ReadOptionalBool(*parameters_object, "vdmos", is_vdmos, "has a vdmos flag that is not true or false");
    if (!vdmos_read) {
        return std::unexpected(vdmos_read.error());
    }
    if (*vdmos_read) {
        Core::MOSFETParameters parameters = mosfet.GetParameters();
        parameters.IsVdmos = is_vdmos;
        mosfet.SetCustomParameters(parameters);
    }
    return {};
}

void WriteBbdModel(const Core::Component &component, nlohmann::json &object) {
    WriteModel<BBD_MODELS>(component, object);
    const auto &bbd = static_cast<const Core::Bbd &>(component);
    if (bbd.IsCustom()) {
        object["parameters"]["clock_mode"] = Core::GetBbdClockModeName(bbd.GetParameters().ClockMode);
        object["parameters"]["stages"] = bbd.GetParameters().StageCount;
    }
}

std::expected<void, std::string> ReadBbdClockModeField(const nlohmann::json &parameters_object,
                                                       Core::BbdParameters &parameters) {
    if (!parameters_object.contains("clock_mode")) {
        return {};
    }
    const std::optional<std::string> name = ReadString(parameters_object, "clock_mode");
    const std::optional<Core::BbdClockMode> mode =
        name ? Core::ParseBbdClockMode(*name) : std::optional<Core::BbdClockMode>{};
    if (!mode) {
        return std::unexpected("has no valid BBD clock mode");
    }
    parameters.ClockMode = *mode;
    return {};
}

std::expected<void, std::string> ReadBbdStagesField(const nlohmann::json &parameters_object,
                                                    Core::BbdParameters &parameters) {
    const auto found = parameters_object.find("stages");
    if (found == parameters_object.end()) {
        return {};
    }
    if (!found->is_number_integer()) {
        return std::unexpected("has a BBD stage count that is not a positive integer");
    }
    const auto stages = found->get<long long>();
    if (stages <= 0 || stages > std::numeric_limits<int>::max()) {
        return std::unexpected("has a BBD stage count that is not a positive integer");
    }
    parameters.StageCount = static_cast<int>(stages);
    return {};
}

std::expected<void, std::string> ReadBbdModel(const nlohmann::json &object, Core::Component &component) {
    if (const auto read = ReadModel<BBD_MODELS>(object, component); !read) {
        return read;
    }
    auto &bbd = static_cast<Core::Bbd &>(component);
    const auto parameters_object = object.find("parameters");
    if (!bbd.IsCustom() || parameters_object == object.end()) {
        return {};
    }
    Core::BbdParameters parameters = bbd.GetParameters();
    if (const auto read = ReadBbdClockModeField(*parameters_object, parameters); !read) {
        return read;
    }
    if (const auto read = ReadBbdStagesField(*parameters_object, parameters); !read) {
        return read;
    }
    if (!Core::Bbd::IsValidParameters(parameters)) {
        return std::unexpected("has model parameters out of range");
    }
    bbd.SetCustomParameters(parameters);
    return {};
}

void WriteBbdClockDriverModel(const Core::Component &component, nlohmann::json &object) {
    WriteModel<BBD_CLOCK_MODELS>(component, object);
    const auto &driver = static_cast<const Core::BbdClockDriver &>(component);
    if (driver.IsCustom()) {
        object["parameters"]["output_mode"] = Core::GetBbdClockOutputModeName(driver.GetParameters().OutputMode);
    }
}

std::expected<void, std::string> ReadBbdClockOutputModeField(const nlohmann::json &parameters_object,
                                                             Core::BbdClockDriverParameters &parameters) {
    if (!parameters_object.contains("output_mode")) {
        return {};
    }
    const std::optional<std::string> name = ReadString(parameters_object, "output_mode");
    const std::optional<Core::BbdClockOutputMode> mode =
        name ? Core::ParseBbdClockOutputMode(*name) : std::optional<Core::BbdClockOutputMode>{};
    if (!mode) {
        return std::unexpected("has no valid BBD clock driver output mode");
    }
    parameters.OutputMode = *mode;
    return {};
}

std::expected<void, std::string> ReadBbdClockDriverModel(const nlohmann::json &object, Core::Component &component) {
    if (const auto read = ReadModel<BBD_CLOCK_MODELS>(object, component); !read) {
        return read;
    }
    auto &driver = static_cast<Core::BbdClockDriver &>(component);
    const auto parameters_object = object.find("parameters");
    if (!driver.IsCustom() || parameters_object == object.end()) {
        return {};
    }
    Core::BbdClockDriverParameters parameters = driver.GetParameters();
    if (const auto read = ReadBbdClockOutputModeField(*parameters_object, parameters); !read) {
        return read;
    }
    if (!Core::BbdClockDriver::IsValidParameters(parameters)) {
        return std::unexpected("has model parameters out of range");
    }
    driver.SetCustomParameters(parameters);
    return {};
}

void WriteCompanderModel(const Core::Component &component, nlohmann::json &object) {
    WriteModel<COMPANDER_MODELS>(component, object);
    const auto &compander = static_cast<const Core::Compander &>(component);
    object["mode"] = Core::GetCompanderModeName(compander.GetMode());
}

std::expected<void, std::string> ReadCompanderModeField(const nlohmann::json &object, Core::CompanderMode &mode) {
    if (!object.contains("mode")) {
        return {};
    }
    const std::optional<std::string> name = ReadString(object, "mode");
    const std::optional<Core::CompanderMode> parsed =
        name ? Core::ParseCompanderMode(*name) : std::optional<Core::CompanderMode>{};
    if (!parsed) {
        return std::unexpected("has no valid compander mode");
    }
    mode = *parsed;
    return {};
}

std::expected<void, std::string> ReadCompanderModel(const nlohmann::json &object, Core::Component &component) {
    if (const auto read = ReadModel<COMPANDER_MODELS>(object, component); !read) {
        return read;
    }
    auto &compander = static_cast<Core::Compander &>(component);
    Core::CompanderMode mode = Core::CompanderMode::COMPRESSOR;
    if (const auto read = ReadCompanderModeField(object, mode); !read) {
        return read;
    }
    compander.SetMode(mode);
    if (!compander.IsCustom()) {
        return {};
    }
    Core::CompanderParameters parameters = compander.GetParameters();
    parameters.Mode = mode;
    if (!Core::Compander::IsValidParameters(parameters)) {
        return std::unexpected("has model parameters out of range");
    }
    compander.SetCustomParameters(parameters);
    return {};
}

void WriteOtaModel(const Core::Component &component, nlohmann::json &object) {
    WriteModel<OTA_MODELS>(component, object);
    const auto &ota = static_cast<const Core::Ota &>(component);
    if (ota.HasLinearizingDiodes()) {
        object["linearizing_diodes"] = true;
    }
}

std::expected<void, std::string> ReadOtaModel(const nlohmann::json &object, Core::Component &component) {
    if (const auto read = ReadModel<OTA_MODELS>(object, component); !read) {
        return read;
    }
    auto &ota = static_cast<Core::Ota &>(component);
    bool has_diodes = false;
    const auto diodes_read = ReadOptionalBool(object,
                                              "linearizing_diodes",
                                              has_diodes,
                                              "has a linearizing_diodes flag that is not true or false");
    if (!diodes_read) {
        return std::unexpected(diodes_read.error());
    }
    ota.SetLinearizingDiodes(has_diodes);
    if (!ota.IsCustom()) {
        return {};
    }
    Core::OtaParameters parameters = ota.GetParameters();
    parameters.LinearizingDiodes = has_diodes;
    if (!Core::Ota::IsValidParameters(parameters)) {
        return std::unexpected("has model parameters out of range");
    }
    ota.SetCustomParameters(parameters);
    return {};
}

void WriteComparatorModel(const Core::Component &component, nlohmann::json &object) {
    WriteModel<COMPARATOR_MODELS>(component, object);
    const auto &comparator = static_cast<const Core::Comparator &>(component);
    object["output_stage"] = Core::GetComparatorOutputStageName(comparator.GetOutputStage());
}

std::expected<void, std::string> ReadComparatorOutputStageField(const nlohmann::json &object,
                                                                Core::ComparatorOutputStage &stage) {
    if (!object.contains("output_stage")) {
        return {};
    }
    const std::optional<std::string> name = ReadString(object, "output_stage");
    const std::optional<Core::ComparatorOutputStage> parsed =
        name ? Core::ParseComparatorOutputStage(*name) : std::optional<Core::ComparatorOutputStage>{};
    if (!parsed) {
        return std::unexpected("has no valid comparator output_stage");
    }
    stage = *parsed;
    return {};
}

std::expected<void, std::string> ReadComparatorModel(const nlohmann::json &object, Core::Component &component) {
    if (const auto read = ReadModel<COMPARATOR_MODELS>(object, component); !read) {
        return read;
    }
    auto &comparator = static_cast<Core::Comparator &>(component);
    Core::ComparatorOutputStage stage = comparator.GetOutputStage();
    if (const auto read = ReadComparatorOutputStageField(object, stage); !read) {
        return read;
    }
    comparator.SetOutputStage(stage);
    if (!comparator.IsCustom()) {
        return {};
    }
    Core::ComparatorParameters parameters = comparator.GetParameters();
    parameters.OutputStage = stage;
    if (!Core::Comparator::IsValidParameters(parameters)) {
        return std::unexpected("has model parameters out of range");
    }
    comparator.SetCustomParameters(parameters);
    return {};
}

void WriteLinearRegulatorModel(const Core::Component &component, nlohmann::json &object) {
    WriteModel<LINEAR_REGULATOR_MODELS>(component, object);
    const auto &regulator = static_cast<const Core::LinearRegulator &>(component);
    if (regulator.IsCustom()) {
        object["parameters"]["adjustable"] = regulator.GetParameters().IsAdjustable;
    }
}

std::expected<void, std::string> ReadLinearRegulatorModel(const nlohmann::json &object, Core::Component &component) {
    if (const auto read = ReadModel<LINEAR_REGULATOR_MODELS>(object, component); !read) {
        return read;
    }
    auto &regulator = static_cast<Core::LinearRegulator &>(component);
    const auto parameters_object = object.find("parameters");
    if (!regulator.IsCustom() || parameters_object == object.end()) {
        return {};
    }
    bool is_adjustable = false;
    const auto adj_read = ReadOptionalBool(*parameters_object,
                                           "adjustable",
                                           is_adjustable,
                                           "has an adjustable flag that is not true or false");
    if (!adj_read) {
        return std::unexpected(adj_read.error());
    }
    if (*adj_read) {
        Core::LinearRegulatorParameters parameters = regulator.GetParameters();
        parameters.IsAdjustable = is_adjustable;
        regulator.SetCustomParameters(parameters);
    }
    return {};
}

void WriteChargePumpModel(const Core::Component &component, nlohmann::json &object) {
    WriteModel<CHARGE_PUMP_MODELS>(component, object);
    const auto &pump = static_cast<const Core::ChargePump &>(component);
    object["topology"] = Core::GetChargePumpTopologyName(pump.GetTopology());
    object["simulation_mode"] = Core::GetChargePumpSimulationModeName(pump.GetSimulationMode());
    if (pump.IsBoostEnabled()) {
        object["boost"] = true;
    }
}

std::expected<void, std::string> ReadChargePumpTopologyField(const nlohmann::json &object, Core::ChargePump &pump) {
    if (!object.contains("topology")) {
        return {};
    }
    const std::optional<std::string> name = ReadString(object, "topology");
    const std::optional<Core::ChargePumpTopology> topology =
        name ? Core::ParseChargePumpTopology(*name) : std::optional<Core::ChargePumpTopology>{};
    if (!topology) {
        return std::unexpected("has no valid charge pump topology");
    }
    pump.SetTopology(*topology);
    return {};
}

template <typename Pump>
std::expected<void, std::string> ReadChargePumpModeField(const nlohmann::json &object, Pump &pump) {
    if (!object.contains("simulation_mode")) {
        return {};
    }
    const std::optional<std::string> name = ReadString(object, "simulation_mode");
    const std::optional<Core::ChargePumpSimulationMode> mode =
        name ? Core::ParseChargePumpSimulationMode(*name) : std::optional<Core::ChargePumpSimulationMode>{};
    if (!mode) {
        return std::unexpected("has no valid charge pump simulation mode");
    }
    pump.SetSimulationMode(*mode);
    return {};
}

template <typename Pump>
std::expected<void, std::string> ReadChargePumpBoostField(const nlohmann::json &object, Pump &pump) {
    bool is_boost = false;
    const auto boost_read = ReadOptionalBool(object, "boost", is_boost, "has a boost flag that is not true or false");
    if (!boost_read) {
        return std::unexpected(boost_read.error());
    }
    if (is_boost && !pump.SupportsBoost()) {
        return std::unexpected("enables boost on a charge pump model that does not support it");
    }
    pump.SetBoostEnabled(is_boost);
    return {};
}

std::expected<void, std::string> ReadChargePumpModel(const nlohmann::json &object, Core::Component &component) {
    if (const auto read = ReadModel<CHARGE_PUMP_MODELS>(object, component); !read) {
        return read;
    }
    auto &pump = static_cast<Core::ChargePump &>(component);
    if (const auto read = ReadChargePumpTopologyField(object, pump); !read) {
        return read;
    }
    if (const auto read = ReadChargePumpModeField(object, pump); !read) {
        return read;
    }
    if (const auto read = ReadChargePumpBoostField(object, pump); !read) {
        return read;
    }
    if (!Core::ChargePump::IsValidParameters(pump.GetEffectiveParameters())) {
        return std::unexpected("has model parameters out of range");
    }
    return {};
}

void WriteDualRailChargePumpModel(const Core::Component &component, nlohmann::json &object) {
    WriteModel<DUAL_RAIL_CHARGE_PUMP_MODELS>(component, object);
    const auto &pump = static_cast<const Core::DualRailChargePump &>(component);
    object["simulation_mode"] = Core::GetChargePumpSimulationModeName(pump.GetSimulationMode());
    if (pump.IsBoostEnabled()) {
        object["boost"] = true;
    }
}

std::expected<void, std::string> ReadDualRailChargePumpModel(const nlohmann::json &object, Core::Component &component) {
    if (const auto read = ReadModel<DUAL_RAIL_CHARGE_PUMP_MODELS>(object, component); !read) {
        return read;
    }
    auto &pump = static_cast<Core::DualRailChargePump &>(component);
    if (const auto read = ReadChargePumpModeField(object, pump); !read) {
        return read;
    }
    if (const auto read = ReadChargePumpBoostField(object, pump); !read) {
        return read;
    }
    if (!Core::DualRailChargePump::IsValidParameters(pump.GetEffectiveParameters())) {
        return std::unexpected("has model parameters out of range");
    }
    return {};
}

// Op-amp, which also has an input stage and an ideal bandwidth

/**
 * @brief   The ideal op-amp also keeps its bandwidth, and a custom one the name of its input stage, apart from the
 *          numbers.
 */
void WriteOpAmpModel(const Core::Component &component, nlohmann::json &object) {
    WriteModel<OP_AMP_MODELS>(component, object);
    const auto &op_amp = static_cast<const Core::OpAmp &>(component);
    if (op_amp.IsCustom()) {
        object["parameters"]["input"] = Core::GetOpAmpInputStageName(op_amp.GetParameters().InputStage);
    }
    if (op_amp.IsIdeal()) {
        object["gbw"] = op_amp.GetIdealBandwidth();
    }
}

/**
 * @brief   The input stage of a custom op-amp; a file saved before op-amps had one keeps the NPN pair.
 */
std::expected<void, std::string> ReadOpAmpInputStage(const nlohmann::json &object, Core::OpAmp &op_amp) {
    const auto parameters_object = object.find("parameters");
    if (!op_amp.IsCustom() || parameters_object == object.end() || !parameters_object->contains("input")) {
        return {};
    }
    const std::optional<std::string> name = ReadString(*parameters_object, "input");
    const std::optional<Core::OpAmpInputStage> stage =
        name ? Core::FindOpAmpInputStage(*name) : std::optional<Core::OpAmpInputStage>{};
    if (!stage) {
        return std::unexpected("has no valid op-amp input stage");
    }
    Core::OpAmpParameters parameters = op_amp.GetParameters();
    parameters.InputStage = *stage;
    op_amp.SetCustomParameters(parameters);
    return {};
}

/**
 * @brief   Files saved before op-amps had models hold ideal ones, which keep their defaults.
 */
std::expected<void, std::string> ReadOpAmpModel(const nlohmann::json &object, Core::Component &component) {
    auto &op_amp = static_cast<Core::OpAmp &>(component);
    if (object.contains("model")) {
        if (const auto read = ReadModel<OP_AMP_MODELS>(object, op_amp); !read) {
            return read;
        }
        if (const auto read = ReadOpAmpInputStage(object, op_amp); !read) {
            return read;
        }
    }
    double bandwidth = 0.0;
    const std::expected<bool, std::string> has_bandwidth =
        ReadOptionalNumber(object,
                           "gbw",
                           bandwidth,
                           "has a gain-bandwidth product that is not positive",
                           &Core::IsValidIdealBandwidth);
    if (!has_bandwidth) {
        return std::unexpected(has_bandwidth.error());
    }
    if (*has_bandwidth) {
        op_amp.SetIdealBandwidth(bandwidth);
    }
    return {};
}

bool IsOpAmp(const Core::ComponentType type) {
    return type == Core::ComponentType::OP_AMP;
}

/**
 * @struct  ModelFieldCodec
 * @brief   The kinds of part that have a model, and the functions that write and read it.
 */
struct ModelFieldCodec {
    bool (*Matches)(Core::ComponentType);
    void (*Write)(const Core::Component &, nlohmann::json &);
    std::expected<void, std::string> (*Read)(const nlohmann::json &, Core::Component &);
};

constexpr auto MODEL_CODECS = std::to_array<ModelFieldCodec>({
    {&Core::IsDiode, &WriteModel<DIODE_MODELS>, &ReadModel<DIODE_MODELS>},
    {&Core::IsBJT, &WriteModel<BJT_MODELS>, &ReadModel<BJT_MODELS>},
    {&Core::IsMOSFET, &WriteMOSFETModel, &ReadMOSFETModel},
    {&Core::IsJFET, &WriteModel<JFET_MODELS>, &ReadModel<JFET_MODELS>},
    {&Core::IsIGBT, &WriteModel<IGBT_MODELS>, &ReadModel<IGBT_MODELS>},
    {&Core::IsTriode, &WriteModel<TRIODE_MODELS>, &ReadModel<TRIODE_MODELS>},
    {&Core::IsPentode, &WriteModel<PENTODE_MODELS>, &ReadModel<PENTODE_MODELS>},
    {&Core::IsBbd, &WriteBbdModel, &ReadBbdModel},
    {&Core::IsBbdClockDriver, &WriteBbdClockDriverModel, &ReadBbdClockDriverModel},
    {&Core::IsCompander, &WriteCompanderModel, &ReadCompanderModel},
    {&Core::IsOta, &WriteOtaModel, &ReadOtaModel},
    {&Core::IsOtaBuffer, &WriteModel<OTA_BUFFER_MODELS>, &ReadModel<OTA_BUFFER_MODELS>},
    {&Core::IsComparator, &WriteComparatorModel, &ReadComparatorModel},
    {&Core::IsLinearRegulator, &WriteLinearRegulatorModel, &ReadLinearRegulatorModel},
    {&Core::IsChargePump, &WriteChargePumpModel, &ReadChargePumpModel},
    {&Core::IsDualRailChargePump, &WriteDualRailChargePumpModel, &ReadDualRailChargePumpModel},
    {&IsOpAmp, &WriteOpAmpModel, &ReadOpAmpModel},
});

/**
 * @brief   Finds how the model of a kind of part is saved.
 * @return  The codec of the part, or null for a part with no model.
 */
const ModelFieldCodec *FindModelCodec(const Core::ComponentType type) {
    const auto found =
        std::ranges::find_if(MODEL_CODECS, [type](const ModelFieldCodec &codec) { return codec.Matches(type); });
    return found == MODEL_CODECS.end() ? nullptr : &*found;
}

} // namespace

/**
 * @brief   Writes the model of a diode, transistor or op-amp: its name, plus its parameters when custom.
 * @details The ideal op-amp also keeps its bandwidth. Nothing is written for the other parts.
 * @param[in]     component  Part to write.
 * @param[in,out] object     Element object that receives the keys.
 */
void WriteModelFields(const Core::Component &component, nlohmann::json &object) {
    if (const ModelFieldCodec *codec = FindModelCodec(component.GetType())) {
        codec->Write(component, object);
    }
    if (component.SupportsFidelity() && component.GetFidelity() == Core::ComponentFidelity::IDEAL) {
        object["fidelity"] = Core::GetFidelityName(Core::ComponentFidelity::IDEAL);
    }
}

/**
 * @brief   Reads the model of a diode, transistor or op-amp.
 * @param[in]     object     Element object to read.
 * @param[in,out] component  Part that receives the model.
 * @return  Nothing on success, or what is wrong with the model.
 */
std::expected<void, std::string> ReadModelFields(const nlohmann::json &object, Core::Component &component) {
    if (const ModelFieldCodec *codec = FindModelCodec(component.GetType())) {
        if (const auto read = codec->Read(object, component); !read) {
            return read;
        }
    }
    if (!component.SupportsFidelity()) {
        return {};
    }
    const auto found = object.find("fidelity");
    if (found == object.end()) {
        return {};
    }
    if (!found->is_string()) {
        return std::unexpected("has no valid fidelity");
    }
    const std::optional<Core::ComponentFidelity> fidelity =
        Core::ParseComponentFidelity(found->get<std::string_view>());
    if (!fidelity) {
        return std::unexpected("has no valid fidelity");
    }
    if (component.GetType() == Core::ComponentType::OP_AMP) {
        if (*fidelity == Core::ComponentFidelity::IDEAL || component.GetFidelity() == Core::ComponentFidelity::IDEAL) {
            component.SetFidelity(*fidelity);
        }
        return {};
    }
    component.SetFidelity(*fidelity);
    return {};
}

} // namespace GUI
