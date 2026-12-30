/**
 * @file    ngspice_backend.cpp
 * @brief   Simulation backend that runs circuits through the ngspice shared library.
 * @details ngspice keeps global state, so runs are synchronous and must happen on one thread.
 */

#include "backends/ngspice/ngspice_backend.h"

#include "backends/ngspice/ngspice_library.h"
#include "backends/ngspice/ngspice_read_ac_sweep.h"
#include "backends/ngspice/ngspice_read_dc_sweep.h"
#include "backends/ngspice/ngspice_read_noise.h"
#include "backends/ngspice/ngspice_read_operating_point.h"
#include "backends/ngspice/ngspice_read_pole_zero.h"
#include "backends/ngspice/ngspice_read_s_parameters.h"
#include "backends/ngspice/ngspice_read_sensitivity.h"
#include "backends/ngspice/ngspice_read_transfer_function.h"
#include "backends/ngspice/ngspice_read_transient.h"
#include "backends/ngspice/ngspice_vectors.h"
#include "circuit/components/logic_part.h"
#include "circuit/components/mosfet.h"
#include "simulation/analysis_sources.h"
#include "simulation/live_change.h"
#include "simulation/live_pace.h"
#include "simulation/pole_zero.h"
#include "simulation/s_parameters.h"
#include "spice/spice_value.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <format>
#include <functional>
#include <ngspice/sharedspice.h>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace Core {

