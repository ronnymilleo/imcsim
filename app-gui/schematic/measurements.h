/**
 * @file    measurements.h
 * @brief   The traces the plots show: measured voltages and currents, math channels and logic buses, and the readings
 *          of the Measurements tab.
 */

#ifndef IMCSIM_MEASUREMENTS_H
#define IMCSIM_MEASUREMENTS_H

#include "schematic/connectivity.h"
#include "schematic/logic_bus_definition.h"
#include "schematic/math_channel_definition.h"
#include "schematic/reading_definition.h"
#include "schematic/schematic_file.h"
#include "schematic/voltage_probes.h"
#include <cstddef>
#include <set>
#include <string>
#include <vector>

namespace GUI {

/**
 * @class   Measurements
 * @brief   What the plots show of a schematic, kept by key (node number or current name) across edits.
 * @details Measurements are view state shared by the editor and the plots: they are saved with the file, so it opens
 *          ready to plot, but they stay out of the history and changing them does not count as an unsaved change.
 *          Voltages are probes kept by the points of their node, since small edits rarely renumber nodes and the
 *          probes follow when they do; the operations that need the nodes take the schematic's connectivity. The
 *          readings keep their nodes the same way, each on its own, so two readings of one node stay two.
 */
class Measurements {
public:
    // Voltages
    bool IsVoltageMeasured(int node) const;
    void SetVoltageMeasured(int node, bool measured, const Connectivity &connectivity);
    void FollowNodes(const Connectivity &connectivity);
    void ClearVoltageProbes();

    // Currents
    bool IsCurrentMeasured(const std::string &name) const;
    void SetCurrentMeasured(const std::string &name, bool measured);
    void RenamePart(const std::string &old_name, const std::string &new_name);

    // Math channels
    const std::vector<MathChannel> &GetMathChannels() const;
    void SetMathChannels(std::vector<MathChannel> channels);

    // Logic buses
    const std::vector<LogicBus> &GetBuses() const;
    void SetBuses(std::vector<LogicBus> buses);

    // Readings
    std::vector<MeasureColumn> ListReadings() const;
    void AddReading(const MeasureColumn &reading, const Connectivity &connectivity);
    void RemoveReading(std::size_t index);

    // Files
    void Clear();
    SavedMeasurements Save(const Connectivity &connectivity) const;
    void Restore(const SavedMeasurements &measurements, const Connectivity &connectivity);

private:
    std::vector<VoltageProbe> m_VoltageProbes; ///< Probes on nodes.
    std::set<std::string> m_MeasuredCurrents;  ///< Current names such as "R1" or "Q1.C".
    std::vector<MathChannel> m_MathChannels;
    std::vector<LogicBus> m_Buses;             ///< Logic signals the transient plot reads together as numbers.
    std::vector<ReadingDefinition> m_Readings; ///< What the Measurements tab reads, in the order it was added.
};

} // namespace GUI

#endif // IMCSIM_MEASUREMENTS_H
