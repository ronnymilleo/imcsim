/**
 * @file    monte_carlo_results.h
 * @brief   What a Monte Carlo analysis keeps of every run: the values drawn, what the run measured, and the statistics
 *          and histogram over the runs.
 * @details Pure functions with no ImGui, so the tests run them. The traces of a run are kept for only some runs, as a
 *          StepFamily; this table is small enough to keep for all of them.
 */

#ifndef IMCSIM_MONTE_CARLO_RESULTS_H
#define IMCSIM_MONTE_CARLO_RESULTS_H

#include "simulation/simulation_results.h"
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace GUI {

/**
 * @enum    MeasureKind
 * @brief   What is measured in each run, after the analysis: the readings of the oscilloscope for a transient, of the
 *          Bode plot for an AC sweep and of the curve tracer for a DC sweep on the voltage of a node, and the DC value
 *          of a node voltage or a current for an operating point.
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
 * @struct  Measurement
 * @brief   What one result measured: the columns and a value for each, or none where the trace has no such reading,
 *          such as a cutoff the response never reaches.
 */
struct Measurement {
    std::vector<MeasureColumn> Columns;
    std::vector<std::optional<double>> Values;
};

/**
 * @struct  MonteCarloRun
 * @brief   One run: the value each varied part took and what the run measured.
 */
struct MonteCarloRun {
    std::vector<double> Values;                  ///< One per varied part, as MonteCarloTable::Parts lists them.
    std::vector<std::optional<double>> Measures; ///< One per column of the table; empty for a run that failed.
    bool IsFailed = false;
    std::string Error; ///< Why the run failed.
};

/**
 * @struct  MonteCarloTable
 * @brief   Every run of a Monte Carlo analysis, the nominal one first.
 * @details Runs[0] is the nominal run, which keeps every value; Runs[k] is run k, drawn from the seed of the analysis.
 *          A run that was stopped before it started is missing, so the table can hold fewer runs than were asked for.
 */
struct MonteCarloTable {
    std::vector<std::string> Parts; ///< Names of the varied parts, as the schematic shows them.
    std::vector<std::string> Units; ///< Unit of the value of each part, such as "Ohm".
    std::vector<MeasureColumn> Columns;
    std::vector<MonteCarloRun> Runs;
    std::size_t RequestedRuns = 0; ///< Runs asked for, without the nominal one.
};

/**
 * @struct  SampleStatistics
 * @brief   What the runs of one measured quantity add up to.
 */
struct SampleStatistics {
    std::size_t Count = 0;
    double Minimum = 0.0;
    double Maximum = 0.0;
    double Mean = 0.0;
    double StandardDeviation = 0.0; ///< Sample standard deviation, with n - 1 in the divisor; zero for a single sample.
    double Percentile1 = 0.0;
    double Percentile99 = 0.0;
};

/**
 * @struct  Histogram
 * @brief   How many samples fall in each of equal bins from the smallest to the largest.
 */
struct Histogram {
    double From = 0.0;
    double To = 0.0;
    std::vector<std::size_t> Counts;
};

/**
 * @struct  RunSort
 * @brief   How the table of runs is ordered: by run number, by the value of a part or by a measured column.
 */
struct RunSort {
    /**
     * @enum    Key
     * @brief   Which kind of column orders the Monte Carlo runs table.
     */
    enum class Key {
        RUN,
        PART,
        MEASURE,
    };

    Key By = Key::RUN;
    std::size_t Index = 0; ///< Part or column to sort by.
    bool IsAscending = true;
};

// Measuring
Measurement MeasureTransient(const Core::Transient &transient);
Measurement MeasureTransientWithReference(const Core::Transient &transient, int reference_node);
Measurement MeasureACSweep(const Core::ACSweep &sweep);
Measurement MeasureDCSweep(const Core::DCSweep &sweep);
Measurement MeasureOperatingPoint(const Core::OperatingPoint &operating_point);
const char *GetMeasureName(MeasureKind kind);
const char *GetMeasureUnit(MeasureKind kind);
const char *GetColumnUnit(const MeasureColumn &column);
bool IsFixedMeasureUnit(std::string_view unit);

// Columns
std::vector<int> ListTableNodes(const MonteCarloTable &table);
std::vector<std::size_t> ListNodeColumns(const MonteCarloTable &table, int node);
std::vector<std::string> ListTableCurrents(const MonteCarloTable &table);
std::vector<std::size_t> ListCurrentColumns(const MonteCarloTable &table, std::string_view current);
std::size_t FindDefaultColumn(const MonteCarloTable &table, std::span<const int> preferred_nodes);

// Statistics
std::vector<double> CollectMeasure(const MonteCarloTable &table, std::size_t column);
double ComputeRelativeSpread(std::span<const double> samples, double absolute_floor);
double ComputeColumnSpread(std::span<const double> samples, MeasureKind kind);
double GetMeasureFloor(MeasureKind kind);
bool HasMeasureSpread(const MonteCarloTable &table, std::size_t column);
std::string DescribeUniformReading(const MonteCarloTable &table, std::size_t column);
std::optional<std::string> DescribeUnreadRuns(const MonteCarloTable &table, std::size_t column);
std::optional<SampleStatistics> ComputeSampleStatistics(std::span<const double> samples);
std::size_t SuggestBinCount(std::size_t sample_count);
Histogram BuildHistogram(std::span<const double> samples, std::size_t bin_count);

// Table
std::string QuoteCsvField(const std::string &text);
std::string FormatCsvMeasureValue(std::optional<double> value);
std::vector<std::size_t> OrderRuns(const MonteCarloTable &table, const RunSort &sort);
std::vector<std::string> ListMonteCarloWarnings(const MonteCarloTable &table);
std::string WriteMonteCarloCsv(const MonteCarloTable &table, const std::vector<std::string> &column_labels);

} // namespace GUI

#endif // IMCSIM_MONTE_CARLO_RESULTS_H