namespace {

/// ngspice has no element that reads a table of S-parameters, so a Touchstone block runs on Nodalys only.
constexpr const char *TOUCHSTONE_REFUSAL =
    "Touchstone blocks are simulated natively by Nodalys, since ngspice has no element for measured S-parameters; "
    "switch the simulator backend to Nodalys";

bool HasErrorLine(const std::vector<SimulatorMessage> &messages) {
    for (const SimulatorMessage &message : messages) {
        if (message.FromErrorStream && message.Text.starts_with("Error")) {
            return true;
        }
    }
    return false;
}

bool HasLogicPart(const Circuit &circuit) {
    return std::ranges::any_of(CollectParts(circuit),
                               [](const Component *part) { return IsLogicPart(part->GetType()); });
}

/**
 * @brief   The warnings for the MOSFETs whose body diode has figures the level 1 model of ngspice has no parameter for,
 *          which it runs at their defaults; a part with a library model brings its own card and gets none.
 */
std::vector<SimulatorMessage> FindBodyDiodeWarnings(const Circuit &circuit) {
    std::vector<SimulatorMessage> warnings;
    for (const Component *part : CollectParts(circuit)) {
        if (!IsMOSFET(part->GetType())) {
            continue;
        }
        const auto &mosfet = static_cast<const MOSFET &>(*part);
        if (mosfet.HasLibraryModel() || mosfet.GetFidelity() == ComponentFidelity::IDEAL) {
            continue;
        }
        const MOSFETParameters &parameters = mosfet.GetParameters();
        if (parameters.IsVdmos) {
            warnings.push_back(
                {.Text = std::format("Warning: ngspice approximates VDMOS {} as a level 1 MOSFET without RG and "
                                     "nonlinear Miller CGD; switch the simulator backend to Nodalys for native VDMOS",
                                     mosfet.GetName()),
                 .FromErrorStream = true});
        }
        const std::vector<std::string_view> names = ListBodyDiodeFiguresWithoutLevel1(parameters);
        if (names.empty()) {
            continue;
        }
        std::string list;
        for (const std::string_view name : names) {
            list += list.empty() ? std::string(name) : std::format(", {}", name);
        }
        warnings.push_back({.Text = std::format("Warning: ngspice leaves {} of the body diode of {} at the default, "
                                                "since its level 1 MOSFET has no parameter for it; switch the "
                                                "simulator backend to Nodalys to simulate the whole body diode",
                                                list,
                                                mosfet.GetName()),
                            .FromErrorStream = true});
    }
    return warnings;
}

/**
 * @brief   ngspice only warns when the analog and digital solutions keep alternating, and then leaves the results
 *          empty.
 */
bool NeverSettled(const std::vector<SimulatorMessage> &messages) {
    return std::ranges::any_of(messages, [](const SimulatorMessage &message) {
        return message.Text.contains("event-driven solution alternations");
    });
}

/**
 * @brief   What to tell the user when ngspice rejected a circuit: a latch with both inputs idle has no state to start
 *          from, so the digital loop never settles.
 */
std::string DescribeFailure(const Circuit &circuit, const std::vector<SimulatorMessage> &messages) {
    if (HasLogicPart(circuit) && NeverSettled(messages)) {
        return "The logic parts never settle; a loop such as a latch needs one input at a defined level to have "
               "an operating point, while a transient starts it from 0 V";
    }
    return "ngspice could not simulate the circuit; see its output for details";
}

/**
 * @brief   The card that sets the temperature of a stepped run, or nothing when the run keeps the default one.
 */
std::string TemperatureCard(const std::optional<double> temperature) {
    return temperature ? std::format(".temp {}\n", FormatSpiceValue(*temperature)) : std::string();
}

/**
 * @brief   The card that makes the random sources of a run repeat, or nothing when each run draws new numbers.
 */
std::string SeedCard(const unsigned int seed) {
    return seed != 0 ? std::format(".options seed={}\n", seed) : std::string();
}

std::string FormatSweepRange(const SweepRange &range) {
    return std::format("{} {} {} {}",
                       range.Source,
                       FormatSpiceValue(range.Start),
                       FormatSpiceValue(range.Stop),
                       FormatSpiceValue(range.Step));
}

/**
 * @brief   A DC sweep keeps the swept value in the simulation time, and the event-driven code of ngspice stops calling
 *          the logic inputs, after the first one, at any time past a breakpoint that only a transient raises (to 1e30)
 *          and that starts at 0 in a new process: only one gate would follow the sweep.
 * @details A transient of a circuit with no code model raises it and leaves it there.
 */
void RaiseEventBreakpoint() {
    LoadCircuit("* event breakpoint\nV1 1 0 0\nR1 1 0 1\n.tran 1n 1n\n.end");
    SendCommand("run");
    SendCommand("destroy all");
    SendCommand("remcirc");
}

/// A chunk of a transient aims at this much wall time: long enough that the commands between chunks are a small part of
/// it, short enough that a stop or a screen update waits little.
constexpr double TARGET_CHUNK_SECONDS = 0.03;
/// The first chunk is this share of the stop time, to learn how fast the circuit goes.
constexpr double FIRST_CHUNK_SHARE = 0.01;
/// A run has ended when its last point is this close to the stop time, which ngspice lands on exactly.
constexpr double COMPLETE_SHARE = 1.0 - 1e-9;

/**
 * @brief   How much simulated time the first chunk covers: a fixed stretch of the clock for a live run, the length the
 *          monitor asks for, or else a small share of the stop time.
 */
double GetFirstChunkDuration(const TransientSettings &settings, const RunMonitor &monitor) {
    if (monitor.LivePace > 0.0) {
        return GetLiveChunkDuration(monitor.LivePace, monitor.Control);
    }
    if (monitor.FixedChunkSeconds > 0.0) {
        return monitor.FixedChunkSeconds;
    }
    return settings.StopTime * FIRST_CHUNK_SHARE;
}

/**
 * @brief   How much simulated time the next chunk of a run that does not keep pace covers: twice the last one when it
 *          was quick, half when it was slow, so the chunks settle around the target wall time as the circuit gets
 *          easier or harder. A length the monitor fixed stays as it is.
 */
double GetNextChunkDuration(const RunMonitor &monitor,
                            const double duration,
                            const double wall_seconds,
                            const double smallest) {
    if (monitor.FixedChunkSeconds > 0.0) {
        return duration;
    }
    if (wall_seconds < TARGET_CHUNK_SECONDS / 2.0) {
        return duration * 2.0;
    }
    if (wall_seconds > TARGET_CHUNK_SECONDS * 2.0) {
        return std::max(duration / 2.0, smallest);
    }
    return duration;
}

/**
 * @brief   The lines ngspice prints each time a chunk ends or resumes say nothing about the circuit, and the ones on
 *          the error stream would pass for warnings, so a chunked run keeps only the first line that announces the
 *          analysis.
 */
void RemoveChunkMessages(std::vector<SimulatorMessage> &messages) {
    bool has_analysis_line = false;
    std::erase_if(messages, [&has_analysis_line](const SimulatorMessage &message) {
        if (message.Text.contains("condition met: stop  when")
            || message.Text.starts_with("doAnalyses: pause requested") || message.Text == "run simulation interrupted"
            || message.Text == "simulation interrupted") {
            return true;
        }
        return message.Text.starts_with("Doing analysis at TEMP") && std::exchange(has_analysis_line, true);
    });
}

/**
 * @brief   Runs the loaded one-piece analysis, which is all most of them need.
 */
std::optional<std::string> RunToTheEnd(const std::vector<SimulatorMessage> & /*messages*/) {
    SendCommand("run");
    return std::nullopt;
}

/**
 * @brief   The name ngspice gives the figure a live change sets, for alter.
 */
std::string_view GetAlterParameter(const LiveQuantity quantity) {
    switch (quantity) {
    case LiveQuantity::RESISTANCE:
        return "resistance";
    case LiveQuantity::DC_VOLTAGE:
        return "dc";
    default:
        return "";
    }
}

bool IsCancelled(const RunControl *control) {
    return control != nullptr && control->IsCancelled();
}

/**
 * @brief   Applies the changes the caller sent since the last chunk, which take effect from the next resume.
 */
void ApplyLiveChanges(RunControl &control) {
    for (const LiveChange &change : control.TakeChanges()) {
        SendCommand(std::format("alter {} {} = {}",
                                change.Element,
                                GetAlterParameter(change.Quantity),
                                FormatSpiceValue(change.Value)));
    }
}

/**
 * @brief   Sets where the next chunk stops, short of the stop time, and runs ngspice up to it.
 * @details Stop conditions pile up, so the old one is deleted first, or every resume would advance one step.
 */
void RunChunk(const double stop_at, const double stop_time, const bool is_started) {
    if (is_started) {
        SendCommand("delete all");
    }
    if (stop_at < stop_time) {
        SendCommand(std::format("stop when time > {}", FormatSpiceValue(stop_at)));
    }
    SendCommand(is_started ? "resume" : "run");
}

/**
 * @brief   Hands over the points made since the last chunk, if the monitor wants them, and reports how far the run is.
 */
bool PublishChunk(const Circuit &circuit, const RunMonitor &monitor, const double progress, std::size_t &sent) {
    if (monitor.Control != nullptr) {
        monitor.Control->SetProgress(progress);
    }
    if (!monitor.OnChunk) {
        return true;
    }
    std::expected<Transient, std::string> chunk = ReadTransientPoints(circuit, sent);
    if (!chunk) {
        return false;
    }
    sent += chunk->Times.size();
    monitor.OnChunk(std::move(*chunk));
    return true;
}

/**
 * @brief   Runs the loaded transient in stretches of simulated time: ngspice stops when the time passes a limit, the
 *          chunk is read, and the next limit is set to resume.
 * @details A stop request ends the loop between chunks, and what ngspice has made stays in its plot. A live run covers
 *          a fixed stretch of the clock per chunk at its pace and waits when it gets ahead, holds between chunks while
 *          paused, and alters the circuit with the changes sent before each chunk.
 */
std::optional<std::string> RunInChunks(const Circuit &circuit,
                                       const TransientSettings &settings,
                                       const RunMonitor &monitor,
                                       const std::vector<SimulatorMessage> &messages) {
    const bool is_live = monitor.LivePace > 0.0;
    const double pace = monitor.LivePace;
    double duration = GetFirstChunkDuration(settings, monitor);
    double reached = 0.0;
    std::size_t sent = 0;
    bool is_started = false;
    LivePacer pacer;
    while (true) {
        if (is_live) {
            if (monitor.Control != nullptr) {
                ApplyLiveChanges(*monitor.Control);
            }
            duration = GetLiveChunkDuration(pace, monitor.Control);
        }
        const auto begin = std::chrono::steady_clock::now();
        RunChunk(reached + duration, settings.StopTime, is_started);
        const std::chrono::duration<double> wall = std::chrono::steady_clock::now() - begin;
        is_started = true;

        // A failure leaves a plot behind, which the caller turns into the error
        const std::optional<double> now = ReadTransientTime();
        if (!now || HasErrorLine(messages) || NeverSettled(messages)) {
            return std::nullopt;
        }
        if (*now <= reached) {
            return "ngspice stopped advancing the transient; see its output for details";
        }
        reached = *now;
        const bool is_complete = reached >= settings.StopTime * COMPLETE_SHARE;
        if (!PublishChunk(circuit, monitor, is_complete ? 1.0 : reached / settings.StopTime, sent)) {
            return "ngspice returned no points for the transient";
        }
        if (is_complete || IsCancelled(monitor.Control)) {
            return std::nullopt;
        }
        if (!is_live) {
            duration = GetNextChunkDuration(monitor, duration, wall.count(), settings.TimeStep);
        } else if (!KeepLivePace(pacer, reached, pace, monitor.Control)) {
            return std::nullopt;
        }
    }
}

/**
 * @struct  SweepChunkPlan
 * @brief   The stop checkpoints a chunked AC or DC sweep runs through, and the scale it measures progress on.
 */
struct SweepChunkPlan {
    std::string ScaleVector;         ///< ngspice scale vector: "frequency", "v-sweep" or "i-sweep".
    std::vector<double> Thresholds;  ///< Stop values in run order; the stretch after the last one runs to the end.
    double FinalValue = 0.0;         ///< Scale value the sweep ends at.
    bool IsAscending = true;         ///< Direction of the sweep, which picks the stop comparison.
    std::size_t EstimatedPoints = 0; ///< Points the whole sweep makes, the denominator of progress.
};

/// Most stretches a chunked sweep is split into, so a long sweep still publishes at a readable pace.
constexpr std::size_t MAX_SWEEP_STRETCHES = 8;
/// Points per stretch below which a sweep runs in one piece, too short to stream.
constexpr std::size_t SWEEP_STRETCH_POINTS = 16;

/**
 * @brief   Tells whether a scale value reached the end of the sweep, within the share the transient also uses.
 */
bool ReachedSweepEnd(const double value, const double final_value, const bool is_ascending) {
    const double margin = std::abs(final_value) * (1.0 - COMPLETE_SHARE);
    return is_ascending ? value >= final_value - margin : value <= final_value + margin;
}

/**
 * @brief   The stretches of an AC sweep: geometric checkpoints over the decade range, which ngspice sweeps
 * logarithmically.
 */
SweepChunkPlan MakeAcChunkPlan(const ACSweepSettings &settings) {
    const double ratio = settings.StopFrequency / settings.StartFrequency;
    const auto points =
        static_cast<std::size_t>(std::max(1.0, std::round(settings.PointsPerDecade * std::log10(ratio) + 1.0)));
    const std::size_t stretches = std::clamp<std::size_t>(points / SWEEP_STRETCH_POINTS, 1, MAX_SWEEP_STRETCHES);
    SweepChunkPlan plan{.ScaleVector = "frequency",
                        .FinalValue = settings.StopFrequency,
                        .IsAscending = true,
                        .EstimatedPoints = points};
    for (std::size_t stretch = 1; stretch < stretches; ++stretch) {
        plan.Thresholds.push_back(settings.StartFrequency
                                  * std::pow(ratio, static_cast<double>(stretch) / static_cast<double>(stretches)));
    }
    return plan;
}

/**
 * @brief   The stretches of a one-dimensional DC sweep: linear checkpoints over the swept range.
 */
SweepChunkPlan MakeDcChunkPlan(const SweepRange &range, const bool is_current_source) {
    const double span = range.Stop - range.Start;
    const std::size_t points =
        range.Step > 0.0 ? static_cast<std::size_t>(std::floor(std::abs(span) / range.Step + 0.5)) + 1 : 1;
    const std::size_t stretches = std::clamp<std::size_t>(points / SWEEP_STRETCH_POINTS, 1, MAX_SWEEP_STRETCHES);
    SweepChunkPlan plan{.ScaleVector = is_current_source ? "i-sweep" : "v-sweep",
                        .FinalValue = range.Stop,
                        .IsAscending = span >= 0.0,
                        .EstimatedPoints = points};
    for (std::size_t stretch = 1; stretch < stretches; ++stretch) {
        plan.Thresholds.push_back(range.Start + span * static_cast<double>(stretch) / static_cast<double>(stretches));
    }
    return plan;
}

/**
 * @brief   Runs a loaded AC or DC sweep in stretches between stop checkpoints, publishing what it has made.
 * @details Like the transient's RunInChunks: each stretch stops when the scale passes a checkpoint, the partial result
 *          is read and handed over, and the next checkpoint is armed after "delete all" so the old one does not fire
 *          again at once. The last stretch runs without a stop. A stop request ends the loop between stretches and
 *          what ngspice has made stays in its plot, which the publisher marks incomplete.
 * @param[in] plan      Checkpoints and the scale to measure progress on.
 * @param[in] monitor   Stop request and progress handle.
 * @param[in] messages  ngspice output so far, checked for errors after each stretch.
 * @param[in] publish   Receives whether the sweep reached its end and how many points it has; reads the partial result
 *                      and hands it over, or returns why the plot cannot be read.
 * @return  Why the run failed on its own account, or nothing; a stop is not a failure.
 */
std::optional<std::string>
RunSweepInChunks(const SweepChunkPlan &plan,
                 const RunMonitor &monitor,
                 const std::vector<SimulatorMessage> &messages,
                 const std::function<std::optional<std::string>(bool, std::size_t)> &publish) {
    bool is_started = false;
    for (std::size_t stretch = 0; stretch <= plan.Thresholds.size(); ++stretch) {
        if (is_started) {
            SendCommand("delete all");
        }
        if (stretch < plan.Thresholds.size()) {
            SendCommand(std::format("stop when {} {} {}",
                                    plan.ScaleVector,
                                    plan.IsAscending ? ">" : "<",
                                    FormatSpiceValue(plan.Thresholds[stretch])));
        }
        SendCommand(is_started ? "resume" : "run");
        is_started = true;
        const std::optional<std::vector<double>> scale = ReadRealVector(plan.ScaleVector);
        if (!scale || HasErrorLine(messages) || NeverSettled(messages)) {
            return std::nullopt;
        }
        if (scale->empty()) {
            return "ngspice returned no points for the sweep";
        }
        // The last stretch runs without a stop, so it ends where ngspice ends, which accumulated step arithmetic
        // may put a hair short of the configured end; an earlier stretch can also reach the end of a short sweep.
        const bool is_complete =
            stretch == plan.Thresholds.size() || ReachedSweepEnd(scale->back(), plan.FinalValue, plan.IsAscending);
        if (const std::optional<std::string> error = publish(is_complete, scale->size())) {
            return error;
        }
        if (is_complete || IsCancelled(monitor.Control)) {
            return std::nullopt;
        }
    }
    return std::nullopt;
}

/**
 * @brief   Runs one analysis on a clean library.
 * @details Return codes stay 0 even when the netlist is rejected, so success is told by the plot the run created, whose
 *          name starts with the analysis (op1, tran1, ac1). execute runs the loaded analysis and returns why it failed,
 *          if it did on its own account. add_current_probes is false for an analysis whose solver the extra 0 V sources
 *          disturb.
 */
template <typename Data, typename Reader, typename Execute = decltype(&RunToTheEnd)>
SimulationRun<Data> Simulate(const Circuit &circuit,
                             const std::string_view analysis,
                             const std::string_view plot_prefix,
                             Reader read_result,
                             Execute execute = &RunToTheEnd,
                             const bool add_current_probes = true) {
    SimulationRun<Data> run;
    if (!EnsureInitialized()) {
        run.Result = std::unexpected("ngspice stopped after a fatal error; restart imcsim to simulate again");
        return run;
    }

    // Said before the run, so the warning comes first and stays even when ngspice rejects the circuit
    run.Messages = FindBodyDiodeWarnings(circuit);
    SetMessageTarget(&run.Messages);
    // savecurrents makes ngspice keep the current through every component, not only through voltage sources;
    // diodes get probes instead, since ngspice saves no usable diode current in .ac
    LoadCircuit(circuit.ToSpiceNetlist(std::format(".options savecurrents\n{}", analysis), add_current_probes));
    const std::optional<std::string> failure = execute(run.Messages);
    const char *plot = ngSpice_CurPlot();
    if (failure) {
        run.Result = std::unexpected(*failure);
    } else if (plot == nullptr || !std::string_view(plot).starts_with(plot_prefix) || HasErrorLine(run.Messages)
               || NeverSettled(run.Messages)) {
        run.Result = std::unexpected(DescribeFailure(circuit, run.Messages));
    } else {
        run.Result = read_result();
    }
    // Drop the results and the circuit, so every run starts from a clean library
    SendCommand("destroy all");
    SendCommand("remcirc");
    SetMessageTarget(nullptr);
    return run;
}

} // namespace

