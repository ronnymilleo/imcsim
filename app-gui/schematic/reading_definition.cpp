/**
 * @file    reading_definition.cpp
 * @brief   The quantities measured on a node voltage or a current, and a reading of one as the schematic keeps it.
 */

#include "schematic/reading_definition.h"

#include <algorithm>
#include <array>

namespace GUI {

namespace {

/// Name of a quantity the table of traits does not list.
constexpr const char *UNKNOWN_MEASURE_NAME = "";
/// Unit of a quantity the table of traits does not list: a node voltage, as most quantities are.
constexpr const char *DEFAULT_MEASURE_UNIT = "V";
/// Key of a quantity the table of traits does not list, which no file reads back.
constexpr const char *UNKNOWN_MEASURE_KEY = "";

/**
 * @struct  MeasureTraits
 * @brief   How a measured quantity is named, in which unit it is read on a node voltage trace and how a file keeps it.
 */
struct MeasureTraits {
    MeasureKind Kind;
    const char *Name;
    const char *Unit; ///< Empty for a dimensionless ratio.
    const char *Key;  ///< Name of the quantity in a file, which must never change.
    bool IsCompared;  ///< Whether the quantity compares a node against a reference node.
};

constexpr auto MEASURE_TRAITS = std::to_array<MeasureTraits>({
    {.Kind = MeasureKind::MEAN, .Name = "Mean", .Unit = "V", .Key = "mean", .IsCompared = false},
    {.Kind = MeasureKind::RMS, .Name = "RMS", .Unit = "V", .Key = "rms", .IsCompared = false},
    {.Kind = MeasureKind::PEAK_TO_PEAK,
     .Name = "Peak to peak",
     .Unit = "V",
     .Key = "peak_to_peak",
     .IsCompared = false},
    {.Kind = MeasureKind::FREQUENCY, .Name = "Frequency", .Unit = "Hz", .Key = "frequency", .IsCompared = false},
    {.Kind = MeasureKind::DUTY_CYCLE, .Name = "Duty cycle", .Unit = "%", .Key = "duty_cycle", .IsCompared = false},
    {.Kind = MeasureKind::RISE_TIME, .Name = "Rise time", .Unit = "s", .Key = "rise_time", .IsCompared = false},
    {.Kind = MeasureKind::FALL_TIME, .Name = "Fall time", .Unit = "s", .Key = "fall_time", .IsCompared = false},
    {.Kind = MeasureKind::SLEW_RATE, .Name = "Slew rate", .Unit = "V/s", .Key = "slew_rate", .IsCompared = false},
    {.Kind = MeasureKind::OVERSHOOT, .Name = "Overshoot", .Unit = "%", .Key = "overshoot", .IsCompared = false},
    {.Kind = MeasureKind::SETTLING_TIME,
     .Name = "Settling time",
     .Unit = "s",
     .Key = "settling_time",
     .IsCompared = false},
    {.Kind = MeasureKind::CROSSING_TIME,
     .Name = "50% crossing",
     .Unit = "s",
     .Key = "crossing_time",
     .IsCompared = false},
    {.Kind = MeasureKind::PROPAGATION_DELAY,
     .Name = "Propagation delay",
     .Unit = "s",
     .Key = "propagation_delay",
     .IsCompared = true},
    {.Kind = MeasureKind::TRACE_RATIO, .Name = "Amplitude ratio", .Unit = "", .Key = "trace_ratio", .IsCompared = true},
    {.Kind = MeasureKind::PEAK_GAIN, .Name = "Peak gain", .Unit = "dB", .Key = "peak_gain", .IsCompared = false},
    {.Kind = MeasureKind::PEAK_FREQUENCY,
     .Name = "Peak frequency",
     .Unit = "Hz",
     .Key = "peak_frequency",
     .IsCompared = false},
    {.Kind = MeasureKind::LOWER_CUTOFF,
     .Name = "Lower -3 dB frequency",
     .Unit = "Hz",
     .Key = "lower_cutoff",
     .IsCompared = false},
    {.Kind = MeasureKind::UPPER_CUTOFF,
     .Name = "Upper -3 dB frequency",
     .Unit = "Hz",
     .Key = "upper_cutoff",
     .IsCompared = false},
    {.Kind = MeasureKind::UNITY_GAIN_FREQUENCY,
     .Name = "Unity-gain frequency",
     .Unit = "Hz",
     .Key = "unity_gain_frequency",
     .IsCompared = false},
    {.Kind = MeasureKind::PHASE_MARGIN,
     .Name = "Phase margin",
     .Unit = "°",
     .Key = "phase_margin",
     .IsCompared = false},
    {.Kind = MeasureKind::MINIMUM, .Name = "Minimum", .Unit = "V", .Key = "minimum", .IsCompared = false},
    {.Kind = MeasureKind::MAXIMUM, .Name = "Maximum", .Unit = "V", .Key = "maximum", .IsCompared = false},
    {.Kind = MeasureKind::DC_VOLTAGE, .Name = "DC voltage", .Unit = "V", .Key = "dc_voltage", .IsCompared = false},
    {.Kind = MeasureKind::DC_CURRENT, .Name = "DC current", .Unit = "A", .Key = "dc_current", .IsCompared = false},
});

/**
 * @brief   Finds how a measured quantity is named and read.
 * @return  Its entry in MEASURE_TRAITS, or null when the table does not list it.
 */
const MeasureTraits *FindMeasureTraits(const MeasureKind kind) {
    const auto traits = std::ranges::find(MEASURE_TRAITS, kind, &MeasureTraits::Kind);
    return traits != MEASURE_TRAITS.end() ? &*traits : nullptr;
}

} // namespace

/**
 * @brief   Names a measured quantity, as the panel and the table headers show it.
 * @param[in] kind  Quantity to name.
 * @return  Such as "Mean" or "Upper -3 dB frequency".
 */
const char *GetMeasureName(const MeasureKind kind) {
    const MeasureTraits *traits = FindMeasureTraits(kind);
    return traits != nullptr ? traits->Name : UNKNOWN_MEASURE_NAME;
}

/**
 * @brief   Gives the unit of a measured quantity for a node voltage trace.
 * @param[in] kind  Quantity to give the unit of.
 * @return  "V", "A", "Hz", "s", "%", "V/s", "dB", the degree sign, or empty for a dimensionless ratio.
 */
const char *GetMeasureUnit(const MeasureKind kind) {
    const MeasureTraits *traits = FindMeasureTraits(kind);
    return traits != nullptr ? traits->Unit : DEFAULT_MEASURE_UNIT;
}

/**
 * @brief   Gives the name a file keeps a measured quantity by.
 * @param[in] kind  Quantity to name.
 * @return  Such as "mean" or "upper_cutoff".
 */
const char *GetMeasureKey(const MeasureKind kind) {
    const MeasureTraits *traits = FindMeasureTraits(kind);
    return traits != nullptr ? traits->Key : UNKNOWN_MEASURE_KEY;
}

/**
 * @brief   Finds the measured quantity a file names.
 * @param[in] key  Name as GetMeasureKey() gives it.
 * @return  The quantity, or none for a name no quantity has.
 */
std::optional<MeasureKind> ParseMeasureKey(const std::string_view key) {
    const auto traits =
        std::ranges::find_if(MEASURE_TRAITS, [key](const MeasureTraits &entry) { return entry.Key == key; });
    return traits != MEASURE_TRAITS.end() ? std::optional(traits->Kind) : std::nullopt;
}

/**
 * @brief   Tells whether a quantity compares a node against a reference node, as the propagation delay does.
 * @param[in] kind  Quantity.
 * @return  True for the propagation delay and the amplitude ratio.
 */
bool IsComparedMeasure(const MeasureKind kind) {
    const MeasureTraits *traits = FindMeasureTraits(kind);
    return traits != nullptr && traits->IsCompared;
}

} // namespace GUI
