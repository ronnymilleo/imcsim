/**
 * @file    statistics_table.cpp
 * @brief   The statistics of the plotted traces as tables with a column per trace.
 */

#include "plots/statistics_table.h"

#include "results/trace_events.h"
#include "results/trace_statistics.h"
#include "spice/spice_value.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace GUI {

namespace {

/// Quantities measured over the span, a row each, in the order the table shows them.
constexpr auto MEASURED_ROWS = std::to_array<std::string_view>({"Pk-Pk",
                                                                "Max",
                                                                "Min",
                                                                "Mean",
                                                                "RMS",
                                                                "Freq",
                                                                "Period",
                                                                "Duty cycle",
                                                                "Rise time",
                                                                "Fall time",
                                                                "Slew rate",
                                                                "Overshoot",
                                                                "Settling",
                                                                "50% at"});
/// Readings comparing each trace against the first shown trace when two or more traces are plotted.
constexpr auto TWO_TRACE_ROWS = std::to_array<std::string_view>({"Delay", "Ratio"});
/// Values at the cursors, a row each after the measured ones.
constexpr auto CURSOR_ROWS = std::to_array<std::string_view>({"At A", "At B", "B-A"});
/// What a Bode plot reads over the whole sweep, a row each.
constexpr auto BODE_ROWS =
    std::to_array<std::string_view>({"Peak gain", "Peak at", "-3 dB low", "-3 dB high", "0 dB at", "Phase margin"});
/// Gain and phase at the cursors of a Bode plot, a row each after those of the whole sweep.
constexpr auto BODE_CURSOR_ROWS =
    std::to_array<std::string_view>({"Gain at A", "Gain at B", "Gain B-A", "Phase at A", "Phase at B", "Phase B-A"});
/// What a DC sweep reads between the cursors, before its span statistics.
constexpr auto SWEEP_CURSOR_ROWS = std::to_array<std::string_view>({"At A", "At B", "B-A", "Slope"});
/// The extremes and mean of a DC sweep over its span, a row each.
constexpr auto SWEEP_ROWS = std::to_array<std::string_view>({"Min", "Max", "Mean"});
/// The unit of phases, written right after the figure as decibels are.
constexpr std::string_view DEGREE_SIGN = "\xC2\xB0";
/// Decimals of decibels and degrees, which read better fixed than with suffixes.
constexpr int FIXED_DECIMALS = 2;

/**
 * @struct  TraceColumn
 * @brief   The column of one trace while its cells are added, a row at a time from the top.
 */
struct TraceColumn {
    std::vector<StatisticsRow> &Rows;
    MeasuredTrace Trace;
    double Scale = 0.0;  ///< Size of the trace in the span, which tells residue from real values in every reading.
    std::size_t Row = 0; ///< Row the next cell goes in.
};

/**
 * @brief   A reading with its unit; one negligible next to the size of the trace reads "~0", so it is not mistaken for
 *          an exact zero, with the exact value as its tooltip.
 */
StatisticsCell MeasureCell(const double value, const double scale, const std::string_view unit) {
    if (!IsNegligible(value, scale)) {
        return {.Text = std::format("{}{}", Core::FormatMeasurement(value), unit), .Tooltip = {}};
    }
    return {.Text = std::format("~0{}", unit),
            .Tooltip = std::format("{}{}, negligible next to the trace", Core::FormatMeasurement(value), unit)};
}

/**
 * @brief   A reading that is never negligible, such as a frequency, or a dash without one.
 */
StatisticsCell PlainCell(const std::optional<double> value, const std::string_view unit) {
    if (!value) {
        return {.Text = std::string(NO_VALUE), .Tooltip = {}};
    }
    return {.Text = std::format("{}{}", Core::FormatMeasurement(*value), unit), .Tooltip = {}};
}

/**
 * @brief   Decibels or degrees with two decimals, or a dash without a value.
 */
StatisticsCell FixedCell(const std::optional<double> value, const std::string_view unit) {
    if (!value) {
        return {.Text = std::string(NO_VALUE), .Tooltip = {}};
    }
    return {.Text = std::format("{}{}", Core::FormatFixed(*value, FIXED_DECIMALS), unit), .Tooltip = {}};
}

/**
 * @brief   Rows with these names and no cells yet.
 */
template <std::size_t COUNT>
void AddRows(std::vector<StatisticsRow> &rows, const std::array<std::string_view, COUNT> &names) {
    for (const std::string_view name : names) {
        rows.push_back({.Name = std::string(name), .Cells = {}});
    }
}

/**
 * @brief   Gives the unit of a ratio between two traces: ohms for voltage over current, siemens for current over
 *          voltage, dimensionless when both share a unit.
 */
std::string RatioUnit(const std::string_view target_unit, const std::string_view reference_unit) {
    if (target_unit == reference_unit) {
        return {};
    }
    if (target_unit == "V" && reference_unit == "A") {
        return "Ohm";
    }
    if (target_unit == "A" && reference_unit == "V") {
        return "S";
    }
    return std::format("{}/{}", target_unit, reference_unit);
}

void AddCell(TraceColumn &column, StatisticsCell cell) {
    column.Rows[column.Row++].Cells.push_back(std::move(cell));
}

/**
 * @brief   Adds the oscilloscope and event readings of a trace, or a dash in each row when it has no points in the
 * span.
 */
void AddMeasuredCells(TraceColumn &column,
                      const std::optional<TraceStatistics> &statistics,
                      const std::optional<TransientEvents> &events) {
    const std::string_view unit = column.Trace.Unit;
    if (!statistics) {
        for (std::size_t row = 0; row < MEASURED_ROWS.size(); ++row) {
            AddCell(column, PlainCell(std::nullopt, unit));
        }
        return;
    }
    // Every event of a default TransientEvents is empty, as when the events could not be measured
    const TransientEvents measured = events.value_or(TransientEvents{});
    const std::optional<double> period =
        statistics->Frequency ? std::optional(1.0 / *statistics->Frequency) : std::nullopt;
    AddCell(column, MeasureCell(statistics->PeakToPeak, column.Scale, unit));
    AddCell(column, MeasureCell(statistics->Maximum, column.Scale, unit));
    AddCell(column, MeasureCell(statistics->Minimum, column.Scale, unit));
    AddCell(column, MeasureCell(statistics->Mean, column.Scale, unit));
    AddCell(column, MeasureCell(statistics->RMS, column.Scale, unit));
    AddCell(column, PlainCell(statistics->Frequency, "Hz"));
    AddCell(column, PlainCell(period, "s"));
    AddCell(column, FixedCell(measured.DutyCycle, "%"));
    AddCell(column, PlainCell(measured.RiseTime, "s"));
    AddCell(column, PlainCell(measured.FallTime, "s"));
    AddCell(column, PlainCell(measured.SlewRate, std::format("{}/s", unit)));
    AddCell(column, FixedCell(measured.Overshoot, "%"));
    AddCell(column, PlainCell(measured.SettlingTime, "s"));
    AddCell(column, PlainCell(measured.CrossingTime, "s"));
}

/**
 * @brief   Adds the delay and the amplitude ratio of a trace against the reference trace.
 * @param[in,out] column     Column of the trace.
 * @param[in]     times      Times of the transient.
 * @param[in]     reference  The first trace, or null when the column is the reference or has no points in the span,
 *                           which reads a dash in both rows.
 * @param[in]     span       Span the readings cover.
 */
void AddTwoTraceCells(TraceColumn &column,
                      const std::span<const double> times,
                      const MeasuredTrace *reference,
                      const PlotSpan span) {
    if (reference == nullptr) {
        AddCell(column, PlainCell(std::nullopt, "s"));
        AddCell(column, PlainCell(std::nullopt, ""));
        return;
    }
    const std::span<const double> values = column.Trace.Values;
    AddCell(column, PlainCell(ComputePropagationDelay(times, reference->Values, values, span.From, span.To), "s"));
    AddCell(column,
            PlainCell(ComputeTraceRatio(times, reference->Values, values, span.From, span.To),
                      RatioUnit(column.Trace.Unit, reference->Unit)));
}

/**
 * @brief   Adds the value of a trace at both cursors and their difference.
 */
void AddCursorCells(TraceColumn &column, const std::span<const double> times, const PlotCursors &cursors) {
    const double at_a = InterpolateAt(times, column.Trace.Values, cursors.A, false);
    const double at_b = InterpolateAt(times, column.Trace.Values, cursors.B, false);
    AddCell(column, MeasureCell(at_a, column.Scale, column.Trace.Unit));
    AddCell(column, MeasureCell(at_b, column.Scale, column.Trace.Unit));
    AddCell(column, MeasureCell(at_b - at_a, column.Scale, column.Trace.Unit));
}

} // namespace