/**
 * @brief   Names the backend in the messages that say what it cannot run.
 * @return  "ngspice".
 */
std::string_view NgspiceBackend::GetName() const {
    return "ngspice";
}

/**
 * @brief   Tells what ngspice can run.
 * @return  Every analysis, and the logic parts only when ngspice has loaded the digital code models (digital.cm).
 * @note    The first call starts ngspice, since the digital models are known only then; it may come from any thread,
 *          and the others wait for it.
 */
const BackendCapabilities &NgspiceBackend::GetCapabilities() const {
    std::call_once(m_CapabilitiesReady, [this] {
        m_Capabilities = {
            .Analyses = {AnalysisKind::OPERATING_POINT,
                         AnalysisKind::TRANSIENT,
                         AnalysisKind::AC_SWEEP,
                         AnalysisKind::DC_SWEEP,
                         AnalysisKind::NOISE,
                         AnalysisKind::TRANSFER_FUNCTION,
                         AnalysisKind::SENSITIVITY,
                         AnalysisKind::POLE_ZERO,
                         AnalysisKind::S_PARAMETERS},
            .UnsupportedParts = {{ComponentType::TRANSMISSION_LINE,
                                  "Transmission lines are simulated natively by Nodalys; switch the simulator backend "
                                  "to Nodalys"},
                                 {ComponentType::DIAC,
                                  "DIACs are simulated natively by Nodalys; switch the simulator backend to Nodalys"},
                                 {ComponentType::TRIAC,
                                  "TRIACs are simulated natively by Nodalys; switch the simulator backend to Nodalys"},
                                 {ComponentType::GTO,
                                  "GTOs are simulated natively by Nodalys; switch the simulator backend to Nodalys"},
                                 {ComponentType::IGBT,
                                  "IGBTs are simulated natively by Nodalys; switch the simulator backend to Nodalys"},
                                 {ComponentType::TRIODE,
                                  "Vacuum tube triodes are simulated natively by Nodalys; switch the simulator backend "
                                  "to Nodalys"},
                                 {ComponentType::PENTODE,
                                  "Vacuum tube pentodes are simulated natively by Nodalys; switch the simulator "
                                  "backend to Nodalys"},
                                 {ComponentType::BBD,
                                  "Bucket-brigade delay lines are simulated natively by Nodalys; switch the simulator "
                                  "backend to Nodalys"},
                                 {ComponentType::BBD_CLOCK_DRIVER,
                                  "BBD clock drivers are simulated natively by Nodalys; switch the simulator backend "
                                  "to Nodalys"},
                                 {ComponentType::COMPANDER,
                                  "Companders are simulated natively by Nodalys; switch the simulator backend to "
                                  "Nodalys"},
                                 {ComponentType::OTA,
                                  "Operational transconductance amplifiers are simulated natively by Nodalys; switch "
                                  "the simulator backend to Nodalys"},
                                 {ComponentType::COMPARATOR,
                                  "Analog voltage comparators are simulated natively by Nodalys; switch the simulator "
                                  "backend to Nodalys"},
                                 {ComponentType::LINEAR_REGULATOR,
                                  "Linear voltage regulators are simulated natively by Nodalys; switch the simulator "
                                  "backend to Nodalys"},
                                 {ComponentType::CHARGE_PUMP,
                                  "Charge pumps are simulated natively by Nodalys; switch the simulator backend to "
                                  "Nodalys"},
                                 {ComponentType::DUAL_RAIL_CHARGE_PUMP,
                                  "Dual-rail charge pumps are simulated natively by Nodalys; switch the simulator "
                                  "backend to Nodalys"},
                                 {ComponentType::TRI_STATE_BUFFER,
                                  "Tri-state buffers are simulated natively by Nodalys; switch the simulator backend "
                                  "to Nodalys"},
                                 {ComponentType::TOUCHSTONE_ONE_PORT, TOUCHSTONE_REFUSAL},
                                 {ComponentType::TOUCHSTONE_TWO_PORT, TOUCHSTONE_REFUSAL},
                                 {ComponentType::LAPLACE_BLOCK,
                                  "Laplace H(s) transfer-function blocks are simulated natively by Nodalys; switch "
                                  "the simulator backend to Nodalys"},
                                 {ComponentType::Z_DOMAIN_BLOCK,
                                  "Z-domain H(z) transfer-function blocks are simulated natively by Nodalys; switch "
                                  "the simulator backend to Nodalys"},
                                 {ComponentType::RF_BLOCK,
                                  "RF IC blocks are simulated natively by Nodalys; switch the simulator backend to "
                                  "Nodalys"}},
            .UnsupportedPartsByAnalysis = {},
            .UnsupportedWithNodesets = {{AnalysisKind::TRANSFER_FUNCTION,
                                         "ngspice crashes in a transfer function when the circuit has a nodeset, and "
                                         "Nodalys runs it"}},
            .TemperatureUnsupported = std::nullopt,
            .SParameters = {.MinPorts = 2,
                            .MinPortsReason = "ngspice needs at least two S-parameter ports, and Nodalys takes one",
                            .MinLinearPoints = 3,
                            .MinLinearPointsReason = "ngspice gives only the first point for a linear "
                                                     "sweep of two points, and Nodalys gives both"}};
        // The digital models allocate nodes while ngspice sets up the sensitivity analysis, which it cannot recover
        // from, and they leave the pole-zero solver nothing to follow; the parts are told apart by type, from the
        // first to the last of the enumeration
        for (int index = 0; index <= static_cast<int>(LAST_COMPONENT_TYPE); ++index) {
            const auto type = static_cast<ComponentType>(index);
            if (IsLogicPart(type)) {
                m_Capabilities.UnsupportedPartsByAnalysis[AnalysisKind::SENSITIVITY][type] =
                    "ngspice cannot run a sensitivity analysis on logic gates and flip-flops";
                m_Capabilities.UnsupportedPartsByAnalysis[AnalysisKind::POLE_ZERO][type] =
                    "ngspice finds no poles or zeros through digital parts";
                m_Capabilities.UnsupportedPartsByAnalysis[AnalysisKind::S_PARAMETERS][type] =
                    "S-parameters are small-signal, and the digital parts of ngspice have no small-signal model: "
                    "they would hold their nodes at fixed levels";
            }
        }
        if (!AreDigitalModelsAvailable()) {
            // The parts are told apart by type, from the first to the last of the enumeration
            for (int index = 0; index <= static_cast<int>(LAST_COMPONENT_TYPE); ++index) {
                const auto type = static_cast<ComponentType>(index);
                if (IsLogicPart(type)) {
                    m_Capabilities.UnsupportedParts[type] =
                        "This ngspice has no digital models (digital.cm), which the logic gates and flip-flops need";
                }
            }
        }
    });
    return m_Capabilities;
}

