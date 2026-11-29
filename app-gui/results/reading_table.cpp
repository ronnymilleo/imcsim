/**
 * @file    reading_table.cpp
 * @brief   What the Measurements tab reads: its readings evaluated on the last results, the choices offered for a new
 *          reading, and the table of the readings.
 */

#include "results/reading_table.h"

#include "results/measure_format.h"
#include "results/measure_labels.h"
#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>

namespace GUI {

namespace {

/// The node MeasureTransient() compares the other nodes against.
constexpr int BASE_REFERENCE_NODE = 1;
/// What a reading shows when no analysis with a result measures it, as before the first run of its analysis.
constexpr const char *NO_RESULT_TEXT = "no result";
/// What a reading shows when its trace does not have it, such as a cutoff the response never reaches.
constexpr const char *UNREAD_TEXT = "-";

/**
 * @brief   Adds the columns of one measurement after those of another, keeping only those `is_kept` accepts.
 */
template <typename IsKept>
void AppendColumns(Measurement &measured, Measurement added, const IsKept &is_kept) {
    for (std::size_t index = 0; index < added.Columns.size() && index < added.Values.size(); ++index) {
        if (is_kept(added.Columns[index])) {
            measured.Columns.push_back(std::move(added.Columns[index]));
            measured.Values.push_back(added.Values[index]);
        }
    }
}

void AppendAllColumns(Measurement &measured, Measurement added) {
    AppendColumns(measured, std::move(added), [](const MeasureColumn &) { return true; });
}

/**
 * @brief   The reference nodes the readings compare against, other than the one MeasureTransient() already compares
 *          with, each once.
 */
std::vector<int> ListOtherReferences(const std::span<const MeasureColumn> readings) {
    std::vector<int> references;
    for (const MeasureColumn &reading : readings) {
        const int reference = reading.ReferenceNode;
        if (IsComparedMeasure(reading.Kind) && reference > 0 && reference != BASE_REFERENCE_NODE
            && !std::ranges::contains(references, reference)) {
            references.push_back(reference);
        }
    }
    return references;
}

/**
 * @brief   The transient readings, with the comparisons against every reference node the readings ask for.
 */
void AppendTransient(Measurement &measured,
                     const Core::Transient &transient,
                     const std::span<const MeasureColumn> readings) {
    AppendAllColumns(measured, MeasureTransient(transient));
    for (const int reference : ListOtherReferences(readings)) {
        // The other readings of this measurement repeat those against the base reference node
        AppendColumns(measured, MeasureTransientWithReference(transient, reference), [reference](const auto &column) {
            return column.ReferenceNode == reference;
        });
    }
}

ResultCell MakeReadingCell(const Measurement &measured, const MeasureColumn &reading) {
    const auto found = std::ranges::find(measured.Columns, reading);
    const auto index = static_cast<std::size_t>(found - measured.Columns.begin());
    if (found == measured.Columns.end() || index >= measured.Values.size()) {
        return MakeTextCell(NO_RESULT_TEXT);
    }
    const std::optional<double> value = measured.Values[index];
    if (!value) {
        return MakeTextCell(UNREAD_TEXT);
    }
    // The Unit column holds the unit, which still picks how the number is written
    return {.Text = FormatMeasureNumber(*value, GetColumnUnit(reading)), .Value = value};
}

} // namespace

/**
 * @brief   Tells whether some analysis a reading can be read in has a result.
 * @param[in] sources  The last results.
 * @return  True with a transient, an AC sweep, a DC sweep or an operating point.
 */
bool HasReadingSource(const ReadingSources &sources) {
    return sources.Transient != nullptr || sources.ACSweep != nullptr || sources.DCSweep != nullptr
        || sources.OperatingPoint != nullptr;
}

/**
 * @brief   Tells whether the Measurements tab has something to show, which puts it on the tab bar.
 * @param[in] readings  What the tab reads.
 * @param[in] sources   The last results.
 * @return  True when there is at least one reading and some analysis it can be read in has a result.
 */
bool CanShowReadings(const std::span<const MeasureColumn> readings, const ReadingSources &sources) {
    return !readings.empty() && HasReadingSource(sources);
}

/**
 * @brief   Measures every result a reading can be read in, with the evaluators of the Monte Carlo analysis.
 * @param[in] sources   The last results.
 * @param[in] readings  What the tab reads, whose reference nodes add the comparisons they need.
 * @return  The columns of the transient, then of the AC sweep, the DC sweep and the operating point, so a quantity
 *          two analyses measure, such as the mean of a node, is found in the transient first.
 */
Measurement MeasureReadingSources(const ReadingSources &sources, const std::span<const MeasureColumn> readings) {
    Measurement measured;
    if (sources.Transient != nullptr) {
        AppendTransient(measured, *sources.Transient, readings);
    }
    if (sources.ACSweep != nullptr) {
        AppendAllColumns(measured, MeasureACSweep(*sources.ACSweep));
    }
    if (sources.DCSweep != nullptr) {
        AppendAllColumns(measured, MeasureDCSweep(*sources.DCSweep));
    }
    if (sources.OperatingPoint != nullptr) {
        AppendAllColumns(measured, MeasureOperatingPoint(*sources.OperatingPoint));
    }
    return measured;
}

/**
 * @brief   Lists the node voltages and currents a new reading can be taken on.
 * @param[in] measured  What the last results measured.
 * @return  The nodes in rising order, then the currents in the order they were measured, each once.
 */
std::vector<MeasurementTarget> ListReadingTargets(const Measurement &measured) {
    std::vector<MeasurementTarget> nodes;
    std::vector<MeasurementTarget> currents;
    for (const MeasureColumn &column : measured.Columns) {
        const MeasurementTarget target = GetColumnTarget(column);
        std::vector<MeasurementTarget> &list = target.Node ? nodes : currents;
        if (!std::ranges::contains(list, target)) {
            list.push_back(target);
        }
    }
    std::ranges::sort(nodes, {}, [](const MeasurementTarget &target) { return *target.Node; });
    nodes.insert(nodes.end(), currents.begin(), currents.end());
    return nodes;
}

/**
 * @brief   Lists the quantities the last results measure on a node or a current.
 * @param[in] measured  What the last results measured.
 * @param[in] target    The node or the current.
 * @return  The quantities in the order they were measured, each once; a node is offered the comparisons the others
 *          have, since a reading may compare it against any of them.
 */
std::vector<MeasureKind> ListReadingKinds(const Measurement &measured, const MeasurementTarget &target) {
    std::vector<MeasureKind> kinds;
    for (const MeasureColumn &column : measured.Columns) {
        const bool is_offered =
            GetColumnTarget(column) == target || (target.Node.has_value() && IsComparedMeasure(column.Kind));
        if (is_offered && !std::ranges::contains(kinds, column.Kind)) {
            kinds.push_back(column.Kind);
        }
    }
    return kinds;
}

/**
 * @brief   Lists the nodes a reading of a node can compare it against.
 * @param[in] measured  What the last results measured.
 * @param[in] node      The node read.
 * @return  Every other node, in rising order.
 */
std::vector<int> ListReferenceNodes(const Measurement &measured, const int node) {
    std::vector<int> nodes;
    for (const MeasurementTarget &target : ListReadingTargets(measured)) {
        if (target.Node && *target.Node != node) {
            nodes.push_back(*target.Node);
        }
    }
    return nodes;
}

/**
 * @brief   Fits the reading being picked to what the last results offer, so its pickers always show a valid choice.
 * @param[in] measured  What the last results measured.
 * @param[in] draft     The reading as picked so far.
 * @return  The draft, with the first choice in place of a node, current, quantity or reference node the results do
 *          not offer; none when they offer nothing to read.
 */
std::optional<MeasureColumn> FitReadingDraft(const Measurement &measured, const MeasureColumn &draft) {
    const std::vector<MeasurementTarget> targets = ListReadingTargets(measured);
    if (targets.empty()) {
        return std::nullopt;
    }
    const MeasurementTarget drafted = GetColumnTarget(draft);
    const MeasurementTarget target = std::ranges::contains(targets, drafted) ? drafted : targets.front();
    const std::vector<MeasureKind> kinds = ListReadingKinds(measured, target);
    if (kinds.empty()) {
        return std::nullopt;
    }
    MeasureColumn fitted{.Node = target.Node.value_or(0),
                         .Kind = std::ranges::contains(kinds, draft.Kind) ? draft.Kind : kinds.front(),
                         .Current = target.Current,
                         .ReferenceNode = 0};
    if (IsComparedMeasure(fitted.Kind)) {
        const std::vector<int> references = ListReferenceNodes(measured, fitted.Node);
        if (references.empty()) {
            return std::nullopt;
        }
        fitted.ReferenceNode =
            std::ranges::contains(references, draft.ReferenceNode) ? draft.ReferenceNode : references.front();
    }
    return fitted;
}

/**
 * @brief   Lays the readings out as a table, to show, copy or export.
 * @param[in] readings      What the tab reads.
 * @param[in] measured      What the last results measured.
 * @param[in] connectivity  The names of nets, which the nodes are labelled by.
 * @return  The columns Target, Measure, Value and Unit, and a row per reading in its order; the value holds the
 *          number in SI units, or reads "-" when the trace does not have it and "no result" when no result measures
 *          it.
 */
ResultTable TabulateReadings(const std::span<const MeasureColumn> readings,
                             const Measurement &measured,
                             const Connectivity &connectivity) {
    ResultTable table{.Columns = {"Target", "Measure", "Value", "Unit"}, .Rows = {}};
    for (const MeasureColumn &reading : readings) {
        table.Rows.push_back({MakeTextCell(LabelMeasureTrace(reading, connectivity)),
                              MakeTextCell(LabelMeasureKind(reading, connectivity)),
                              MakeReadingCell(measured, reading),
                              MakeTextCell(GetColumnUnit(reading))});
    }
    return table;
}

} // namespace GUI
