/**
 * @file    reading_definition.h
 * @brief   The quantities measured on a node voltage or a current, and a reading of one as the schematic keeps it.
 */

#ifndef IMCSIM_READING_DEFINITION_H
#define IMCSIM_READING_DEFINITION_H

#include "schematic/voltage_probes.h"
#include <optional>
#include <string>
#include <string_view>

namespace GUI {

/**
 * @enum    MeasureKind
 * @brief   What is measured after an analysis: the readings of the oscilloscope for a transient, of the Bode plot for
 *          an AC sweep and of the curve tracer for a DC sweep on the voltage of a node, and the DC value of a node
 *          voltage or a current for an operating point.
 */
enum class MeasureKind {
    MEAN,
    RMS,
    PEAK_TO_PEAK,
    FREQUENCY,
    DUTY_CYCLE,
    RISE_TIME,
    FALL_TIME,
    SLEW_RATE,
    OVERSHOOT,
    SETTLING_TIME,
    CROSSING_TIME,
    PROPAGATION_DELAY,
    TRACE_RATIO,
    PEAK_GAIN,
    PEAK_FREQUENCY,
    LOWER_CUTOFF,
    UPPER_CUTOFF,
    UNITY_GAIN_FREQUENCY,
    PHASE_MARGIN,
    MINIMUM,
    MAXIMUM,
    DC_VOLTAGE,
    DC_CURRENT,
};

/**
 * @struct  MeasureColumn
 * @brief   One quantity measured on one node, or on one current, optionally relative to a reference node.
 */
struct MeasureColumn {
    int Node = 0;
    MeasureKind Kind = MeasureKind::MEAN;
    /// The current measured, as the results name it, such as "R1" or "Q1.C"; empty for a quantity of a node.
    std::string Current;
    int ReferenceNode = 0; ///< Non-zero when Kind compares Node against another node (delay or amplitude ratio).

    /**
     * @brief   Checks whether two MeasureColumn instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const MeasureColumn &) const = default;
};

/**
 * @struct  ReadingDefinition
 * @brief   A quantity the Measurements tab reads after each run, with its nodes kept by their points, as the voltage
 *          probes are, so it follows its nets when the nodes are numbered again.
 */
struct ReadingDefinition {
    VoltageProbe Node; ///< The node read; no points for a reading of a current.
    /// The current read, as the results name it, such as "R1" or "Q1.C"; empty for a reading of a node.
    std::string Current;
    MeasureKind Kind = MeasureKind::MEAN;
    VoltageProbe ReferenceNode; ///< The node compared against; no points for a kind that compares with none.
};

// Kinds
const char *GetMeasureName(MeasureKind kind);
const char *GetMeasureUnit(MeasureKind kind);
const char *GetMeasureKey(MeasureKind kind);
[[nodiscard]] std::optional<MeasureKind> ParseMeasureKey(std::string_view key);
bool IsComparedMeasure(MeasureKind kind);

} // namespace GUI

#endif // IMCSIM_READING_DEFINITION_H