/**
 * @brief   Computes the DC operating point of a circuit with ngspice.
 * @param[in] circuit              Circuit to simulate, already checked.
 * @param[in] temperature_celsius  Temperature of the run in degrees Celsius, or none for the default one.
 * @param[in] allow_warm_restart   Ignored: ngspice keeps no model between runs.
 * @return  The node voltages or an error, plus every line ngspice printed. Warnings such as "singular matrix"
 *          can come with a successful result whose values are meaningless.
 */
OperatingPointRun
NgspiceBackend::RunOperatingPoint(const Circuit &circuit, const std::optional<double> &temperature_celsius, bool) {
    return Simulate<OperatingPoint>(circuit,
                                    std::format("{}.op", TemperatureCard(temperature_celsius)),
                                    "op",
                                    [&circuit] { return ReadOperatingPoint(circuit); });
}

/**
 * @brief   Simulates how the node voltages of a circuit change over time.
 * @param[in] circuit              Circuit to simulate, already checked.
 * @param[in] settings             Stop time and time step, already checked.
 * @param[in] temperature_celsius  Temperature of the run in degrees Celsius, or none for the default one.
 * @param[in] monitor              Where to look for a stop request and report progress, and who receives the points
 *                                 as they are made; with neither, the run goes from start to end in one piece.
 * @param[in] allow_warm_restart   Ignored: ngspice keeps no model between runs.
 * @return  The voltages at every time point or an error, plus every line ngspice printed. A run that was stopped
 *          returns the points made until then, with IsComplete false.
 * @note    A circuit with an initial condition runs with uic, so it starts from those values instead of the operating
 *          point, with a warning in the result; the same holds for logic parts that never settle into an operating
 *          point, such as a latch with both inputs idle, which start from 0 V.
 */
