/**
 * @file    ai_summary.cpp
 * @brief   Formats a circuit's netlist, analysis settings, and simulation results as concise Markdown for an AI.
 */

#include "results/ai_summary.h"

#include "circuit/circuit.h"
#include "circuit/solver_options.h"
#include "circuit/subcircuit.h"
#include "results/ac_sensitivity_view.h"
#include "results/logic_trace.h"
#include "results/measure_format.h"
#include "results/measure_labels.h"
#include "results/monte_carlo_results.h"
#include "results/operating_point_view.h"
#include "results/parameter_step.h"
#include "results/pole_zero_view.h"
#include "results/result_table.h"
#include "results/sensitivity_view.h"
#include "results/stability_summary.h"
#include "results/trace_statistics.h"
#include "results/transfer_function_view.h"
#include "results/truth_table.h"
#include "results/two_port_metrics.h"
#include "schematic/connectivity.h"
#include "schematic/parameter_step_settings.h"
#include "schematic/probing.h"
#include "simulation/s_parameters.h"
#include "simulation/simulation_backend.h"
#include "simulation/two_tone_measures.h"
#include "spice/spice_value.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace GUI {

namespace {

constexpr std::size_t MAX_NOISE_CONTRIBUTORS = 5;
constexpr std::size_t MAX_SENSITIVITY_PARTS = 10;
constexpr std::size_t MAX_TRUTH_TABLE_ROWS = 32;
constexpr std::size_t MAX_HARMONICS_SHOWN = 5;
constexpr int MAX_FULL_SPARAM_PORTS = 4;
constexpr int DECIBEL_DECIMALS = 2;
constexpr int PERCENT_DECIMALS = 1;

/**
 * @struct  SummaryContext
 * @brief   Immutable schematic, topology, results, and target analysis shared across summary section formatters.
 */
struct SummaryContext {
    const Schematic &SchematicDoc;
    const ResultStore &Results;
    Connectivity ConnectivityMap;
    Core::Circuit Circuit;
    Analysis TargetAnalysis = Analysis::TRANSIENT;
};

using SectionFormatter = void (*)(std::string &out, const SummaryContext &context);

/**
 * @struct  AnalysisFormatterEntry
 * @brief   Maps an Analysis kind to its settings and result summary formatters.
 */
struct AnalysisFormatterEntry {
    Analysis Kind;
    SectionFormatter FormatSettings;
    SectionFormatter FormatResult;
};

std::shared_ptr<Core::SubcircuitDefinition> BuildSubcircuitDefinition(const SavedSubcircuit &saved) {
    const Connectivity sub_connectivity(saved.Elements, saved.Wires);
    auto definition = std::make_shared<Core::SubcircuitDefinition>();
    definition->Name = saved.Name;
    definition->Parameters = saved.Parameters;
    definition->Spice = saved.Spice;
    for (const SavedSubcircuitPin &pin : saved.Pins) {
        definition->Pins.push_back({pin.Name, sub_connectivity.GetNode(pin.Point).value_or(0)});
    }
    definition->Body = BuildCircuit(saved.Elements, sub_connectivity);
    return definition;
}

Core::Circuit BuildCircuitFromSchematic(const Schematic &schematic, const Connectivity &connectivity) {
    Core::Circuit circuit = BuildCircuit(schematic.GetElements(), connectivity);
    for (const SavedSubcircuit &saved : schematic.GetSubcircuits()) {
        circuit.AddSubcircuit(BuildSubcircuitDefinition(saved));
    }
    for (const Core::LibraryModel &model : schematic.GetLibraryModels()) {
        circuit.AddLibraryModel(model);
    }
    circuit.SetSolverOptions(schematic.GetSimulationSettings().Solver);
    return circuit;
}

std::string FormatCircuitTitle(const Schematic &schematic) {
    const std::optional<std::filesystem::path> &path = schematic.GetFilePath();
    if (!path || path->empty()) {
        return "Untitled";
    }
    return path->filename().string();
}

std::string FormatFrequency(const double frequency_hertz) {
    return std::format("{}Hz", Core::FormatValue(frequency_hertz));
}

std::string FormatFrequencyRange(const double start_hertz, const double stop_hertz) {
    return std::format("{} to {}", FormatFrequency(start_hertz), FormatFrequency(stop_hertz));
}

std::string FormatSourceLabel(const std::string &source) {
    return source.empty() ? "(default)" : source;
}

std::string FormatOutputNodeLabel(const Connectivity &connectivity, const std::optional<GridPoint> &point) {
    if (!point) {
        return "(default)";
    }
    const std::optional<int> node = connectivity.GetNode(*point);
    return node ? GetVoltageLabel(connectivity, *node) : "(unconnected)";
}

std::string FormatSweepRange(const Core::SweepRange &range) {
    return std::format("{} from {} to {} (step {})",
                       FormatSourceLabel(range.Source),
                       Core::FormatValue(range.Start),
                       Core::FormatValue(range.Stop),
                       Core::FormatValue(range.Step));
}

std::string FormatStepLine(const char *label, const ParameterStepSettings &step) {
    if (step.UsesList) {
        return std::format("- {}: {} = [{}]\n", label, GetParameterLabel(step), step.List);
    }
    return std::format("- {}: {} from {} to {} (step {})\n",
                       label,
                       GetParameterLabel(step),
                       Core::FormatValue(step.Start),
                       Core::FormatValue(step.Stop),
                       Core::FormatValue(step.Step));
}

std::string JoinStrings(const std::span<const std::string> items) {
    std::string joined;
    for (std::size_t index = 0; index < items.size(); ++index) {
        if (index > 0) {
            joined += ", ";
        }
        joined += items[index];
    }
    return joined;
}

void AppendHeader(std::string &out, const SummaryContext &context) {
    out += std::format("# Circuit Summary: {}\n", FormatCircuitTitle(context.SchematicDoc));
    out += std::format("- Backend: {}\n", Core::GetBackend().GetName());
    const double temp = context.SchematicDoc.GetSimulationSettings().Solver.NominalTemperatureCelsius;
    if (temp != Core::DEFAULT_NOMINAL_TEMPERATURE_CELSIUS) {
        out += std::format("- Temperature: {} °C\n", Core::FormatValue(temp));
    }
    out += '\n';
}

void AppendNetlist(std::string &out, const SummaryContext &context) {
    out += "## Netlist\n\n";
    if (context.Circuit.GetEntries().empty()) {
        out += "(empty circuit)\n\n";
        return;
    }
    out += "```spice\n";
    out += context.Circuit.ToSpiceNetlist();
    if (!out.ends_with('\n')) {
        out += '\n';
    }
    out += "```\n\n";
}

void AppendNoSettings(std::string & /*unused*/, const SummaryContext & /*unused*/) {
}

void AppendTransientSettings(std::string &out, const SummaryContext &context) {
    const Core::TransientSettings &tran = context.SchematicDoc.GetSimulationSettings().Transient;
    out += std::format("- Stop time: {}s\n- Max time step: {}s\n- UIC: {}\n",
                       Core::FormatValue(tran.StopTime),
                       Core::FormatValue(tran.TimeStep),
                       context.Circuit.HasInitialConditions() ? "yes" : "no");
    if (tran.Seed != 0) {
        out += std::format("- Seed: {}\n", tran.Seed);
    }
}

void AppendACSweepSettings(std::string &out, const SummaryContext &context) {
    const Core::ACSweepSettings &ac = context.SchematicDoc.GetSimulationSettings().ACSweep;
    out += std::format("- Frequency range: {}\n- Points per decade: {}\n",
                       FormatFrequencyRange(ac.StartFrequency, ac.StopFrequency),
                       ac.PointsPerDecade);
}

void AppendDCSweepSettings(std::string &out, const SummaryContext &context) {
    const SimulationSettings &settings = context.SchematicDoc.GetSimulationSettings();
    out += std::format("- Swept source: {}\n", FormatSweepRange(settings.SweptRange));
    if (settings.StepSource) {
        out += std::format("- Stepped source: {}\n", FormatSweepRange(settings.SteppedRange));
    }
}

void AppendNoiseSettings(std::string &out, const SummaryContext &context) {
    const SimulationSettings &settings = context.SchematicDoc.GetSimulationSettings();
    out += std::format("- Input source: {}\n- Output node: {}\n- Frequency range: {}\n- Points per decade: {}\n",
                       FormatSourceLabel(settings.NoiseSource),
                       FormatOutputNodeLabel(context.ConnectivityMap, settings.NoiseOutput),
                       FormatFrequencyRange(settings.NoiseRange.StartFrequency, settings.NoiseRange.StopFrequency),
                       settings.NoiseRange.PointsPerDecade);
}

void AppendTransferFunctionSettings(std::string &out, const SummaryContext &context) {
    const SimulationSettings &settings = context.SchematicDoc.GetSimulationSettings();
    out += std::format("- Input source: {}\n- Output node: {}\n",
                       FormatSourceLabel(settings.TransferFunctionSource),
                       FormatOutputNodeLabel(context.ConnectivityMap, settings.TransferFunctionOutput));
}

void AppendSensitivitySettings(std::string &out, const SummaryContext &context) {
    const SimulationSettings &settings = context.SchematicDoc.GetSimulationSettings();
    const bool is_ac = settings.SensitivityType == SensitivityKind::AC;
    out += std::format("- Kind: {}\n- Output node: {}\n",
                       is_ac ? "AC" : "DC",
                       FormatOutputNodeLabel(context.ConnectivityMap, settings.SensitivityOutput));
    if (is_ac) {
        out += std::format(
            "- Input source: {}\n- Frequency range: {}\n- Points per decade: {}\n",
            FormatSourceLabel(settings.ACSensitivitySource),
            FormatFrequencyRange(settings.ACSensitivityRange.StartFrequency, settings.ACSensitivityRange.StopFrequency),
            settings.ACSensitivityRange.PointsPerDecade);
    }
}

void AppendPoleZeroSettings(std::string &out, const SummaryContext &context) {
    const SimulationSettings &settings = context.SchematicDoc.GetSimulationSettings();
    out += std::format("- Input source: {}\n- Output node: {}\n",
                       FormatSourceLabel(settings.PoleZeroSource),
                       FormatOutputNodeLabel(context.ConnectivityMap, settings.PoleZeroOutput));
}

void AppendSParameterSettings(std::string &out, const SummaryContext &context) {
    const Core::SParameterSettings &sp = context.SchematicDoc.GetSimulationSettings().SParameters;
    out += std::format("- Frequency range: {}\n", FormatFrequencyRange(sp.StartFrequency, sp.StopFrequency));
    if (sp.IsLogarithmic) {
        out += std::format("- Sweep: logarithmic ({} pts/dec)\n", sp.PointsPerDecade);
    } else {
        out += std::format("- Sweep: linear ({} pts)\n", sp.LinearPoints);
    }
}

void AppendTruthTableSettings(std::string &out, const SummaryContext &context) {
    const SimulationSettings &settings = context.SchematicDoc.GetSimulationSettings();
    if (settings.TruthTableInputs.empty()) {
        out += "- Inputs: all logic inputs\n";
        return;
    }
    out += std::format("- Inputs: {}\n", JoinStrings(settings.TruthTableInputs));
}

void AppendHarmonicBalanceSettings(std::string &out, const SummaryContext &context) {
    const Core::HarmonicBalanceSettings &hb = context.SchematicDoc.GetSimulationSettings().HarmonicBalance;
    out += std::format("- Fundamental frequency: {}\n- Harmonics: {}\n",
                       FormatFrequency(hb.FundamentalFrequency),
                       hb.Harmonics);
    if (hb.Samples > 0) {
        out += std::format("- Samples: {}\n", hb.Samples);
    }
    if (hb.SecondTone.IsEnabled) {
        const char *truncation = hb.SecondTone.Truncation == Core::MixingTruncation::BOX ? "box" : "diamond";
        out +=
            std::format("- Second tone: {} (truncation: {})\n", FormatFrequency(hb.SecondTone.Frequency), truncation);
    }
    if (hb.PowerSweep.IsEnabled) {
        out += std::format("- Power sweep: {} to {} dBm (step {} dB)\n",
                           Core::FormatFixed(hb.PowerSweep.StartPowerDbm, DECIBEL_DECIMALS),
                           Core::FormatFixed(hb.PowerSweep.StopPowerDbm, DECIBEL_DECIMALS),
                           Core::FormatFixed(hb.PowerSweep.StepPowerDbm, DECIBEL_DECIMALS));
    }
    if (hb.LoadPull.IsEnabled) {
        out += std::format("- Load-pull: Pin {} dBm, {}x{} grid (radius {:.2f})\n",
                           Core::FormatFixed(hb.LoadPull.InputPowerDbm, DECIBEL_DECIMALS),
                           hb.LoadPull.PointsPerSide,
                           hb.LoadPull.PointsPerSide,
                           hb.LoadPull.GridRadius);
    }
}

void AppendLoopStabilitySettings(std::string &out, const SummaryContext &context) {
    const Core::LoopStabilitySettings &stb = context.SchematicDoc.GetSimulationSettings().LoopStability;
    out += std::format("- Probe: {}\n- Frequency range: {}\n- Points per decade: {}\n",
                       FormatSourceLabel(stb.Probe),
                       FormatFrequencyRange(stb.StartFrequency, stb.StopFrequency),
                       stb.PointsPerDecade);
}

void AppendMonteCarloSettings(std::string &out, const SimulationSettings &settings) {
    const Core::MonteCarloSettings &mc = settings.MonteCarlo;
    out += std::format("- Monte Carlo: {} runs, {} distribution, {} sampling",
                       mc.Runs,
                       Core::GetDistributionName(mc.Distribution),
                       Core::GetSamplingName(mc.Sampling));
    if (mc.Seed != 0) {
        out += std::format(", seed {}", mc.Seed);
    }
    out += '\n';
}

template <typename Result>
void AppendStepNote(std::string &out,
                    const std::optional<StepFamily<Result>> &steps,
                    const std::optional<StepFamily2D<Result>> &grid) {
    if (!steps || steps->Values.empty()) {
        return;
    }
    if (grid && !grid->Values.empty()) {
        out += std::format("Outer step: {} ({} of {}), ",
                           FormatStepValue(grid->Parameter, grid->Values[grid->Selected], grid->Unit),
                           grid->Selected + 1,
                           grid->Values.size());
        out += std::format("inner step: {} ({} of {})\n\n",
                           FormatStepValue(steps->Parameter, steps->Values[steps->Selected], steps->Unit),
                           steps->Selected + 1,
                           steps->Values.size());
        return;
    }
    out += std::format("Shown step: {} ({} of {})\n\n",
                       FormatStepValue(steps->Parameter, steps->Values[steps->Selected], steps->Unit),
                       steps->Selected + 1,
                       steps->Values.size());
}

void AppendOperatingPointTable(std::string &out, const Core::OperatingPoint &op, const Connectivity &connectivity) {
    ResultTable table{.Columns = {"Signal", "Value"}, .Rows = {}};
    for (std::size_t node = 1; node < op.NodeVoltages.size(); ++node) {
        table.Rows.push_back({MakeTextCell(GetVoltageLabel(connectivity, static_cast<int>(node))),
                              MakeTextCell(std::format("{}V", Core::FormatValue(op.NodeVoltages[node])))});
    }
    for (const Core::ComponentCurrent &current : op.Currents) {
        table.Rows.push_back({MakeTextCell(std::format("I({})", current.Name)),
                              MakeTextCell(std::format("{}A", Core::FormatValue(current.Current)))});
    }
    if (table.Rows.empty()) {
        out += "No node voltages or currents recorded.\n\n";
        return;
    }
    out += FormatResultTableMarkdown(table);
    out += '\n';
}

void AppendOperatingPointResult(std::string &out, const SummaryContext &context) {
    if (const std::optional<Core::OperatingPoint> &op = context.Results.GetOperatingPoint()) {
        AppendStepNote(out, context.Results.GetOperatingPointSteps(), context.Results.GetOperatingPointGrid());
        AppendOperatingPointTable(out, *op, context.ConnectivityMap);
    }
}

void AppendOperatingPointSection(std::string &out, const SummaryContext &context) {
    const std::optional<Core::OperatingPoint> &op = context.Results.GetOperatingPoint();
    if (!op) {
        return;
    }
    out += "### Operating Point\n\n";
    AppendStepNote(out, context.Results.GetOperatingPointSteps(), context.Results.GetOperatingPointGrid());
    AppendOperatingPointTable(out, *op, context.ConnectivityMap);
}

void AppendTransientRow(ResultTable &table,
                        std::string label,
                        const std::span<const double> times,
                        const std::span<const double> values,
                        const std::string_view unit) {
    const std::optional<TraceStatistics> stats =
        times.size() >= 2 ? ComputeTraceStatistics(times, values, times.front(), times.back()) : std::nullopt;
    if (!stats) {
        return;
    }
    const auto format_val = [unit](const double value) { return std::format("{}{}", Core::FormatValue(value), unit); };
    const std::string freq = stats->Frequency ? FormatFrequency(*stats->Frequency) : "-";
    table.Rows.push_back({MakeTextCell(std::move(label)),
                          MakeTextCell(format_val(stats->Minimum)),
                          MakeTextCell(format_val(stats->Maximum)),
                          MakeTextCell(format_val(stats->Mean)),
                          MakeTextCell(format_val(stats->RMS)),
                          MakeTextCell(format_val(stats->PeakToPeak)),
                          MakeTextCell(freq)});
}

ResultTable
BuildTransientTable(const Core::Transient &transient, const Measurements &measured, const Connectivity &connectivity) {
    ResultTable table{.Columns = {"Trace", "Min", "Max", "Mean", "RMS", "Pk-Pk", "Freq"}, .Rows = {}};
    for (std::size_t node = 1; node < transient.NodeVoltages.size(); ++node) {
        if (measured.IsVoltageMeasured(static_cast<int>(node))) {
            AppendTransientRow(table,
                               GetVoltageLabel(connectivity, static_cast<int>(node)),
                               transient.Times,
                               transient.NodeVoltages[node],
                               "V");
        }
    }
    for (const Core::ComponentTrace &current : transient.Currents) {
        if (measured.IsCurrentMeasured(current.Name)) {
            AppendTransientRow(table, std::format("I({})", current.Name), transient.Times, current.Values, "A");
        }
    }
    return table;
}

void AppendTransientSummary(std::string &out, const SummaryContext &context) {
    const std::optional<Core::Transient> &transient = context.Results.GetTransient();
    if (!transient) {
        return;
    }
    AppendStepNote(out, context.Results.GetTransientSteps(), context.Results.GetTransientGrid());
    if (transient->Times.empty()) {
        out += "No transient samples recorded.\n\n";
        return;
    }
    out += std::format("- Span: {}s to {}s ({} samples, {})\n\n",
                       Core::FormatValue(transient->Times.front()),
                       Core::FormatValue(transient->Times.back()),
                       transient->Times.size(),
                       transient->IsComplete ? "complete" : "stopped / incomplete");
    const ResultTable table =
        BuildTransientTable(*transient, context.SchematicDoc.GetMeasurements(), context.ConnectivityMap);
    out += table.Rows.empty() ? "No measured traces selected.\n\n" : FormatResultTableMarkdown(table) + "\n";
}

std::optional<double> FindMinimumFinite(const std::span<const double> values) {
    std::optional<double> lowest;
    for (const double value : values) {
        if (std::isfinite(value)) {
            lowest = lowest ? std::min(*lowest, value) : value;
        }
    }
    return lowest;
}

std::string FormatDecibelsCell(const std::optional<double> value) {
    return value ? std::format("{} dB", Core::FormatFixed(*value, DECIBEL_DECIMALS)) : "-";
}

std::string FormatFrequencyCell(const std::optional<double> value) {
    return value ? FormatFrequency(*value) : "-";
}

void AppendACTraceRow(ResultTable &table,
                      std::string label,
                      const std::span<const double> frequencies,
                      const std::span<const double> magnitudes_db,
                      const std::span<const double> phases_deg) {
    const std::optional<BodeStatistics> stats =
        frequencies.size() >= 2
            ? ComputeBodeStatistics(frequencies, magnitudes_db, phases_deg, frequencies.front(), frequencies.back())
            : std::nullopt;
    if (!stats) {
        return;
    }
    const std::string phase_margin =
        stats->PhaseMargin ? std::format("{} deg", Core::FormatFixed(*stats->PhaseMargin, DECIBEL_DECIMALS)) : "-";
    table.Rows.push_back({MakeTextCell(std::move(label)),
                          MakeTextCell(FormatDecibelsCell(stats->PeakGain)),
                          MakeTextCell(FormatFrequency(stats->PeakFrequency)),
                          MakeTextCell(FormatDecibelsCell(FindMinimumFinite(magnitudes_db))),
                          MakeTextCell(FormatFrequencyCell(stats->LowerCutoff)),
                          MakeTextCell(FormatFrequencyCell(stats->UpperCutoff)),
                          MakeTextCell(FormatFrequencyCell(stats->UnityGainFrequency)),
                          MakeTextCell(phase_margin)});
}

ResultTable
BuildACSweepTable(const Core::ACSweep &sweep, const Measurements &measured, const Connectivity &connectivity) {
    ResultTable table{
        .Columns =
            {"Trace", "Peak Gain", "Peak Freq", "Min Gain", "-3 dB Low", "-3 dB High", "0 dB Freq", "Phase Margin"},
        .Rows = {}};
    for (std::size_t node = 1; node < sweep.NodeMagnitudesDecibels.size(); ++node) {
        if (measured.IsVoltageMeasured(static_cast<int>(node)) && node < sweep.NodePhasesDegrees.size()) {
            AppendACTraceRow(table,
                             GetVoltageLabel(connectivity, static_cast<int>(node)),
                             sweep.Frequencies,
                             sweep.NodeMagnitudesDecibels[node],
                             sweep.NodePhasesDegrees[node]);
        }
    }
    for (std::size_t index = 0; index < sweep.CurrentMagnitudesDecibels.size(); ++index) {
        const Core::ComponentTrace &mag = sweep.CurrentMagnitudesDecibels[index];
        if (measured.IsCurrentMeasured(mag.Name) && index < sweep.CurrentPhasesDegrees.size()) {
            AppendACTraceRow(table,
                             std::format("I({})", mag.Name),
                             sweep.Frequencies,
                             mag.Values,
                             sweep.CurrentPhasesDegrees[index].Values);
        }
    }
    return table;
}

void AppendACSweepSummary(std::string &out, const SummaryContext &context) {
    const std::optional<Core::ACSweep> &sweep = context.Results.GetACSweep();
    if (!sweep) {
        return;
    }
    AppendStepNote(out, context.Results.GetACSweepSteps(), context.Results.GetACSweepGrid());
    if (sweep->Frequencies.empty()) {
        out += "No AC sweep frequency points recorded.\n\n";
        return;
    }
    out += std::format("- Frequency range: {} ({} points, {})\n\n",
                       FormatFrequencyRange(sweep->Frequencies.front(), sweep->Frequencies.back()),
                       sweep->Frequencies.size(),
                       sweep->IsComplete ? "complete" : "stopped / incomplete");
    const ResultTable table =
        BuildACSweepTable(*sweep, context.SchematicDoc.GetMeasurements(), context.ConnectivityMap);
    out += table.Rows.empty() ? "No measured traces selected.\n\n" : FormatResultTableMarkdown(table) + "\n";
}

template <typename TraceGetter>
std::optional<std::pair<double, double>> ComputeCurveRange(const Core::DCSweep &sweep, const TraceGetter &get_values) {
    if (sweep.SweptValues.size() < 2) {
        return std::nullopt;
    }
    std::optional<std::pair<double, double>> bounds;
    for (const Core::DCSweepCurve &curve : sweep.Curves) {
        const std::span<const double> values = get_values(curve);
        const std::optional<SweepStatistics> stats =
            ComputeSweepStatistics(sweep.SweptValues, values, sweep.SweptValues.front(), sweep.SweptValues.back());
        if (!stats) {
            continue;
        }
        bounds = bounds ? std::pair{std::min(bounds->first, stats->Minimum), std::max(bounds->second, stats->Maximum)}
                        : std::pair{stats->Minimum, stats->Maximum};
    }
    return bounds;
}

template <typename TraceGetter>
void AppendDCSweepRow(ResultTable &table,
                      const Core::DCSweep &sweep,
                      std::string label,
                      const std::string_view unit,
                      const TraceGetter &get_values) {
    const std::optional<std::pair<double, double>> bounds = ComputeCurveRange(sweep, get_values);
    if (!bounds) {
        return;
    }
    table.Rows.push_back({MakeTextCell(std::move(label)),
                          MakeTextCell(std::format("{}{}", Core::FormatValue(bounds->first), unit)),
                          MakeTextCell(std::format("{}{}", Core::FormatValue(bounds->second), unit))});
}

ResultTable
BuildDCSweepTable(const Core::DCSweep &sweep, const Measurements &measured, const Connectivity &connectivity) {
    ResultTable table{.Columns = {"Trace", "Min", "Max"}, .Rows = {}};
    const Core::DCSweepCurve &first = sweep.Curves.front();
    for (std::size_t node = 1; node < first.NodeVoltages.size(); ++node) {
        if (measured.IsVoltageMeasured(static_cast<int>(node))) {
            AppendDCSweepRow(table,
                             sweep,
                             GetVoltageLabel(connectivity, static_cast<int>(node)),
                             "V",
                             [node](const Core::DCSweepCurve &curve) {
                                 return node < curve.NodeVoltages.size()
                                          ? std::span<const double>(curve.NodeVoltages[node])
                                          : std::span<const double>{};
                             });
        }
    }
    for (std::size_t index = 0; index < first.Currents.size(); ++index) {
        const std::string &name = first.Currents[index].Name;
        if (measured.IsCurrentMeasured(name)) {
            AppendDCSweepRow(table, sweep, std::format("I({})", name), "A", [index](const Core::DCSweepCurve &curve) {
                return index < curve.Currents.size() ? std::span<const double>(curve.Currents[index].Values)
                                                     : std::span<const double>{};
            });
        }
    }
    return table;
}

void AppendDCSweepSummary(std::string &out, const SummaryContext &context) {
    const std::optional<Core::DCSweep> &sweep = context.Results.GetDCSweep();
    if (!sweep || sweep->SweptValues.empty() || sweep->Curves.empty()) {
        return;
    }
    out += std::format("- Swept: {} from {}{} to {}{} ({} points, {})\n",
                       sweep->SweptSource,
                       Core::FormatValue(sweep->SweptValues.front()),
                       sweep->SweptUnit,
                       Core::FormatValue(sweep->SweptValues.back()),
                       sweep->SweptUnit,
                       sweep->SweptValues.size(),
                       sweep->IsComplete ? "complete" : "stopped / incomplete");
    if (!sweep->SteppedSource.empty()) {
        out += std::format("- Stepped: {} ({} curves)\n", sweep->SteppedSource, sweep->Curves.size());
    }
    out += '\n';
    const ResultTable table =
        BuildDCSweepTable(*sweep, context.SchematicDoc.GetMeasurements(), context.ConnectivityMap);
    out += table.Rows.empty() ? "No measured traces selected.\n\n" : FormatResultTableMarkdown(table) + "\n";
}

void AppendNoiseSummary(std::string &out, const SummaryContext &context) {
    const std::optional<Core::Noise> &noise = context.Results.GetNoise();
    if (!noise) {
        return;
    }
    const std::string output_label = GetVoltageLabel(context.ConnectivityMap, noise->OutputNode);
    if (!noise->Frequencies.empty()) {
        out += std::format("- Frequency range: {} ({} points)\n",
                           FormatFrequencyRange(noise->Frequencies.front(), noise->Frequencies.back()),
                           noise->Frequencies.size());
    }
    out += std::format("- Total output noise ({}): {}V RMS\n", output_label, Core::FormatValue(noise->OutputTotal));
    out += std::format("- Total input-referred noise ({}): {}{} RMS\n\n",
                       noise->InputSource,
                       Core::FormatValue(noise->InputTotal),
                       noise->InputUnit);
    if (noise->Contributions.empty()) {
        return;
    }
    const std::size_t count = std::min(noise->Contributions.size(), MAX_NOISE_CONTRIBUTORS);
    const double total_power = noise->OutputTotal * noise->OutputTotal;
    ResultTable table{.Columns = {"Contributor", "Output Noise", "Share"}, .Rows = {}};
    for (std::size_t index = 0; index < count; ++index) {
        const Core::NoiseContribution &item = noise->Contributions[index];
        const double share = total_power > 0.0 ? (item.OutputTotal * item.OutputTotal / total_power) * 100.0 : 0.0;
        table.Rows.push_back({MakeTextCell(item.Name),
                              MakeTextCell(std::format("{}V", Core::FormatValue(item.OutputTotal))),
                              MakeTextCell(FormatFixed(share, "%"))});
    }
    out += std::format("Top {} noise contributors:\n\n", count);
    out += FormatResultTableMarkdown(table);
    out += '\n';
}

void AppendTransferFunctionSummary(std::string &out, const SummaryContext &context) {
    const std::optional<Core::TransferFunction> &tf = context.Results.GetTransferFunction();
    if (!tf) {
        return;
    }
    out +=
        std::format("- From {} to {}\n\n", tf->InputSource, GetVoltageLabel(context.ConnectivityMap, tf->OutputNode));
    out += FormatResultTableMarkdown(TabulateTransferFunction(*tf));
    out += '\n';
}

void AppendDCSensitivitySummary(std::string &out,
                                const Core::Sensitivity &sensitivity,
                                const Connectivity &connectivity) {
    out += std::format("- DC sensitivity of {}\n", GetVoltageLabel(connectivity, sensitivity.OutputNode));
    if (const std::optional<std::string> worst_case = FormatWorstCaseSummary(sensitivity)) {
        out += std::format("- {}\n", *worst_case);
    }
    out += '\n';
    const std::vector<SensitivityRow> rows = MakeSensitivityRows(sensitivity);
    const std::size_t count = std::min(rows.size(), MAX_SENSITIVITY_PARTS);
    ResultTable table{.Columns = {"Part", "Value", "Absolute", "Per 1 %", "Share"}, .Rows = {}};
    for (std::size_t index = 0; index < count; ++index) {
        const SensitivityRow &row = rows[index];
        table.Rows.push_back({MakeTextCell(row.Part),
                              MakeTextCell(row.Value.empty() ? "-" : row.Value),
                              MakeTextCell(row.Absolute),
                              MakeTextCell(row.Normalized),
                              MakeTextCell(row.ShareText)});
    }
    out += FormatResultTableMarkdown(table);
    if (rows.size() > count) {
        out += std::format("\n(showing top {} of {} parts)\n", count, rows.size());
    }
    out += '\n';
}

void AppendACSensitivitySummary(std::string &out, const SummaryContext &context) {
    const std::optional<Core::ACSensitivity> &ac = context.Results.GetACSensitivity();
    if (!ac) {
        return;
    }
    const std::size_t freq_index =
        ac->Frequencies.empty() ? 0 : std::min(context.Results.GetACSensitivityFrequency(), ac->Frequencies.size() - 1);
    out += std::format("- AC sensitivity of {} from {}\n",
                       GetVoltageLabel(context.ConnectivityMap, ac->OutputNode),
                       ac->InputSource);
    if (!ac->Frequencies.empty()) {
        out += std::format("- Frequency range: {}, evaluated at {}\n",
                           FormatFrequencyRange(ac->Frequencies.front(), ac->Frequencies.back()),
                           FormatFrequency(ac->Frequencies[freq_index]));
    }
    if (const std::optional<std::string> worst_case = FormatACWorstCaseSummary(*ac, freq_index)) {
        out += std::format("- {}\n", *worst_case);
    }
    out += '\n';
    const std::vector<ACSensitivityRow> rows = MakeACSensitivityRows(*ac, freq_index);
    const std::size_t count = std::min(rows.size(), MAX_SENSITIVITY_PARTS);
    ResultTable table{.Columns = {"Part", "Value", "Gain / 1%", "Phase / 1%"}, .Rows = {}};
    for (std::size_t index = 0; index < count; ++index) {
        const ACSensitivityRow &row = rows[index];
        table.Rows.push_back(
            {MakeTextCell(row.Part), MakeTextCell(row.Value), MakeTextCell(row.Magnitude), MakeTextCell(row.Phase)});
    }
    out += FormatResultTableMarkdown(table);
    if (rows.size() > count) {
        out += std::format("\n(showing top {} of {} parts)\n", count, rows.size());
    }
    out += '\n';
}

void AppendSensitivitySummary(std::string &out, const SummaryContext &context) {
    if (const std::optional<Core::Sensitivity> &dc = context.Results.GetSensitivity()) {
        AppendDCSensitivitySummary(out, *dc, context.ConnectivityMap);
    } else {
        AppendACSensitivitySummary(out, context);
    }
}

void AppendPoleZeroSummary(std::string &out, const SummaryContext &context) {
    const std::optional<Core::PoleZero> &pz = context.Results.GetPoleZero();
    if (!pz) {
        return;
    }
    out += std::format("- Transfer: {} per {} of {}\n",
                       GetVoltageLabel(context.ConnectivityMap, pz->OutputNode),
                       pz->InputUnit,
                       pz->InputSource);
    const std::string cancelled = DescribeCancelledPairs(pz->CancelledPairs);
    if (!cancelled.empty()) {
        out += std::format("- {}\n", cancelled);
    }
    out += '\n';
    const std::vector<PoleZeroRow> rows = MakePoleZeroRows(*pz);
    if (rows.empty()) {
        out += "No poles or zeros remaining.\n\n";
        return;
    }
    ResultTable table{.Columns = {"Root", "Real (rad/s)", "Imaginary (rad/s)", "Frequency", "Q", "Damping", "Plane"},
                      .Rows = {}};
    for (const PoleZeroRow &row : rows) {
        table.Rows.push_back({MakeTextCell(row.Kind),
                              MakeTextCell(row.Real),
                              MakeTextCell(row.Imaginary),
                              MakeTextCell(row.Frequency),
                              MakeTextCell(row.Quality),
                              MakeTextCell(row.Damping),
                              MakeTextCell(row.IsRightHalfPlane ? "RHP" : "LHP")});
    }
    out += FormatResultTableMarkdown(table);
    out += '\n';
}

std::vector<std::size_t> SampleEdgeMidEndIndices(const std::size_t count) {
    if (count == 0) {
        return {};
    }
    if (count == 1) {
        return {0};
    }
    if (count == 2) {
        return {0, 1};
    }
    return {0, count / 2, count - 1};
}

ResultTable BuildSParametersSampleTable(const Core::SParameters &sp) {
    const int shown_ports = std::min(sp.GetPortCount(), MAX_FULL_SPARAM_PORTS);
    ResultTable table{.Columns = {"Frequency"}, .Rows = {}};
    for (int row = 1; row <= shown_ports; ++row) {
        for (int col = 1; col <= shown_ports; ++col) {
            table.Columns.push_back(std::format("S{}{}", row, col));
        }
    }
    for (const std::size_t index : SampleEdgeMidEndIndices(sp.Frequencies.size())) {
        std::vector<ResultCell> cells = {MakeTextCell(FormatFrequency(sp.Frequencies[index]))};
        for (int row = 1; row <= shown_ports; ++row) {
            for (int col = 1; col <= shown_ports; ++col) {
                const std::complex<double> value = sp.Get(index, row, col);
                cells.push_back(MakeTextCell(std::format("{} dB @ {} deg",
                                                         Core::FormatFixed(Core::ToDecibels(value), DECIBEL_DECIMALS),
                                                         Core::FormatFixed(Core::ToDegrees(value), PERCENT_DECIMALS))));
            }
        }
        table.Rows.push_back(std::move(cells));
    }
    return table;
}

void AppendSParametersSummary(std::string &out, const SummaryContext &context) {
    const std::optional<Core::SParameters> &sp = context.Results.GetSParameters();
    if (!sp) {
        return;
    }
    out += std::format("- Ports: {}\n", sp->GetPortCount());
    if (!sp->Frequencies.empty()) {
        out += std::format("- Frequency range: {} ({} points)\n",
                           FormatFrequencyRange(sp->Frequencies.front(), sp->Frequencies.back()),
                           sp->Frequencies.size());
    }
    if (IsTwoPort(*sp)) {
        const std::string stability = DescribeStability(ComputeTwoPortSweep(*sp));
        if (!stability.empty()) {
            out += std::format("- 2-port stability: {}\n", stability);
        }
    }
    out += '\n';
    out += FormatResultTableMarkdown(BuildSParametersSampleTable(*sp));
    out += '\n';
}

void AppendTruthTableSummary(std::string &out, const SummaryContext &context) {
    const std::optional<Core::TruthTable> &truth_table = context.Results.GetTruthTable();
    if (!truth_table) {
        return;
    }
    std::vector<std::string> output_labels;
    output_labels.reserve(truth_table->OutputNodes.size());
    for (const int node : truth_table->OutputNodes) {
        output_labels.push_back(GetVoltageLabel(context.ConnectivityMap, node));
    }
    ResultTable table = TabulateTruthTable(*truth_table, output_labels, FindLogicNodes(context.Circuit));
    const std::size_t total_rows = table.Rows.size();
    if (total_rows > MAX_TRUTH_TABLE_ROWS) {
        table.Rows.resize(MAX_TRUTH_TABLE_ROWS);
    }
    out += FormatResultTableMarkdown(table);
    if (total_rows > MAX_TRUTH_TABLE_ROWS) {
        out += std::format("\n(truncated: showing {} of {} rows)\n", MAX_TRUTH_TABLE_ROWS, total_rows);
    }
    out += '\n';
}

void AppendHarmonicTraceDetails(std::string &out,
                                const std::string &label,
                                const std::string_view unit,
                                const std::span<const std::complex<double>> phasors,
                                const Core::HarmonicBalance &hb) {
    if (phasors.empty()) {
        return;
    }
    const double dc = phasors[0].real();
    if (hb.Products.empty()) {
        const double thd_percent = Core::ComputeHarmonicBalanceThd(phasors) * 100.0;
        out += std::format("- {}: DC = {}{}, THD = {}%\n",
                           label,
                           Core::FormatValue(dc),
                           unit,
                           Core::FormatFixed(thd_percent, DECIBEL_DECIMALS));
    } else {
        const Core::TraceIm3 im3 = Core::ComputeTraceIm3(phasors, hb.Products);
        const std::string im3_text =
            im3.WorstIm3Dbc ? std::format("{} dBc", Core::FormatFixed(*im3.WorstIm3Dbc, DECIBEL_DECIMALS)) : "-";
        out += std::format("- {}: DC = {}{}, worst IM3 = {}\n", label, Core::FormatValue(dc), unit, im3_text);
    }
    const std::size_t count = std::min({phasors.size(), hb.Frequencies.size(), MAX_HARMONICS_SHOWN + 1});
    for (std::size_t index = 1; index < count; ++index) {
        out += std::format("  - {}: {}{}\n",
                           FormatFrequency(hb.Frequencies[index]),
                           Core::FormatValue(std::abs(phasors[index])),
                           unit);
    }
}

void AppendSingleHarmonicBalanceSummary(std::string &out,
                                        const Core::HarmonicBalance &hb,
                                        const SummaryContext &context) {
    out += std::format("- Fundamental frequency: {}\n", FormatFrequency(hb.FundamentalFrequency));
    if (hb.SecondToneFrequency) {
        out += std::format("- Second tone: {}\n", FormatFrequency(*hb.SecondToneFrequency));
    }
    if (!hb.Strategy.empty()) {
        out += std::format("- Solver: {} ({} iterations)\n", hb.Strategy, hb.Iterations);
    }
    out += '\n';
    const Measurements &measured = context.SchematicDoc.GetMeasurements();
    bool has_trace = false;
    for (std::size_t node = 1; node < hb.NodePhasors.size(); ++node) {
        if (measured.IsVoltageMeasured(static_cast<int>(node))) {
            has_trace = true;
            AppendHarmonicTraceDetails(out,
                                       GetVoltageLabel(context.ConnectivityMap, static_cast<int>(node)),
                                       "V",
                                       hb.NodePhasors[node],
                                       hb);
        }
    }
    for (const Core::ComponentPhasors &current : hb.CurrentPhasors) {
        if (measured.IsCurrentMeasured(current.Name)) {
            has_trace = true;
            AppendHarmonicTraceDetails(out, std::format("I({})", current.Name), "A", current.Phasors, hb);
        }
    }
    if (!has_trace) {
        out += "No measured traces selected.\n";
    }
    out += '\n';
}

std::optional<double> FindPeakPowerSweepPae(const Core::PowerSweep &ps) {
    std::optional<double> peak_pae;
    for (const Core::PowerSweepPoint &point : ps.Points) {
        if (point.PowerAddedEfficiencyPercent) {
            peak_pae =
                peak_pae ? std::max(*peak_pae, *point.PowerAddedEfficiencyPercent) : *point.PowerAddedEfficiencyPercent;
        }
    }
    return peak_pae;
}

void AppendPowerSweepSummary(std::string &out, const Core::PowerSweep &ps) {
    out += std::format("- Fundamental frequency: {}\n", FormatFrequency(ps.FundamentalFrequency));
    if (!ps.Points.empty()) {
        out += std::format("- Input power range: {} to {} dBm ({} points, {})\n",
                           Core::FormatFixed(ps.Points.front().InputPowerDbm, DECIBEL_DECIMALS),
                           Core::FormatFixed(ps.Points.back().InputPowerDbm, DECIBEL_DECIMALS),
                           ps.Points.size(),
                           ps.IsComplete ? "complete" : "stopped / incomplete");
        const auto peak_pout = std::ranges::max_element(ps.Points, {}, &Core::PowerSweepPoint::OutputPowerDbm);
        out += std::format("- Peak Pout: {} dBm (at Pin {} dBm, gain {} dB)\n",
                           Core::FormatFixed(peak_pout->OutputPowerDbm, DECIBEL_DECIMALS),
                           Core::FormatFixed(peak_pout->InputPowerDbm, DECIBEL_DECIMALS),
                           Core::FormatFixed(peak_pout->GainDecibels, DECIBEL_DECIMALS));
        if (const std::optional<double> peak_pae = FindPeakPowerSweepPae(ps)) {
            out += std::format("- Peak PAE: {} %\n", Core::FormatFixed(*peak_pae, PERCENT_DECIMALS));
        }
    }
    if (ps.OneDecibelCompression) {
        out += std::format("- P1dB: input {} dBm, output {} dBm\n",
                           Core::FormatFixed(ps.OneDecibelCompression->InputPowerDbm, DECIBEL_DECIMALS),
                           Core::FormatFixed(ps.OneDecibelCompression->OutputPowerDbm, DECIBEL_DECIMALS));
    }
    if (ps.ThirdOrderIntercept) {
        out += std::format("- IP3: IIP3 {} dBm, OIP3 {} dBm\n",
                           Core::FormatFixed(ps.ThirdOrderIntercept->InputPowerDbm, DECIBEL_DECIMALS),
                           Core::FormatFixed(ps.ThirdOrderIntercept->OutputPowerDbm, DECIBEL_DECIMALS));
    }
    out += '\n';
}

const Core::LoadPullPoint *FindBestLoadPullPae(const Core::LoadPull &lp) {
    const Core::LoadPullPoint *best = nullptr;
    for (const Core::LoadPullPoint &point : lp.Points) {
        if (point.PowerAddedEfficiencyPercent
            && (best == nullptr || !best->PowerAddedEfficiencyPercent
                || *point.PowerAddedEfficiencyPercent > *best->PowerAddedEfficiencyPercent)) {
            best = &point;
        }
    }
    return best;
}

void AppendLoadPullSummary(std::string &out, const Core::LoadPull &lp) {
    out += std::format("- Fundamental frequency: {}, Pin: {} dBm\n",
                       FormatFrequency(lp.FundamentalFrequency),
                       Core::FormatFixed(lp.InputPowerDbm, DECIBEL_DECIMALS));
    out += std::format("- Converged loads: {} of {} ({})\n",
                       lp.Points.size(),
                       lp.LoadCount,
                       lp.IsComplete ? "complete" : "stopped / incomplete");
    if (!lp.Points.empty()) {
        const auto peak_pout = std::ranges::max_element(lp.Points, {}, &Core::LoadPullPoint::OutputPowerDbm);
        out += std::format("- Peak Pout: {} dBm (gain {} dB, Zload = {:.3g} {:+.3g}j ohm)\n",
                           Core::FormatFixed(peak_pout->OutputPowerDbm, DECIBEL_DECIMALS),
                           Core::FormatFixed(peak_pout->GainDecibels, DECIBEL_DECIMALS),
                           peak_pout->LoadImpedance.real(),
                           peak_pout->LoadImpedance.imag());
        if (const Core::LoadPullPoint *best_pae = FindBestLoadPullPae(lp);
            best_pae != nullptr && best_pae->PowerAddedEfficiencyPercent) {
            out += std::format("- Peak PAE: {} % (Zload = {:.3g} {:+.3g}j ohm)\n",
                               Core::FormatFixed(*best_pae->PowerAddedEfficiencyPercent, PERCENT_DECIMALS),
                               best_pae->LoadImpedance.real(),
                               best_pae->LoadImpedance.imag());
        }
    }
    out += '\n';
}

void AppendHarmonicBalanceSummary(std::string &out, const SummaryContext &context) {
    if (const std::optional<Core::LoadPull> &lp = context.Results.GetLoadPull()) {
        AppendLoadPullSummary(out, *lp);
    } else if (const std::optional<Core::PowerSweep> &ps = context.Results.GetPowerSweep()) {
        AppendPowerSweepSummary(out, *ps);
    } else if (const std::optional<Core::HarmonicBalance> &hb = context.Results.GetHarmonicBalance()) {
        AppendSingleHarmonicBalanceSummary(out, *hb, context);
    }
}

void AppendLoopStabilitySummary(std::string &out, const SummaryContext &context) {
    const std::optional<Core::LoopStability> &loop = context.Results.GetLoopStability();
    if (!loop) {
        return;
    }
    out += std::format("- Probe: {}\n", loop->Probe);
    if (!loop->Frequencies.empty()) {
        out += std::format("- Frequency range: {} ({} points)\n",
                           FormatFrequencyRange(loop->Frequencies.front(), loop->Frequencies.back()),
                           loop->Frequencies.size());
    }
    if (loop->PhaseMarginDegrees && loop->UnityGainFrequency) {
        out += std::format("- Phase margin: {} deg at {}\n",
                           Core::FormatFixed(*loop->PhaseMarginDegrees, DECIBEL_DECIMALS),
                           FormatFrequency(*loop->UnityGainFrequency));
    } else {
        out += "- Phase margin: none (no 0 dB crossover in sweep)\n";
    }
    if (loop->GainMarginDecibels && loop->PhaseCrossoverFrequency) {
        out += std::format("- Gain margin: {} dB at {}\n",
                           Core::FormatFixed(*loop->GainMarginDecibels, DECIBEL_DECIMALS),
                           FormatFrequency(*loop->PhaseCrossoverFrequency));
    } else {
        out += "- Gain margin: none (no -180 deg crossover in sweep)\n";
    }
    out += '\n';
}

constexpr std::array<AnalysisFormatterEntry, ANALYSIS_COUNT> ANALYSIS_FORMATTERS = {{
    {Analysis::OPERATING_POINT, AppendNoSettings, AppendOperatingPointResult},
    {Analysis::TRANSIENT, AppendTransientSettings, AppendTransientSummary},
    {Analysis::AC_SWEEP, AppendACSweepSettings, AppendACSweepSummary},
    {Analysis::DC_SWEEP, AppendDCSweepSettings, AppendDCSweepSummary},
    {Analysis::NOISE, AppendNoiseSettings, AppendNoiseSummary},
    {Analysis::TRANSFER_FUNCTION, AppendTransferFunctionSettings, AppendTransferFunctionSummary},
    {Analysis::SENSITIVITY, AppendSensitivitySettings, AppendSensitivitySummary},
    {Analysis::POLE_ZERO, AppendPoleZeroSettings, AppendPoleZeroSummary},
    {Analysis::S_PARAMETERS, AppendSParameterSettings, AppendSParametersSummary},
    {Analysis::TRUTH_TABLE, AppendTruthTableSettings, AppendTruthTableSummary},
    {Analysis::HARMONIC_BALANCE, AppendHarmonicBalanceSettings, AppendHarmonicBalanceSummary},
    {Analysis::LOOP_STABILITY, AppendLoopStabilitySettings, AppendLoopStabilitySummary},
}};

const AnalysisFormatterEntry *FindFormatter(const Analysis analysis) {
    const auto found = std::ranges::find(ANALYSIS_FORMATTERS, analysis, &AnalysisFormatterEntry::Kind);
    return found != ANALYSIS_FORMATTERS.end() ? &*found : nullptr;
}

void AppendAnalysisSettings(std::string &out, const SummaryContext &context) {
    const SimulationSettings &settings = context.SchematicDoc.GetSimulationSettings();
    out += "## Analysis Settings\n\n";
    out += std::format("- Analysis: {}\n", GetAnalysisName(context.TargetAnalysis));
    if (const AnalysisFormatterEntry *entry = FindFormatter(context.TargetAnalysis)) {
        entry->FormatSettings(out, context);
    }
    if (IsRepeatable(context.TargetAnalysis)) {
        if (settings.ParameterStep.Enabled) {
            out += FormatStepLine("Parameter step", settings.ParameterStep);
        }
        if (settings.ParameterStep2.Enabled) {
            out += FormatStepLine("Second parameter step", settings.ParameterStep2);
        }
        if (settings.MonteCarlo.Enabled) {
            AppendMonteCarloSettings(out, settings);
        }
    }
    out += '\n';
}

void AppendTargetAnalysisSummary(std::string &out, const SummaryContext &context) {
    out += std::format("## Results ({})\n\n", GetAnalysisName(context.TargetAnalysis));
    if (!context.Results.HasResult(context.TargetAnalysis)) {
        out += "No results available yet.\n\n";
        return;
    }
    if (const AnalysisFormatterEntry *entry = FindFormatter(context.TargetAnalysis)) {
        entry->FormatResult(out, context);
        return;
    }
    out += "No results available yet.\n\n";
}

std::string FormatMonteCarloStat(const std::optional<double> value, const char *unit) {
    return value ? FormatMeasureValue(*value, unit) : std::string("-");
}

ResultTable BuildMonteCarloSummaryTable(const MonteCarloTable &mc, const Connectivity &connectivity) {
    ResultTable table{.Columns = {"Measurement", "Nominal", "Mean", "Std Dev", "Min", "Max"}, .Rows = {}};
    for (std::size_t col = 0; col < mc.Columns.size(); ++col) {
        const char *unit = GetColumnUnit(mc.Columns[col]);
        const std::optional<double> nominal =
            !mc.Runs.empty() && col < mc.Runs.front().Measures.size() ? mc.Runs.front().Measures[col] : std::nullopt;
        const std::optional<SampleStatistics> stats = ComputeSampleStatistics(CollectMeasure(mc, col));
        const std::optional<double> mean = stats ? std::optional(stats->Mean) : std::nullopt;
        const std::optional<double> stddev = stats ? std::optional(stats->StandardDeviation) : std::nullopt;
        const std::optional<double> min_val = stats ? std::optional(stats->Minimum) : std::nullopt;
        const std::optional<double> max_val = stats ? std::optional(stats->Maximum) : std::nullopt;
        table.Rows.push_back({MakeTextCell(LabelMeasureColumn(mc.Columns[col], connectivity)),
                              MakeTextCell(FormatMonteCarloStat(nominal, unit)),
                              MakeTextCell(FormatMonteCarloStat(mean, unit)),
                              MakeTextCell(FormatMonteCarloStat(stddev, unit)),
                              MakeTextCell(FormatMonteCarloStat(min_val, unit)),
                              MakeTextCell(FormatMonteCarloStat(max_val, unit))});
    }
    return table;
}

void AppendMonteCarloSummary(std::string &out, const SummaryContext &context) {
    const std::optional<MonteCarloTable> &mc = context.Results.GetMonteCarlo();
    if (!mc) {
        return;
    }
    const std::size_t drawn_runs = mc->Runs.empty() ? 0 : mc->Runs.size() - 1;
    out += "### Monte Carlo\n\n";
    out += std::format("- Drawn runs: {} of {} (+ nominal)\n", drawn_runs, mc->RequestedRuns);
    if (!mc->Parts.empty()) {
        out += std::format("- Varied parts: {}\n", JoinStrings(mc->Parts));
    }
    const MonteCarloYield &yield = context.SchematicDoc.GetSimulationSettings().Yield;
    if (yield.Enabled && !mc->Columns.empty()) {
        const YieldEstimate estimate = ComputeYield(*mc, yield.Column, yield.Min, yield.Max);
        out += std::format("- Yield: {} of {} pass ({}%)\n",
                           estimate.Passed,
                           estimate.Total,
                           Core::FormatFixed(100.0 * estimate.Fraction, PERCENT_DECIMALS));
    }
    out += '\n';
    if (mc->Columns.empty()) {
        return;
    }
    out += FormatResultTableMarkdown(BuildMonteCarloSummaryTable(*mc, context.ConnectivityMap));
    for (const std::string &warning : ListMonteCarloWarnings(*mc)) {
        out += std::format("\n- Warning: {}\n", warning);
    }
    out += '\n';
}

std::string FormatDiagnosticMarker(const DiagnosticMarker &marker, const Connectivity &connectivity) {
    std::string line = std::format("- [{}] {}", marker.IsError ? "Error" : "Warning", marker.Message);
    if (marker.Node) {
        line += std::format(" (node {})", GetVoltageLabel(connectivity, *marker.Node));
    }
    if (!marker.ComponentNames.empty()) {
        line += std::format(" (parts: {})", JoinStrings(marker.ComponentNames));
    }
    return line + '\n';
}

void AppendWarningsAndDiagnostics(std::string &out, const SummaryContext &context) {
    const std::vector<std::string> warnings = context.Results.GetWarnings(context.TargetAnalysis);
    const std::vector<DiagnosticMarker> &markers = context.Results.GetDiagnosticMarkers();
    if (warnings.empty() && markers.empty()) {
        return;
    }
    out += "## Warnings & Diagnostics\n\n";
    for (const std::string &warning : warnings) {
        out += std::format("- Warning: {}\n", warning);
    }
    for (const DiagnosticMarker &marker : markers) {
        out += FormatDiagnosticMarker(marker, context.ConnectivityMap);
    }
    out += '\n';
}

} // namespace