/**
 * @brief   Measures every trace over a span, like an oscilloscope, and lays the readings out a row per quantity and a
 *          column per trace, so two traces compare across a row.
 * @param[in] times    Times of the transient.
 * @param[in] traces   Traces to measure, each a column in this order.
 * @param[in] span     Span the statistics cover: between the cursors, or what the plot shows.
 * @param[in] cursors  The cursors when shown, which add the value of each trace at both and their difference.
 * @return  The single-trace oscilloscope and event rows, then Delay and Ratio against the first trace when two or more
 *          traces are shown, then At A, At B and B-A with the cursors; a trace without points in the span reads a dash
 *          in the measured rows.
 */
std::vector<StatisticsRow> BuildTransientStatistics(const std::span<const double> times,
                                                    const std::vector<MeasuredTrace> &traces,
                                                    const PlotSpan span,
                                                    const std::optional<PlotCursors> &cursors) {
    const bool has_two_traces = traces.size() >= 2;
    std::vector<StatisticsRow> rows;
    AddRows(rows, MEASURED_ROWS);
    if (has_two_traces) {
        AddRows(rows, TWO_TRACE_ROWS);
    }
    if (cursors) {
        AddRows(rows, CURSOR_ROWS);
    }
    for (std::size_t index = 0; index < traces.size(); ++index) {
        const MeasuredTrace &trace = traces[index];
        const std::optional<TraceStatistics> statistics =
            ComputeTraceStatistics(times, trace.Values, span.From, span.To);
        const std::optional<TransientEvents> events = ComputeTransientEvents(times, trace.Values, span.From, span.To);
        TraceColumn column{.Rows = rows,
                           .Trace = trace,
                           .Scale = statistics ? std::max(std::abs(statistics->Maximum), std::abs(statistics->Minimum))
                                               : 0.0,
                           .Row = 0};
        AddMeasuredCells(column, statistics, events);
        if (has_two_traces) {
            const bool can_compare = index > 0 && statistics.has_value();
            AddTwoTraceCells(column, times, can_compare ? &traces.front() : nullptr, span);
        }
        if (cursors) {
            AddCursorCells(column, times, *cursors);
        }
    }
    return rows;
}