TransientRun NgspiceBackend::RunTransient(const Circuit &circuit,
                                          const TransientSettings &settings,
                                          const std::optional<double> &temperature_celsius,
                                          const RunMonitor &monitor,
                                          bool) {
    // An initial condition needs uic, which skips the operating point and starts the capacitors and inductors from
    // the IC= values written in the netlist
    const bool has_initial_conditions = circuit.HasInitialConditions();
    std::string analysis = std::format("{}{}.tran {} {}",
                                       TemperatureCard(temperature_celsius),
                                       SeedCard(settings.Seed),
                                       FormatSpiceValue(settings.TimeStep),
                                       FormatSpiceValue(settings.StopTime));
    if (has_initial_conditions) {
        analysis += " uic";
    }
    const auto read_result = [&circuit, &settings] {
        std::expected<Transient, std::string> result = ReadTransient(circuit);
        if (result) {
            result->IsComplete = !result->Times.empty() && result->Times.back() >= settings.StopTime * COMPLETE_SHARE;
        }
        return result;
    };
    const bool is_monitored = monitor.Control != nullptr || static_cast<bool>(monitor.OnChunk);
    const auto execute = [&](const std::vector<SimulatorMessage> &messages) {
        return is_monitored ? RunInChunks(circuit, settings, monitor, messages) : RunToTheEnd(messages);
    };
    TransientRun run = Simulate<Transient>(circuit, analysis, "tran", read_result, execute);
    if (is_monitored) {
        RemoveChunkMessages(run.Messages);
    }
    if (run.Result && has_initial_conditions) {
        run.Result->Warnings.emplace_back(
            "The transient starts from the initial conditions (uic): the parts that have one start from it and the "
            "other capacitors and inductors from zero, since the operating point is not computed first");
    }
    if (run.Result || !HasLogicPart(circuit) || !NeverSettled(run.Messages)) {
        return run;
    }
    // The run already used uic, so rerunning it cannot give the logic loop a state to start from
    if (has_initial_conditions) {
        return run;
    }
    // A logic loop with no state to start from, such as a latch with both inputs idle, has no operating point, so
    // the run starts from 0 V (uic), as a circuit does at power-up, and the loop settles into one state on its way
    TransientRun from_zero = Simulate<Transient>(circuit, analysis + " uic", "tran", read_result, execute);
    if (is_monitored) {
        RemoveChunkMessages(from_zero.Messages);
    }
    if (from_zero.Result) {
        from_zero.Result->Warnings.emplace_back(
            "The logic parts had no state to start from, so the transient starts with every node at 0 V instead of "
            "the operating point, and loops such as latches pick their state as they would at power-up");
    }
    from_zero.Messages.insert(from_zero.Messages.begin(), run.Messages.begin(), run.Messages.end());
    return from_zero;
}

