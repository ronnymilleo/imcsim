/**
 * @file    monte_carlo_results.cpp
 * @brief   What a Monte Carlo analysis keeps of every run: the values drawn, what the run measured, and the statistics
 *          and histogram over the runs.
 */

#include "results/monte_carlo_results.h"

#include "results/trace_events.h"
#include "results/trace_statistics.h"
#include "spice/spice_value.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <numeric>
#include <string_view>

namespace GUI {

namespace {

/// Samples closer than this fraction of their size are the same reading with rounding noise.
constexpr double NOISE_FRACTION = 1e-6;
/// Differences below these are too small to read in the unit of the quantity: a microvolt, a millihertz, a thousandth
/// of a decibel or of a degree, such as the -0.0001 dB of a filter far below its corner.
constexpr double VOLTAGE_FLOOR = 1e-6;
/// A nanoampere, as small a difference of current as the voltage floor is of voltage across a kilohm.
constexpr double CURRENT_FLOOR = 1e-9;
constexpr double FREQUENCY_FLOOR = 1e-3;
constexpr double TIME_FLOOR = 1e-15;
constexpr double RATIO_FLOOR = 1e-6;
constexpr double LOGARITHMIC_FLOOR = 1e-3;
constexpr double LOWER_PERCENTILE = 0.01;
constexpr double UPPER_PERCENTILE = 0.99;
constexpr std::size_t MIN_BIN_COUNT = 5;
constexpr std::size_t MAX_BIN_COUNT = 40;
/// How many failed runs the warning names before it counts the rest.
constexpr std::size_t MAX_LISTED_FAILURES = 10;
constexpr double MIN_HISTOGRAM_HALF_WIDTH = 1e-12;
constexpr double RELATIVE_HISTOGRAM_HALF_WIDTH = 1e-3;
constexpr std::size_t STATISTICS_READING_COUNT = 6;
constexpr std::size_t EVENT_READING_COUNT = 7;
/// Name of a quantity the table of traits does not list.
constexpr const char *UNKNOWN_MEASURE_NAME = "";
/// Unit of a quantity the table of traits does not list: a node voltage, as most quantities are.
constexpr const char *DEFAULT_MEASURE_UNIT = "V";

/**
 * @struct  Reading
 * @brief   One quantity read from a trace, before it becomes a column of the measurement.
 */
struct Reading {
    MeasureKind Kind;
    std::optional<double> Value; ///< Empty when the trace does not show the quantity.
};

/**
 * @struct  MeasureTraits
 * @brief   How a measured quantity is named and in which unit it is read on a node voltage trace.
 */
struct MeasureTraits {
    MeasureKind Kind;
    const char *Name;
    const char *Unit; ///< Empty for a dimensionless ratio.
};

constexpr auto MEASURE_TRAITS = std::to_array<MeasureTraits>({
    {.Kind = MeasureKind::MEAN, .Name = "Mean", .Unit = "V"},
    {.Kind = MeasureKind::RMS, .Name = "RMS", .Unit = "V"},
    {.Kind = MeasureKind::PEAK_TO_PEAK, .Name = "Peak to peak", .Unit = "V"},
    {.Kind = MeasureKind::FREQUENCY, .Name = "Frequency", .Unit = "Hz"},
    {.Kind = MeasureKind::DUTY_CYCLE, .Name = "Duty cycle", .Unit = "%"},
    {.Kind = MeasureKind::RISE_TIME, .Name = "Rise time", .Unit = "s"},
    {.Kind = MeasureKind::FALL_TIME, .Name = "Fall time", .Unit = "s"},
    {.Kind = MeasureKind::SLEW_RATE, .Name = "Slew rate", .Unit = "V/s"},
    {.Kind = MeasureKind::OVERSHOOT, .Name = "Overshoot", .Unit = "%"},
    {.Kind = MeasureKind::SETTLING_TIME, .Name = "Settling time", .Unit = "s"},
    {.Kind = MeasureKind::CROSSING_TIME, .Name = "50% crossing", .Unit = "s"},
    {.Kind = MeasureKind::PROPAGATION_DELAY, .Name = "Propagation delay", .Unit = "s"},
    {.Kind = MeasureKind::TRACE_RATIO, .Name = "Amplitude ratio", .Unit = ""},
    {.Kind = MeasureKind::PEAK_GAIN, .Name = "Peak gain", .Unit = "dB"},
    {.Kind = MeasureKind::PEAK_FREQUENCY, .Name = "Peak frequency", .Unit = "Hz"},
    {.Kind = MeasureKind::LOWER_CUTOFF, .Name = "Lower -3 dB frequency", .Unit = "Hz"},
    {.Kind = MeasureKind::UPPER_CUTOFF, .Name = "Upper -3 dB frequency", .Unit = "Hz"},
    {.Kind = MeasureKind::UNITY_GAIN_FREQUENCY, .Name = "Unity-gain frequency", .Unit = "Hz"},
    {.Kind = MeasureKind::PHASE_MARGIN, .Name = "Phase margin", .Unit = "°"},
    {.Kind = MeasureKind::MINIMUM, .Name = "Minimum", .Unit = "V"},
    {.Kind = MeasureKind::MAXIMUM, .Name = "Maximum", .Unit = "V"},
    {.Kind = MeasureKind::DC_VOLTAGE, .Name = "DC voltage", .Unit = "V"},
    {.Kind = MeasureKind::DC_CURRENT, .Name = "DC current", .Unit = "A"},
});

void AddColumn(Measurement &measurement, const int node, const MeasureKind kind, const std::optional<double> value) {
    measurement.Columns.push_back({.Node = node, .Kind = kind});
    measurement.Values.push_back(value);
}

/**
 * @brief   The oscilloscope readings of a trace, in the order the table lists them.
 * @param[in] statistics  What the trace measured, or none when it was too short to measure.
 * @return  One reading per quantity; every value is empty when there are no statistics.
 */
std::array<Reading, STATISTICS_READING_COUNT> GetStatisticsReadings(const std::optional<TraceStatistics> &statistics) {
    const TraceStatistics measured = statistics.value_or(TraceStatistics{});
    std::array<Reading, STATISTICS_READING_COUNT> readings = {{
        {.Kind = MeasureKind::MEAN, .Value = measured.Mean},
        {.Kind = MeasureKind::RMS, .Value = measured.RMS},
        {.Kind = MeasureKind::PEAK_TO_PEAK, .Value = measured.PeakToPeak},
        {.Kind = MeasureKind::MINIMUM, .Value = measured.Minimum},
        {.Kind = MeasureKind::MAXIMUM, .Value = measured.Maximum},
        {.Kind = MeasureKind::FREQUENCY, .Value = measured.Frequency},
    }};
    if (!statistics) {
        for (Reading &reading : readings) {
            reading.Value.reset();
        }
    }
    return readings;
}

/**
 * @brief   The event readings of a trace, in the order the table lists them.
 * @param[in] events  What the trace measured, or none when it was too short to measure.
 * @return  One reading per quantity; every value is empty when there are no events.
 */
std::array<Reading, EVENT_READING_COUNT> GetEventReadings(const std::optional<TransientEvents> &events) {
    // Every event of a default TransientEvents is empty, so missing events need no special case
    const TransientEvents measured = events.value_or(TransientEvents{});
    return {{
        {.Kind = MeasureKind::DUTY_CYCLE, .Value = measured.DutyCycle},
        {.Kind = MeasureKind::RISE_TIME, .Value = measured.RiseTime},
        {.Kind = MeasureKind::FALL_TIME, .Value = measured.FallTime},
        {.Kind = MeasureKind::SLEW_RATE, .Value = measured.SlewRate},
        {.Kind = MeasureKind::OVERSHOOT, .Value = measured.Overshoot},
        {.Kind = MeasureKind::SETTLING_TIME, .Value = measured.SettlingTime},
        {.Kind = MeasureKind::CROSSING_TIME, .Value = measured.CrossingTime},
    }};
}

void AddTraceReadings(Measurement &measurement,
                      const int node,
                      const std::string &current,
                      const std::span<const double> times,
                      const std::span<const double> values) {
    std::optional<TraceStatistics> statistics;
    std::optional<TransientEvents> events;
    if (values.size() == times.size() && times.size() >= 2) {
        statistics = ComputeTraceStatistics(times, values, times.front(), times.back());
        events = ComputeTransientEvents(times, values, times.front(), times.back());
    }
    const auto push = [&](const Reading &reading) {
        measurement.Columns.push_back({.Node = node, .Kind = reading.Kind, .Current = current});
        measurement.Values.push_back(reading.Value);
    };
    std::ranges::for_each(GetStatisticsReadings(statistics), push);
    std::ranges::for_each(GetEventReadings(events), push);
}

/**
 * @brief   Linear interpolation between the closest samples of the sorted list, as spreadsheets do.
 */
double InterpolatePercentile(const std::vector<double> &sorted, const double fraction) {
    const double position = fraction * static_cast<double>(sorted.size() - 1);
    const std::size_t below = static_cast<std::size_t>(std::floor(position));
    const std::size_t above = std::min(below + 1, sorted.size() - 1);
    return sorted[below] + (sorted[above] - sorted[below]) * (position - static_cast<double>(below));
}

/**
 * @brief   The value to order a run by, or none when it has no such value, which sorts the run last.
 */
std::optional<double> GetSortValue(const MonteCarloRun &run, const RunSort &sort, const std::size_t run_number) {
    switch (sort.By) {
    case RunSort::Key::PART:
        return sort.Index < run.Values.size() ? std::optional<double>(run.Values[sort.Index]) : std::nullopt;
    case RunSort::Key::MEASURE:
        return sort.Index < run.Measures.size() ? run.Measures[sort.Index] : std::nullopt;
    case RunSort::Key::RUN:
    default:
        return static_cast<double>(run_number);
    }
}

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
 * @brief   Reads each node and component current of a transient over the whole run, using node 1 as the two-trace
 *          reference when two or more non-ground nodes exist.
 * @param[in] transient  The result of one run.
 * @return  Oscilloscope, event and two-trace readings for every node (except ground) and every component current.
 */
Measurement MeasureTransient(const Core::Transient &transient) {
    return MeasureTransientWithReference(transient, 1);
}

/**
 * @brief   Reads each node and component current of a transient over the whole run, comparing other nodes against
 *          `reference_node` for propagation delay and amplitude ratio.
 * @param[in] transient       The result of one run.
 * @param[in] reference_node  1-based node index used as the reference for two-trace readings when valid.
 * @return  Oscilloscope, event and two-trace readings for every node (except ground) and every component current.
 */
Measurement MeasureTransientWithReference(const Core::Transient &transient, const int reference_node) {
    Measurement measurement;
    const bool has_valid_reference =
        reference_node >= 1 && static_cast<std::size_t>(reference_node) < transient.NodeVoltages.size()
        && transient.NodeVoltages[static_cast<std::size_t>(reference_node)].size() == transient.Times.size()
        && transient.Times.size() >= 2;
    for (std::size_t node = 1; node < transient.NodeVoltages.size(); ++node) {
        const std::vector<double> &voltages = transient.NodeVoltages[node];
        const int number = static_cast<int>(node);
        AddTraceReadings(measurement, number, {}, transient.Times, voltages);
        if (has_valid_reference && number != reference_node) {
            const std::vector<double> &ref_voltages = transient.NodeVoltages[static_cast<std::size_t>(reference_node)];
            const bool has_samples = voltages.size() == transient.Times.size();
            const std::optional<double> delay = has_samples ? ComputePropagationDelay(transient.Times,
                                                                                      ref_voltages,
                                                                                      voltages,
                                                                                      transient.Times.front(),
                                                                                      transient.Times.back())
                                                            : std::nullopt;
            const std::optional<double> ratio = has_samples ? ComputeTraceRatio(transient.Times,
                                                                                ref_voltages,
                                                                                voltages,
                                                                                transient.Times.front(),
                                                                                transient.Times.back())
                                                            : std::nullopt;
            measurement.Columns.push_back(
                {.Node = number, .Kind = MeasureKind::PROPAGATION_DELAY, .ReferenceNode = reference_node});
            measurement.Values.push_back(delay);
            measurement.Columns.push_back(
                {.Node = number, .Kind = MeasureKind::TRACE_RATIO, .ReferenceNode = reference_node});
            measurement.Values.push_back(ratio);
        }
    }
    for (const Core::ComponentTrace &current : transient.Currents) {
        AddTraceReadings(measurement, 0, current.Name, transient.Times, current.Values);
    }
    return measurement;
}

/**
 * @brief   Reads each node of an AC sweep the way the Bode statistics do, over the whole sweep.
 * @param[in] sweep  The result of one run.
 * @return  The cutoffs, the peak gain and its frequency, the unity-gain frequency and the phase margin of every node
 *          but ground; the upper cutoff comes first, which is what a low-pass filter is read by.
 */
Measurement MeasureACSweep(const Core::ACSweep &sweep) {
    Measurement measurement;
    for (std::size_t node = 1; node < sweep.NodeMagnitudesDecibels.size(); ++node) {
        const std::vector<double> &magnitudes = sweep.NodeMagnitudesDecibels[node];
        std::optional<BodeStatistics> statistics;
        if (magnitudes.size() == sweep.Frequencies.size() && node < sweep.NodePhasesDegrees.size()
            && sweep.NodePhasesDegrees[node].size() == magnitudes.size() && magnitudes.size() >= 2) {
            statistics = ComputeBodeStatistics(sweep.Frequencies,
                                               magnitudes,
                                               sweep.NodePhasesDegrees[node],
                                               sweep.Frequencies.front(),
                                               sweep.Frequencies.back());
        }
        const int number = static_cast<int>(node);
        AddColumn(measurement, number, MeasureKind::UPPER_CUTOFF, statistics ? statistics->UpperCutoff : std::nullopt);
        AddColumn(measurement, number, MeasureKind::LOWER_CUTOFF, statistics ? statistics->LowerCutoff : std::nullopt);
        AddColumn(measurement,
                  number,
                  MeasureKind::PEAK_GAIN,
                  statistics ? std::optional(statistics->PeakGain) : std::nullopt);
        AddColumn(measurement,
                  number,
                  MeasureKind::PEAK_FREQUENCY,
                  statistics ? std::optional(statistics->PeakFrequency) : std::nullopt);
        AddColumn(measurement,
                  number,
                  MeasureKind::UNITY_GAIN_FREQUENCY,
                  statistics ? statistics->UnityGainFrequency : std::nullopt);
        AddColumn(measurement, number, MeasureKind::PHASE_MARGIN, statistics ? statistics->PhaseMargin : std::nullopt);
    }
    return measurement;
}

/**
 * @brief   Reads each node of a DC sweep the way the curve tracer statistics do, over the whole sweep.
 * @param[in] sweep  The result of one run, whose first curve is read.
 * @return  The extremes and the mean of every node but ground.
 */
Measurement MeasureDCSweep(const Core::DCSweep &sweep) {
    Measurement measurement;
    if (sweep.Curves.empty() || sweep.SweptValues.size() < 2) {
        return measurement;
    }
    const std::vector<std::vector<double>> &voltages = sweep.Curves.front().NodeVoltages;
    for (std::size_t node = 1; node < voltages.size(); ++node) {
        std::optional<SweepStatistics> statistics;
        if (voltages[node].size() == sweep.SweptValues.size()) {
            statistics = ComputeSweepStatistics(sweep.SweptValues,
                                                voltages[node],
                                                sweep.SweptValues.front(),
                                                sweep.SweptValues.back());
        }
        const int number = static_cast<int>(node);
        AddColumn(measurement,
                  number,
                  MeasureKind::MINIMUM,
                  statistics ? std::optional(statistics->Minimum) : std::nullopt);
        AddColumn(measurement,
                  number,
                  MeasureKind::MAXIMUM,
                  statistics ? std::optional(statistics->Maximum) : std::nullopt);
        AddColumn(measurement, number, MeasureKind::MEAN, statistics ? std::optional(statistics->Mean) : std::nullopt);
    }
    return measurement;
}

/**
 * @brief   Reads every node voltage and every current of an operating point, as its tables list them.
 * @param[in] operating_point  The result of one run.
 * @return  The DC voltage of every node but ground, then the DC current of every part, in the order of the result.
 */
Measurement MeasureOperatingPoint(const Core::OperatingPoint &operating_point) {
    Measurement measurement;
    for (std::size_t node = 1; node < operating_point.NodeVoltages.size(); ++node) {
        AddColumn(measurement, static_cast<int>(node), MeasureKind::DC_VOLTAGE, operating_point.NodeVoltages[node]);
    }
    for (const Core::ComponentCurrent &current : operating_point.Currents) {
        measurement.Columns.push_back({.Node = 0, .Kind = MeasureKind::DC_CURRENT, .Current = current.Name});
        measurement.Values.emplace_back(current.Current);
    }
    return measurement;
}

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
 * @brief   Gives the unit of a column, adapting voltage units to amperes when the column measures a component current.
 * @param[in] column  Measured column.
 * @return  Unit string such as "V", "A", "A/s", "s", "Hz", "%" or "".
 */
const char *GetColumnUnit(const MeasureColumn &column) {
    if (!column.Current.empty()) {
        if (column.Kind == MeasureKind::SLEW_RATE) {
            return "A/s";
        }
        if (std::string_view(GetMeasureUnit(column.Kind)) == "V") {
            return "A";
        }
    }
    return GetMeasureUnit(column.Kind);
}

/**
 * @brief   Checks whether a measurement unit reads best with two fixed decimals instead of SPICE suffixes.
 * @param[in] unit  Unit string such as "dB", "°" or "%".
 * @return  True for decibels, degrees and percentages.
 */
bool IsFixedMeasureUnit(const std::string_view unit) {
    return unit == "dB" || unit == "°" || unit == "%";
}

/**
 * @brief   Lists the nodes the table measured.
 * @param[in] table  The runs.
 * @return  Node numbers in rising order, each once; the columns of currents are left out.
 */
std::vector<int> ListTableNodes(const MonteCarloTable &table) {
    std::vector<int> nodes;
    for (const MeasureColumn &column : table.Columns) {
        if (column.Current.empty() && !std::ranges::contains(nodes, column.Node)) {
            nodes.push_back(column.Node);
        }
    }
    std::ranges::sort(nodes);
    return nodes;
}

/**
 * @brief   Finds the columns of one node.
 * @param[in] table  The runs.
 * @param[in] node   Node number.
 * @return  Indices into the columns, in the order they were measured, which puts the most telling reading first.
 */
std::vector<std::size_t> ListNodeColumns(const MonteCarloTable &table, const int node) {
    std::vector<std::size_t> columns;
    for (std::size_t index = 0; index < table.Columns.size(); ++index) {
        if (table.Columns[index].Current.empty() && table.Columns[index].Node == node) {
            columns.push_back(index);
        }
    }
    return columns;
}

/**
 * @brief   Lists the currents the table measured.
 * @param[in] table  The runs.
 * @return  Their names in the order they were measured, each once; empty unless the analysis reads currents, as the
 *          operating point does.
 */
std::vector<std::string> ListTableCurrents(const MonteCarloTable &table) {
    std::vector<std::string> currents;
    for (const MeasureColumn &column : table.Columns) {
        if (!column.Current.empty() && !std::ranges::contains(currents, column.Current)) {
            currents.push_back(column.Current);
        }
    }
    return currents;
}

/**
 * @brief   Finds the columns of one current.
 * @param[in] table    The runs.
 * @param[in] current  Name of the current, such as "R1".
 * @return  Indices into the columns, in the order they were measured.
 */
std::vector<std::size_t> ListCurrentColumns(const MonteCarloTable &table, const std::string_view current) {
    std::vector<std::size_t> columns;
    for (std::size_t index = 0; index < table.Columns.size(); ++index) {
        if (!table.Columns[index].Current.empty() && table.Columns[index].Current == current) {
            columns.push_back(index);
        }
    }
    return columns;
}

/**
 * @brief   Picks the quantity to show first.
 * @param[in] table            The runs; it needs at least one column.
 * @param[in] preferred_nodes  Nodes the user measures, in the order they were measured.
 * @return  The column whose drawn runs spread most in proportion to their size (see ComputeRelativeSpread()), so a
 *          quantity that does not vary, such as the gain of the input node, does not hide the corner of the filter.
 *          A tie goes to the node measured last, and within a node to the first quantity the analysis lists; a column
 *          without any reading ranks last.
 */
std::size_t FindDefaultColumn(const MonteCarloTable &table, const std::span<const int> preferred_nodes) {
    const auto rank_of = [&preferred_nodes](const int node) {
        const auto found = std::ranges::find(preferred_nodes, node);
        return found == preferred_nodes.end() ? -1 : static_cast<int>(found - preferred_nodes.begin());
    };
    std::size_t best = 0;
    double best_spread = -1.0;
    int best_rank = -2;
    for (std::size_t column = 0; column < table.Columns.size(); ++column) {
        const std::vector<double> samples = CollectMeasure(table, column);
        const double spread = samples.empty() ? -1.0 : ComputeColumnSpread(samples, table.Columns[column].Kind);
        // A current is no measured node, so it ranks with the nodes the user does not measure
        const int rank = table.Columns[column].Current.empty() ? rank_of(table.Columns[column].Node) : -1;
        if (spread > best_spread || (spread == best_spread && rank > best_rank)) {
            best = column;
            best_spread = spread;
            best_rank = rank;
        }
    }
    return best;
}

/**
 * @brief   Gathers what the drawn runs measured in one column.
 * @param[in] table   The runs.
 * @param[in] column  Index of the column.
 * @return  The values of runs 1 and up that did not fail and have the reading; the nominal run is left out, since it
 *          is one circuit and not a draw.
 */
std::vector<double> CollectMeasure(const MonteCarloTable &table, const std::size_t column) {
    std::vector<double> samples;
    for (std::size_t run = 1; run < table.Runs.size(); ++run) {
        const MonteCarloRun &entry = table.Runs[run];
        const std::optional<double> measure = column < entry.Measures.size() ? entry.Measures[column] : std::nullopt;
        if (!entry.IsFailed && measure) {
            samples.push_back(*measure);
        }
    }
    return samples;
}

/**
 * @brief   Tells how much samples spread, in proportion to their size.
 * @param[in] samples         The values.
 * @param[in] absolute_floor  Smallest difference between the extremes that counts, in the unit of the samples.
 * @return  The standard deviation over the largest size among the samples, or 0 for fewer than two samples and for
 *          samples that differ by less than the floor or only by rounding noise, such as 0 dB read as a few
 *          femtodecibels.
 */
double ComputeRelativeSpread(const std::span<const double> samples, const double absolute_floor) {
    if (samples.size() < 2) {
        return 0.0;
    }
    const auto [lowest, highest] = std::ranges::minmax(samples);
    const double size = std::max(std::abs(lowest), std::abs(highest));
    if (highest - lowest <= std::max(absolute_floor, NOISE_FRACTION * size)) {
        return 0.0;
    }
    const std::optional<SampleStatistics> statistics = ComputeSampleStatistics(samples);
    return statistics ? statistics->StandardDeviation / size : 0.0;
}

/**
 * @brief   Measures how much a `MeasureKind` column spreads across runs or steps, clamping near-zero decibel, degree
 *          and percentage denominators to 1 so millidecibel passband droop near 0 dB never outweighs a corner shift.
 * @param[in] samples  Finite column readings.
 * @param[in] kind     Measured quantity kind.
 * @return  Normalized spread score, or 0 when the samples do not vary above the floor.
 */
double ComputeColumnSpread(const std::span<const double> samples, const MeasureKind kind) {
    if (samples.size() < 2) {
        return 0.0;
    }
    const auto [lowest, highest] = std::ranges::minmax(samples);
    const double raw_size = std::max(std::abs(lowest), std::abs(highest));
    const double floor = GetMeasureFloor(kind);
    if (highest - lowest <= std::max(floor, NOISE_FRACTION * raw_size)) {
        return 0.0;
    }
    const std::optional<SampleStatistics> statistics = ComputeSampleStatistics(samples);
    if (!statistics) {
        return 0.0;
    }
    const double scale = IsFixedMeasureUnit(GetMeasureUnit(kind)) ? std::max(raw_size, 1.0) : raw_size;
    return statistics->StandardDeviation / scale;
}

/**
 * @brief   Gives the smallest difference of a quantity worth reading.
 * @param[in] kind  Quantity.
 * @return  The difference, in the unit of GetMeasureUnit().
 */
double GetMeasureFloor(const MeasureKind kind) {
    const std::string_view unit = GetMeasureUnit(kind);
    if (unit == "s") {
        return TIME_FLOOR;
    }
    if (unit.empty()) {
        return RATIO_FLOOR;
    }
    if (unit == "Hz") {
        return FREQUENCY_FLOOR;
    }
    if (unit == "A") {
        return CURRENT_FLOOR;
    }
    return unit == "V" ? VOLTAGE_FLOOR : LOGARITHMIC_FLOOR;
}

/**
 * @brief   Tells whether the drawn runs differ in one column by more than can be read.
 * @param[in] table   The runs.
 * @param[in] column  Index of the column.
 * @return  False when the runs give the same reading, or none has one.
 */
bool HasMeasureSpread(const MonteCarloTable &table, const std::size_t column) {
    return ComputeRelativeSpread(CollectMeasure(table, column), GetMeasureFloor(table.Columns[column].Kind)) > 0.0;
}

/**
 * @brief   Words the reading of a quantity that every drawn run gave alike.
 * @param[in] table   The runs.
 * @param[in] column  Index of the column.
 * @return  Such as "Every run gives 0dB"; the mean of the runs that have the reading.
 */
std::string DescribeUniformReading(const MonteCarloTable &table, const std::size_t column) {
    const std::vector<double> samples = CollectMeasure(table, column);
    const double mean = samples.empty() ? 0.0 : std::accumulate(samples.begin(), samples.end(), 0.0) / samples.size();
    const double shown = std::abs(mean) <= GetMeasureFloor(table.Columns[column].Kind) ? 0.0 : mean;
    return std::format("Every run gives {}{}", Core::FormatValue(shown), GetMeasureUnit(table.Columns[column].Kind));
}

/**
 * @brief   Words the runs that gave no reading of a quantity, such as a cutoff the response never reaches.
 * @param[in] table   The runs.
 * @param[in] column  Index of the column.
 * @return  Such as "Upper -3 dB frequency not reached in 3 runs", or no value when every run that worked has it.
 */
std::optional<std::string> DescribeUnreadRuns(const MonteCarloTable &table, const std::size_t column) {
    std::size_t made = 0;
    for (std::size_t run = 1; run < table.Runs.size(); ++run) {
        made += table.Runs[run].IsFailed ? 0 : 1;
    }
    const std::size_t unread = made - CollectMeasure(table, column).size();
    if (unread == 0) {
        return std::nullopt;
    }
    return std::format("{} not reached in {} {}",
                       GetMeasureName(table.Columns[column].Kind),
                       unread,
                       unread == 1 ? "run" : "runs");
}

/**
 * @brief   Adds up samples.
 * @param[in] samples  The values.
 * @return  The extremes, mean, standard deviation and the 1 % and 99 % percentiles, or no value without samples.
 */
std::optional<SampleStatistics> ComputeSampleStatistics(const std::span<const double> samples) {
    if (samples.empty()) {
        return std::nullopt;
    }
    std::vector<double> sorted(samples.begin(), samples.end());
    std::ranges::sort(sorted);
    const double count = static_cast<double>(sorted.size());
    const double mean = std::accumulate(sorted.begin(), sorted.end(), 0.0) / count;
    double squares = 0.0;
    for (const double sample : sorted) {
        squares += (sample - mean) * (sample - mean);
    }
    return SampleStatistics{.Count = sorted.size(),
                            .Minimum = sorted.front(),
                            .Maximum = sorted.back(),
                            .Mean = mean,
                            .StandardDeviation = sorted.size() > 1 ? std::sqrt(squares / (count - 1.0)) : 0.0,
                            .Percentile1 = InterpolatePercentile(sorted, LOWER_PERCENTILE),
                            .Percentile99 = InterpolatePercentile(sorted, UPPER_PERCENTILE)};
}

/**
 * @brief   Picks a number of bins for the histogram.
 * @param[in] sample_count  Samples to show.
 * @return  The square root of the count, which gives a readable shape at any count, kept from 5 to 40.
 */
std::size_t SuggestBinCount(const std::size_t sample_count) {
    const auto root = static_cast<std::size_t>(std::ceil(std::sqrt(static_cast<double>(sample_count))));
    return std::clamp(root, MIN_BIN_COUNT, MAX_BIN_COUNT);
}

/**
 * @brief   Counts samples in bins of equal width from the smallest to the largest.
 * @param[in] samples    The values.
 * @param[in] bin_count  Number of bins, at least 1.
 * @return  The range and the count of each bin; the largest sample is in the last bin. When every sample is the same
 *          the range is widened a little around it so the bins have a width.
 */
Histogram BuildHistogram(const std::span<const double> samples, const std::size_t bin_count) {
    Histogram histogram;
    if (samples.empty() || bin_count == 0) {
        return histogram;
    }
    const auto [lowest, highest] = std::ranges::minmax(samples);
    histogram.From = lowest;
    histogram.To = highest;
    if (!(histogram.To > histogram.From)) {
        const double half_width = std::max(std::abs(lowest) * RELATIVE_HISTOGRAM_HALF_WIDTH, MIN_HISTOGRAM_HALF_WIDTH);
        histogram.From = lowest - half_width;
        histogram.To = lowest + half_width;
    }
    histogram.Counts.assign(bin_count, 0);
    const double width = (histogram.To - histogram.From) / static_cast<double>(bin_count);
    for (const double sample : samples) {
        const auto index = static_cast<std::size_t>((sample - histogram.From) / width);
        ++histogram.Counts[std::min(index, bin_count - 1)];
    }
    return histogram;
}

/**
 * @brief   Quotes a CSV field when it contains commas, quotes or newlines.
 * @param[in] text  Unescaped field text.
 * @return  RFC 4180 CSV field text.
 */
std::string QuoteCsvField(const std::string &text) {
    if (text.find_first_of(",\"\n") == std::string::npos) {
        return text;
    }
    std::string quoted = "\"";
    for (const char character : text) {
        quoted += character == '"' ? "\"\"" : std::string(1, character);
    }
    return quoted + "\"";
}

/**
 * @brief   Formats an optional numeric measurement for CSV output with nine significant digits.
 * @param[in] value  Measured quantity, or `std::nullopt` for an empty CSV cell.
 * @return  Formatted numeric string, or empty when missing.
 */
std::string FormatCsvMeasureValue(const std::optional<double> value) {
    return value ? std::format("{:.9g}", *value) : std::string();
}

/**
 * @brief   Orders the runs of the table.
 * @param[in] table  The runs.
 * @param[in] sort   What to order by and the direction.
 * @return  Run numbers with the nominal run first, then the others in order; a run without the value to sort by goes
 *          last, whichever the direction.
 */
std::vector<std::size_t> OrderRuns(const MonteCarloTable &table, const RunSort &sort) {
    std::vector<std::size_t> order(table.Runs.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    if (order.size() < 2) {
        return order;
    }
    std::ranges::stable_sort(order.begin() + 1, order.end(), [&](const std::size_t left, const std::size_t right) {
        const std::optional<double> left_value = GetSortValue(table.Runs[left], sort, left);
        const std::optional<double> right_value = GetSortValue(table.Runs[right], sort, right);
        if (!left_value || !right_value) {
            return left_value.has_value() && !right_value.has_value();
        }
        return sort.IsAscending ? *left_value < *right_value : *left_value > *right_value;
    });
    return order;
}

/**
 * @brief   Tells what the user should know about the runs: the ones that failed and a stop before the end.
 * @param[in] table  The runs.
 * @return  Sentences for the report, none when every run was made and worked.
 */
std::vector<std::string> ListMonteCarloWarnings(const MonteCarloTable &table) {
    std::vector<std::string> warnings;
    std::vector<std::size_t> failed;
    for (std::size_t run = 1; run < table.Runs.size(); ++run) {
        if (table.Runs[run].IsFailed) {
            failed.push_back(run);
        }
    }
    const std::size_t made = table.Runs.empty() ? 0 : table.Runs.size() - 1;
    if (!failed.empty()) {
        std::string listed;
        for (std::size_t index = 0; index < std::min(failed.size(), MAX_LISTED_FAILURES); ++index) {
            listed += (index == 0 ? "" : ", ") + std::to_string(failed[index]);
        }
        if (failed.size() > MAX_LISTED_FAILURES) {
            listed += std::format(" and {} more", failed.size() - MAX_LISTED_FAILURES);
        }
        warnings.push_back(
            std::format("{} of {} runs failed and are left out of the statistics: {}", failed.size(), made, listed));
    }
    if (made < table.RequestedRuns) {
        warnings.push_back(
            std::format("Stopped after {} of {} runs; the statistics cover those", made, table.RequestedRuns));
    }
    return warnings;
}

/**
 * @brief   Writes the table of runs as CSV.
 * @param[in] table          The runs.
 * @param[in] column_labels  A header for each measured column, such as "V(OUT) Mean (V)".
 * @return  One row per run with its number ("Nominal" for run 0), the value of each part, every measurement and
 *          "ok" or the reason a run failed; a missing reading is an empty field.
 */
std::string WriteMonteCarloCsv(const MonteCarloTable &table, const std::vector<std::string> &column_labels) {
    std::string text = "Run";
    for (std::size_t part = 0; part < table.Parts.size(); ++part) {
        text += "," + QuoteCsvField(std::format("{} ({})", table.Parts[part], table.Units[part]));
    }
    for (const std::string &label : column_labels) {
        text += "," + QuoteCsvField(label);
    }
    text += ",Status\n";
    for (std::size_t run = 0; run < table.Runs.size(); ++run) {
        const MonteCarloRun &entry = table.Runs[run];
        text += run == 0 ? "Nominal" : std::to_string(run);
        for (const double value : entry.Values) {
            text += "," + FormatCsvMeasureValue(value);
        }
        for (std::size_t column = 0; column < column_labels.size(); ++column) {
            text += "," + FormatCsvMeasureValue(column < entry.Measures.size() ? entry.Measures[column] : std::nullopt);
        }
        text += "," + (entry.IsFailed ? QuoteCsvField(entry.Error) : std::string("ok")) + "\n";
    }
    return text;
}

} // namespace GUI