/**
 * @brief   Reads the Bode measurements of every trace over the whole sweep, a row per quantity and a column per trace.
 * @param[in] frequencies  Swept frequencies.
 * @param[in] traces       Magnitude and phase of each trace, a column each in this order.
 * @param[in] cursors      The cursors when shown, which add the gain and phase of each trace at both and their
 *                         differences.
 * @return  The rows Peak, at, -3 dB low, -3 dB high, 0 dB at and Phase margin, then the six cursor rows with the
 *          cursors; a trace the sweep cannot measure reads a dash in the first six.
 */
std::vector<StatisticsRow> BuildBodeStatistics(const std::span<const double> frequencies,
                                               const std::vector<BodeTrace> &traces,
                                               const std::optional<PlotCursors> &cursors) {
    std::vector<StatisticsRow> rows;
    AddRows(rows, BODE_ROWS);
    if (cursors) {
        AddRows(rows, BODE_CURSOR_ROWS);
    }
    for (const BodeTrace &trace : traces) {
        std::size_t row = 0;
        const auto add = [&rows, &row](StatisticsCell cell) { rows[row++].Cells.push_back(std::move(cell)); };
        const std::optional<BodeStatistics> statistics = frequencies.empty()
                                                           ? std::nullopt
                                                           : ComputeBodeStatistics(frequencies,
                                                                                   trace.MagnitudesDecibels,
                                                                                   trace.PhasesDegrees,
                                                                                   frequencies.front(),
                                                                                   frequencies.back());
        if (statistics) {
            add(FixedCell(statistics->PeakGain, "dB"));
            add(PlainCell(statistics->PeakFrequency, "Hz"));
            add(PlainCell(statistics->LowerCutoff, "Hz"));
            add(PlainCell(statistics->UpperCutoff, "Hz"));
            add(PlainCell(statistics->UnityGainFrequency, "Hz"));
            add(FixedCell(statistics->PhaseMargin, DEGREE_SIGN));
        } else {
            while (row < BODE_ROWS.size()) {
                add(PlainCell(std::nullopt, ""));
            }
        }
        if (cursors) {
            const double gain_a = InterpolateAt(frequencies, trace.MagnitudesDecibels, cursors->A, true);
            const double gain_b = InterpolateAt(frequencies, trace.MagnitudesDecibels, cursors->B, true);
            const double phase_a = InterpolateAt(frequencies, trace.PhasesDegrees, cursors->A, true);
            const double phase_b = InterpolateAt(frequencies, trace.PhasesDegrees, cursors->B, true);
            add(FixedCell(gain_a, "dB"));
            add(FixedCell(gain_b, "dB"));
            add(FixedCell(gain_b - gain_a, "dB"));
            add(FixedCell(phase_a, DEGREE_SIGN));
            add(FixedCell(phase_b, DEGREE_SIGN));
            add(FixedCell(phase_b - phase_a, DEGREE_SIGN));
        }
    }
    return rows;
}