/**
 * @brief   Sweeps the small-signal response of a circuit across frequency.
 * @param[in] circuit              Circuit to simulate, already checked.
 * @param[in] settings             Frequency range and points per decade, already checked.
 * @param[in] temperature_celsius  Temperature of the run in degrees Celsius, or none for the default one.
 * @param[in] monitor              Stop request, progress and the sweep made so far; with one, the sweep runs in
 *                                 stretches between frequency checkpoints and a stop keeps the points made.
 * @param[in] allow_warm_restart  Ignored: ngspice keeps no model between runs.
 * @return  The magnitude and phase of every node at every frequency or an error, plus every line ngspice printed. A
 *          stopped run returns the points made until then, with IsComplete false.
 */
ACSweepRun NgspiceBackend::RunACSweep(const Circuit &circuit,
                                      const ACSweepSettings &settings,
                                      const std::optional<double> &temperature_celsius,
                                      const RunMonitor &monitor,
                                      bool) {
    const std::string analysis = std::format("{}.ac dec {} {} {}",
                                             TemperatureCard(temperature_celsius),
                                             settings.PointsPerDecade,
                                             FormatSpiceValue(settings.StartFrequency),
                                             FormatSpiceValue(settings.StopFrequency));
    // The chunked execute publishes whether the sweep reached its end; a synchronous run always does
    bool is_complete = true;
    const auto read_result = [&circuit, &is_complete] {
        std::expected<ACSweep, std::string> result = ReadACSweep(circuit);
        if (result) {
            result->IsComplete = is_complete;
        }
        return result;
    };
    if (monitor.Control == nullptr && !monitor.OnAcChunk) {
        return Simulate<ACSweep>(circuit, analysis, "ac", read_result);
    }
    const SweepChunkPlan plan = MakeAcChunkPlan(settings);
    const auto execute = [&](const std::vector<SimulatorMessage> &messages) {
        return RunSweepInChunks(
            plan,
            monitor,
            messages,
            [&](const bool complete, const std::size_t points) -> std::optional<std::string> {
                is_complete = complete;
                if (monitor.Control != nullptr) {
                    monitor.Control->SetProgress(
                        std::min(1.0, static_cast<double>(points) / static_cast<double>(plan.EstimatedPoints)));
                }
                if (!monitor.OnAcChunk) {
                    return std::nullopt;
                }
                std::expected<ACSweep, std::string> partial = ReadACSweep(circuit);
                if (!partial) {
                    return partial.error();
                }
                partial->IsComplete = complete;
                monitor.OnAcChunk(std::move(*partial));
                return std::nullopt;
            });
    };
    ACSweepRun run = Simulate<ACSweep>(circuit, analysis, "ac", read_result, execute);
    RemoveChunkMessages(run.Messages);
    return run;
}