/**
 * @brief   Builds a concise Markdown summary of the circuit netlist, analysis settings, and simulation results for an
 *          AI assistant.
 * @param[in] schematic          Schematic whose circuit, measurements, and analysis settings are summarized.
 * @param[in] results            Result store holding the simulation results, warnings, and diagnostic markers.
 * @param[in] analysis_override  Analysis to summarize instead of the one currently selected in simulation settings.
 * @return  Formatted Markdown text without raw sample arrays.
 */
std::string BuildAiSummary(const Schematic &schematic,
                           const ResultStore &results,
                           const std::optional<Analysis> analysis_override) {
    Connectivity connectivity(schematic.GetElements(), schematic.GetWires());
    Core::Circuit circuit = BuildCircuitFromSchematic(schematic, connectivity);
    SummaryContext context{.SchematicDoc = schematic,
                           .Results = results,
                           .ConnectivityMap = std::move(connectivity),
                           .Circuit = std::move(circuit),
                           .TargetAnalysis = analysis_override.value_or(schematic.GetSimulationSettings().Selected)};

    std::string out;
    AppendHeader(out, context);
    AppendNetlist(out, context);
    AppendAnalysisSettings(out, context);
    AppendTargetAnalysisSummary(out, context);
    if (context.TargetAnalysis != Analysis::OPERATING_POINT) {
        AppendOperatingPointSection(out, context);
    }
    AppendMonteCarloSummary(out, context);
    AppendWarningsAndDiagnostics(out, context);
    return out;
}

} // namespace GUI