/**
 * @brief   Reads the curves of a DC sweep over a span, a row per quantity and a column per curve.
 * @param[in] swept       Swept values.
 * @param[in] swept_unit  Unit of the swept values, such as "V", which the slope is written over.
 * @param[in] traces      Curves to read, a column each in this order.
 * @param[in] span        Span of the swept axis the extremes and mean cover.
 * @param[in] cursors     The cursors when shown, which add the value of each curve at both, their difference and the
 *                        slope between them.
 * @return  With the cursors, the rows At A, At B, B-A and Slope, and Resistance when a current is swept over a
 *          voltage; then Min, Max and Mean. A current over a swept voltage reads its slope as a resistance too, "open"
 *          when it carries nothing; other curves read a dash there.
 */
std::vector<StatisticsRow> BuildSweepStatistics(const std::span<const double> swept,
                                                const std::string_view swept_unit,
                                                const std::vector<SweptTrace> &traces,
                                                const PlotSpan span,
                                                const std::optional<PlotCursors> &cursors) {
    const auto reads_resistance = [swept_unit](const SweptTrace &trace) {
        return trace.Unit == "A" && swept_unit == "V";
    };
    const bool has_resistance = cursors && std::ranges::any_of(traces, reads_resistance);
    std::vector<StatisticsRow> rows;
    if (cursors) {
        AddRows(rows, SWEEP_CURSOR_ROWS);
        if (has_resistance) {
            rows.push_back({.Name = "Resistance", .Cells = {}});
        }
    }
    AddRows(rows, SWEEP_ROWS);
    for (const SweptTrace &trace : traces) {
        std::size_t row = 0;
        const auto add = [&rows, &row](StatisticsCell cell) { rows[row++].Cells.push_back(std::move(cell)); };
        const std::optional<SweepStatistics> statistics =
            ComputeSweepStatistics(swept, trace.Values, span.From, span.To);
        // The size of the curve in the span tells residue from real values in every reading
        const double scale = statistics ? std::max(std::abs(statistics->Maximum), std::abs(statistics->Minimum)) : 0.0;
        if (cursors) {
            const double at_a = InterpolateAt(swept, trace.Values, cursors->A, false);
            const double at_b = InterpolateAt(swept, trace.Values, cursors->B, false);
            add(MeasureCell(at_a, scale, trace.Unit));
            add(MeasureCell(at_b, scale, trace.Unit));
            add(MeasureCell(at_b - at_a, scale, trace.Unit));
            const std::optional<double> slope = ComputeSlope(swept, trace.Values, cursors->A, cursors->B);
            add(PlainCell(slope, std::format("{}/{}", trace.Unit, swept_unit)));
            if (has_resistance) {
                if (!reads_resistance(trace) || !slope) {
                    add(PlainCell(std::nullopt, ""));
                } else {
                    // A zero slope is an open path, shown as such rather than as an infinite value
                    const std::optional<double> resistance = ResistanceFromConductance(*slope);
                    const bool is_open = !resistance || std::abs(*resistance) >= OPEN_RESISTANCE;
                    add(is_open ? StatisticsCell{.Text = "open", .Tooltip = {}} : PlainCell(resistance, "Ohm"));
                }
            }
        }
        if (statistics) {
            add(MeasureCell(statistics->Minimum, scale, trace.Unit));
            add(MeasureCell(statistics->Maximum, scale, trace.Unit));
            add(MeasureCell(statistics->Mean, scale, trace.Unit));
        } else {
            while (row < rows.size()) {
                add(PlainCell(std::nullopt, ""));
            }
        }
    }
    return rows;
}

} // namespace GUI