/**
 * @brief   Sweeps a source through a range of DC values and finds the operating point at each one.
 * @param[in] circuit              Circuit to simulate, already checked.
 * @param[in] settings             Swept source and range, and optionally a second source stepped once per curve.
 * @param[in] temperature_celsius  Temperature of the run in degrees Celsius, or none for the default one.
 * @param[in] monitor              Stop request, progress and the sweep made so far; with one, a single-source sweep
 *                                 runs in stretches between checkpoints and a stop keeps the curve made until then.
 *                                 A sweep with a stepped source runs in one piece: ngspice makes the whole family in
 *                                 one run, and its partial curves cannot be told apart mid-run.
 * @param[in] allow_warm_restart  Ignored: ngspice keeps no model between runs.
 * @return  The node voltages and currents along the sweep, one curve per stepped value, or an error, plus every line
 *          ngspice printed. A stopped run returns what it made, with IsComplete false and the last curve partial.
 * @note    AC and pulse sources are swept through their DC value.
 */
DCSweepRun NgspiceBackend::RunDCSweep(const Circuit &circuit,
                                      const DCSweepSettings &settings,
                                      const std::optional<double> &temperature_celsius,
                                      const RunMonitor &monitor,
                                      bool) {
    std::string analysis =
        std::format("{}.dc {}", TemperatureCard(temperature_celsius), FormatSweepRange(settings.Swept));
    if (settings.Stepped) {
        analysis += std::format(" {}", FormatSweepRange(*settings.Stepped));
    }
    if (HasLogicPart(circuit) && EnsureInitialized()) {
        RaiseEventBreakpoint();
    }
    // The chunked execute publishes whether the sweep reached its end; a synchronous run always does. The last
    // point ngspice makes can sit a hair short of the configured end, so the value alone cannot tell completion.
    bool is_complete = true;
    const auto read_result = [&circuit, &settings, &is_complete] {
        std::expected<DCSweep, std::string> result = ReadDCSweep(circuit, settings);
        if (result) {
            result->IsComplete = is_complete;
        }
        return result;
    };
    const bool is_chunkable = !settings.Stepped && (monitor.Control != nullptr || monitor.OnDcChunk);
    if (!is_chunkable) {
        return Simulate<DCSweep>(circuit, analysis, "dc", read_result);
    }
    const Component &swept = *FindSweepableSource(circuit, settings.Swept.Source);
    const SweepChunkPlan plan = MakeDcChunkPlan(settings.Swept, swept.GetType() == ComponentType::CURRENT_SOURCE);
    const auto execute = [&](const std::vector<SimulatorMessage> &messages) {
        return RunSweepInChunks(
            plan,
            monitor,
            messages,
            [&](const bool complete, const std::size_t points) -> std::optional<std::string> {
                is_complete = complete;
                if (monitor.Control != nullptr) {
                    monitor.Control->SetProgress(
                        std::min(1.0, static_cast<double>(points) / static_cast<double>(plan.EstimatedPoints)));
                }
                if (!monitor.OnDcChunk) {
                    return std::nullopt;
                }
                std::expected<DCSweep, std::string> partial = ReadDCSweep(circuit, settings);
                if (!partial) {
                    return partial.error();
                }
                partial->IsComplete = complete;
                monitor.OnDcChunk(std::move(*partial));
                return std::nullopt;
            });
    };
    DCSweepRun run = Simulate<DCSweep>(circuit, analysis, "dc", read_result, execute);
    RemoveChunkMessages(run.Messages);
    return run;
}

/**
 * @brief   Computes the noise of a circuit at a node across frequency, and refers it to an input source.
 * @param[in] circuit   Circuit to simulate, already checked.
 * @param[in] settings  Output node, input source and frequency range, already checked.
 * @return  The output and input-referred noise densities, their totals and the share of every part, or an error,
 *          plus every line ngspice printed.
 */
NoiseRun NgspiceBackend::RunNoise(const Circuit &circuit, const NoiseSettings &settings) {
    // The last 1 asks for the share of every device in the results
    const std::string analysis = std::format(".noise v({}) {} dec {} {} {} 1",
                                             settings.OutputNode,
                                             settings.InputSource,
                                             settings.PointsPerDecade,
                                             FormatSpiceValue(settings.StartFrequency),
                                             FormatSpiceValue(settings.StopFrequency));
    return Simulate<Noise>(circuit, analysis, "noise", [&circuit, &settings] { return ReadNoise(circuit, settings); });
}

/**
 * @brief   Finds the small-signal DC transfer function from an input source to an output, with both impedances.
 * @param[in] circuit   Circuit to simulate, already checked.
 * @param[in] settings  Output node and input source, already checked.
 * @return  The DC gain, the input impedance and the output impedance, or an error, plus every line ngspice printed.
 */
TransferFunctionRun NgspiceBackend::RunTransferFunction(const Circuit &circuit,
                                                        const TransferFunctionSettings &settings) {
    const std::string analysis = std::format(".tf v({}) {}", settings.OutputNode, settings.InputSource);
    return Simulate<TransferFunction>(circuit, analysis, "tf", [&circuit, &settings] {
        return ReadTransferFunction(circuit, settings);
    });
}

/**
 * @brief   Finds the poles and zeros of the transfer function from an input source to the voltage of a node.
 * @param[in] circuit   Circuit to simulate, already checked.
 * @param[in] settings  Output node and input source, already checked.
 * @return  The poles and zeros, or an error, plus every line ngspice printed.
 * @details The input port is the terminals of the source, with a voltage input for a voltage source and a current input
 *          for a current source, as the solver treats the port like that. The source is given an AC magnitude of 1,
 *          which the solver needs to accept it. The run leaves out the current probes: their 0 V sources change the
 *          equations enough that the solver loses the poles of the fast parts.
 */
PoleZeroRun NgspiceBackend::RunPoleZero(const Circuit &circuit, const PoleZeroSettings &settings) {
    const std::optional<PoleZeroInput> input = FindPoleZeroInput(circuit, settings.InputSource);
    if (!input) {
        return {std::unexpected(std::format("The input source {} is not in the circuit", settings.InputSource)), {}};
    }
    const std::string analysis = std::format(".pz {} {} {} 0 {} pz",
                                             input->PositiveNode,
                                             input->NegativeNode,
                                             settings.OutputNode,
                                             input->IsCurrent ? "cur" : "vol");
    // ngspice calls a voltage input shorted, and finds nothing, unless the source has an AC magnitude, which a DC
    // source or a pulse has not; the analysis does not depend on its value
    const auto run_with_ac_input = [&settings](const std::vector<SimulatorMessage> & /*messages*/) {
        SendCommand(std::format("alter {} acmag=1", settings.InputSource));
        SendCommand("run");
        return std::optional<std::string>();
    };
    PoleZeroRun run = Simulate<PoleZero>(
        circuit,
        analysis,
        "pz",
        [&circuit, &settings] { return ReadPoleZero(circuit, settings); },
        run_with_ac_input,
        false);
    if (!run.Result) {
        if (const std::optional<std::string> explanation = DescribePoleZeroFailure(run.Messages)) {
            run.Result = std::unexpected(*explanation);
        }
    } else if (const std::optional<std::string> warning = FindPoleZeroWarning(run.Messages)) {
        run.Result->Warnings.push_back(*warning);
    }
    return run;
}

/**
 * @brief   Measures the scattering matrix of the ports of a circuit across frequency.
 * @param[in] circuit   Circuit to simulate, already checked: at least two ports, numbered 1 to N.
 * @param[in] settings  Frequency range and points, already checked.
 * @return  The matrix at every frequency or an error, plus every line ngspice printed.
 * @details Each port becomes a 0 V source from its node to ground that carries the port number and reference
 *          impedance. They are written for this run only, since their reference impedance in series would load the
 *          circuit in every other analysis. The run leaves out the current probes, which an S-parameter run does not
 *          read.
 */
SParametersRun NgspiceBackend::RunSParameters(const Circuit &circuit, const SParameterSettings &settings) {
    const std::string analysis =
        std::format("{}{}", FormatPortSources(circuit.GetPorts()), FormatSParameterAnalysis(settings));
    SParametersRun run = Simulate<SParameters>(
        circuit,
        analysis,
        "sp",
        [&circuit] { return ReadSParameters(circuit); },
        &RunToTheEnd,
        false);
    if (!run.Result) {
        if (const std::optional<std::string> explanation = DescribeSParameterFailure(run.Messages)) {
            run.Result = std::unexpected(*explanation);
        }
    }
    return run;
}

/**
 * @brief   Finds how much the DC voltage of a node changes with the value of each part of the circuit.
 * @param[in] circuit   Circuit to simulate, already checked.
 * @param[in] settings  Output node, already checked.
 * @return  The sensitivity of every part with a value, or an error, plus every line ngspice printed.
 */
SensitivityRun NgspiceBackend::RunSensitivity(const Circuit &circuit, const SensitivitySettings &settings) {
    const std::string analysis = std::format(".sens v({})", settings.OutputNode);
    SensitivityRun run = Simulate<Sensitivity>(circuit, analysis, "sens", [&circuit, &settings] {
        return ReadSensitivity(circuit, settings);
    });
    // ngspice always notes, on its error stream, that a source with a waveform is taken at its DC value; that is what
    // this analysis does, so the note is no warning, but it stays in the output
    for (SimulatorMessage &message : run.Messages) {
        if (message.Text.starts_with("Note:") && message.Text.contains("dc value used for op")) {
            message.FromErrorStream = false;
        }
    }
    return run;
}

/**
 * @brief   Makes ngspice the backend in use until SetBackend() sets another one.
 * @note    The program and the tests call it once at startup, before anything asks for the backend.
 */
void UseNgspiceByDefault() {
    SetDefaultBackendFactory([]() -> std::unique_ptr<SimulationBackend> { return std::make_unique<NgspiceBackend>(); });
}

} // namespace Core
