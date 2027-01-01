/**
 * @file    live_session.cpp
 * @brief   A simulation session that keeps the compiled model and the previous solution in memory, so value-only
 *          re-runs warm-start instead of recompiling.
 */

#include "nodalys/live_session.h"

#include "analyses/analyses.h"
#include "analyses/common/analysis_preamble.h"
#include "analyses/common/solution_readout.h"
#include "analyses/transient/transient_devices.h"
#include "api/circuit_builder_impl.h"
#include "api/circuit_impl.h"
#include "compiler/circuit_compiler.h"
#include "compiler/compiled_circuit.h"
#include "compiler/live_changes.h"
#include "devices/device.h"
#include "devices/sources/independent_sources.h"
#include "nodalys/circuit_builder.h"
#include <algorithm>
#include <optional>
#include <utility>

namespace Nodalys {

namespace {

/**
 * @struct  SavedSource
 * @brief   A source's DC value before a sweep moves it, so the kept model can be brought back to the circuit.
 */
struct SavedSource {
    IndependentSourceDevice *Source;
    double Value;
};

/**
 * @class   TransientSessionGuard
 * @brief   Saves pre-run values of elements mutated by mid-run live changes and resets transient device state on exit.
 */
class TransientSessionGuard {
public:
    explicit TransientSessionGuard(CompiledCircuit &compiled) : m_Compiled(compiled) {}

    ~TransientSessionGuard() {
        for (auto it = m_Saved.rbegin(); it != m_Saved.rend(); ++it) {
            it->Device->ApplyLiveChange(it->Quantity, it->Value);
        }
        ResetTransientDevices(m_Compiled);
    }

    TransientSessionGuard(const TransientSessionGuard &) = delete;
    TransientSessionGuard &operator=(const TransientSessionGuard &) = delete;

    RunMonitor WrapMonitor(const RunMonitor &monitor) {
        RunMonitor wrapped = monitor;
        if (monitor.TakeLiveChanges) {
            wrapped.TakeLiveChanges = [this, &monitor]() {
                std::vector<LiveChange> changes = monitor.TakeLiveChanges();
                RecordBeforeApplying(changes);
                return changes;
            };
        }
        return wrapped;
    }

private:
    struct SavedLiveValue {
        LiveEditableDevice *Device;
        LiveQuantity Quantity;
        double Value;
    };

    CompiledCircuit &m_Compiled;
    std::vector<SavedLiveValue> m_Saved;

    void RecordBeforeApplying(const std::vector<LiveChange> &changes) {
        for (const LiveChange &change : changes) {
            const auto found = m_Compiled.ElementsByName.find(change.Element);
            LiveEditableDevice *editable =
                found == m_Compiled.ElementsByName.end() ? nullptr : found->second->AsLiveEditable();
            if (editable == nullptr) {
                continue;
            }
            const bool already_saved = std::ranges::any_of(m_Saved, [&](const SavedLiveValue &saved) {
                return saved.Device == editable && saved.Quantity == change.Quantity;
            });
            if (already_saved) {
                continue;
            }
            if (const std::optional<double> original = editable->GetLiveValue(change.Quantity)) {
                m_Saved.push_back({.Device = editable, .Quantity = change.Quantity, .Value = *original});
            }
        }
    }
};

/**
 * @brief   The DC values of the sources a sweep moves, taken before it runs.
 */
std::vector<SavedSource> SaveSweptSources(CompiledCircuit &compiled, const DcSweepConfig &config) {
    std::vector<SavedSource> saved;
    for (const std::string &name : {config.SweptSource, config.SteppedSource}) {
        if (name.empty()) {
            continue;
        }
        const auto found = compiled.ElementsByName.find(name);
        if (found != compiled.ElementsByName.end()) {
            if (IndependentSourceDevice *source = found->second->AsIndependentSource()) {
                saved.push_back({source, source->GetDcValue()});
            }
        }
    }
    return saved;
}

} // namespace

/**
 * @struct  LiveSession::Impl
 * @brief   The kept model and the solution the next operating point continues from.
 */
struct LiveSession::Impl {
    CompiledCircuit Compiled;
    std::optional<std::vector<double>> LastSolution;
    std::optional<CircuitDescription> Inputs;

    /**
     * @brief   Takes the compiled model the session keeps.
     * @param[in] compiled  Compiled circuit the session keeps for its analyses.
     */
    explicit Impl(CompiledCircuit compiled) : Compiled(std::move(compiled)) {}
};

LiveSession::LiveSession(std::unique_ptr<Impl> impl) : m_Impl(std::move(impl)) {
}

LiveSession::~LiveSession() = default;

/**
 * @brief   Moves the kept model and its last solution to a new session.
 */
LiveSession::LiveSession(LiveSession &&) noexcept = default;

/**
 * @brief   Moves the kept model and its last solution into this session.
 * @return  This session.
 */
LiveSession &LiveSession::operator=(LiveSession &&) noexcept = default;

/**
 * @brief   Compiles a circuit once into a session that keeps it for the analyses that follow.
 * @param[in] circuit  Compiled immutable circuit to keep a working copy of.
 * @return  The session, or the reason the circuit cannot be simulated.
 */
std::expected<LiveSession, std::string> LiveSession::Create(const Circuit &circuit) {
    std::expected<CompiledCircuit, std::string> run = CircuitAccess::CloneForRun(circuit);
    if (!run) {
        return std::unexpected(run.error());
    }
    return LiveSession(std::make_unique<Impl>(std::move(*run)));
}

std::expected<LiveSession, std::string> LiveSession::Create(CircuitBuilder &&builder) {
    if (!builder.m_Impl || builder.m_Impl->HasBuilt) {
        return std::unexpected("The circuit builder has already been consumed");
    }
    CircuitCompiler compiler;
    std::expected<CompiledCircuit, std::string> compiled = compiler.Compile(builder.m_Impl->Description);
    if (!compiled) {
        return std::unexpected(std::move(compiled.error()));
    }
    auto impl = std::make_unique<Impl>(std::move(*compiled));
    impl->Inputs = std::move(builder.m_Impl->Description);
    builder.m_Impl->HasBuilt = true;
    return LiveSession(std::move(impl));
}

/**
 * @brief   Applies value changes to the kept model, as a live transient does between its chunks.
 * @param[in] changes  Compiled element names and their new values.
 * @return  The elements the model cannot change, empty when every change took; a caller that meets one rebuilds the
 *          session, since the kept model no longer matches the circuit.
 */
std::vector<std::string> LiveSession::ApplyChanges(const std::vector<LiveChange> &changes) {
    if (!changes.empty()) {
        // An explicit edit can diverge from the inputs even when only some changes take
        m_Impl->Inputs.reset();
    }
    std::vector<std::string> failed;
    for (const LiveChange &change : changes) {
        const auto found = m_Impl->Compiled.ElementsByName.find(change.Element);
        LiveEditableDevice *editable =
            found == m_Impl->Compiled.ElementsByName.end() ? nullptr : found->second->AsLiveEditable();
        if (editable == nullptr || !editable->ApplyLiveChange(change.Quantity, change.Value)) {
            failed.push_back(change.Element);
        }
    }
    return failed;
}

/**
 * @brief   Drops the previous solution, so the next analysis starts cold instead of warm-starting.
 * @details A batch of value-only runs asks for this before each run: the answer must not depend on the order the runs
 *          execute in, which a warm start from the previous run's solution would make it do.
 */
void LiveSession::ForgetSolution() {
    m_Impl->LastSolution.reset();
}

bool LiveSession::TryUpdate(CircuitBuilder &&builder) {
    if (!m_Impl->Inputs || !builder.m_Impl || builder.m_Impl->HasBuilt) {
        return false;
    }
    const std::optional<std::vector<LiveChange>> changes =
        FindLiveChanges(*m_Impl->Inputs, builder.m_Impl->Description);
    if (!changes || (!changes->empty() && m_Impl->Compiled.HasAmbiguousElementNames)) {
        return false;
    }
    if (!ApplyChanges(*changes).empty()) {
        return false;
    }
    m_Impl->Inputs = std::move(builder.m_Impl->Description);
    builder.m_Impl->HasBuilt = true;
    return true;
}

/**
 * @brief   Computes the operating point of the kept model, warm-starting from the previous solution when there is one.
 * @param[in]     options   Numerical limits of the solve.
 * @param[out]    messages  Diagnostic messages, including the warm-start note and the iteration count; may be null.
 * @return  The node voltages and currents, or the reason no operating point was found.
 */
std::expected<OperatingPointResult, std::string>
LiveSession::ComputeOperatingPoint(const ConvergenceOptions &options, std::vector<DiagnosticMessage> *messages) {
    const std::vector<double> *initial = m_Impl->LastSolution ? &*m_Impl->LastSolution : nullptr;
    std::vector<NewtonIteration> trace;
    ConvergenceOptions traced = options;
    traced.Trace = &trace;
    const std::expected<std::vector<double>, std::string> x =
        SolveOperatingPoint(m_Impl->Compiled,
                            traced,
                            "Nodalys found no operating point; the circuit may have no DC path to ground or need "
                            "initial conditions",
                            messages,
                            initial);
    if (!x) {
        return std::unexpected(x.error());
    }
    if (initial != nullptr && messages != nullptr) {
        messages->push_back({"nodalys: live session warm-started from the previous solution", false});
    }
    m_Impl->LastSolution = *x;
    OperatingPointResult point;
    point.NodeVoltages = ReadNodeVoltages(m_Impl->Compiled, *x);
    point.Currents = ReadComponentCurrents(m_Impl->Compiled, *x);
    point.NewtonTrace = std::move(trace);
    return point;
}

/**
 * @brief   Sweeps a source on the kept model, seeding the first point from the last operating point when there is one.
 * @details The sweep moves the swept and stepped sources; their DC values are brought back afterwards, so the kept
 *          model still matches the circuit as it stands.
 * @param[in]     config    Swept source and range, and the stepped source and range when there is one.
 * @param[in]     options   Numerical limits of the solves.
 * @param[out]    messages  Diagnostic messages collected during the analysis; may be null.
 * @param[in]     monitor   Cancellation, progress and partial-result callbacks, or empty for a plain sweep.
 * @return  One curve per stepped value, or an error; a stopped sweep keeps the curves made, with IsComplete false.
 */
std::expected<DcSweepResult, std::string> LiveSession::ComputeDCSweep(const DcSweepConfig &config,
                                                                      const ConvergenceOptions &options,
                                                                      std::vector<DiagnosticMessage> *messages,
                                                                      const RunMonitor &monitor) {
    const std::vector<double> *initial = m_Impl->LastSolution ? &*m_Impl->LastSolution : nullptr;
    if (initial != nullptr && messages != nullptr) {
        messages->push_back({"nodalys: live session seeded the DC sweep from the previous solution", false});
    }
    // The sweep moves the swept and stepped sources; bring them back so the kept model still matches the circuit
    const std::vector<SavedSource> saved = SaveSweptSources(m_Impl->Compiled, config);
    std::expected<DcSweepResult, std::string> result =
        Nodalys::ComputeDCSweep(m_Impl->Compiled, config, options, messages, monitor, initial);
    for (const SavedSource &source : saved) {
        source.Source->SetDcValue(source.Value);
    }
    return result;
}

/**
 * @brief   Sweeps frequency on the kept model, warm-starting the bias operating point from the last solution.
 * @param[in]     config    Sweep type and frequency range.
 * @param[in]     options   Numerical limits of the operating point.
 * @param[out]    messages  Diagnostic messages collected during the analysis; may be null.
 * @param[in]     monitor   Cancellation, progress and partial-result callbacks, or empty for a plain sweep.
 * @return  The magnitudes and phases at each frequency, or an error; a stopped sweep keeps the points made.
 */
std::expected<AcSweepResult, std::string> LiveSession::ComputeACSweep(const AcSweepConfig &config,
                                                                      const ConvergenceOptions &options,
                                                                      std::vector<DiagnosticMessage> *messages,
                                                                      const RunMonitor &monitor) {
    const std::vector<double> *initial = m_Impl->LastSolution ? &*m_Impl->LastSolution : nullptr;
    if (initial != nullptr && messages != nullptr) {
        messages->push_back({"nodalys: live session seeded the AC sweep from the previous solution", false});
    }
    return Nodalys::ComputeACSweep(m_Impl->Compiled, config, options, messages, monitor.MaxThreads, monitor, initial);
}

/**
 * @brief   Runs a time-domain transient analysis on the kept model, seeding the initial OP when available.
 * @details Mid-run live parameter changes and transient device states are restored on return so the kept model remains
 *          consistent with the circuit and ready for subsequent analyses; `LastSolution` is not replaced.
 * @param[in]     config                  Stop time, output step, max step, integration method, and random seed.
 * @param[in]     has_initial_conditions  Whether to start from the circuit's initial conditions instead of an OP.
 * @param[in]     monitor                 Progress, chunk streaming, live-change, and stop callbacks.
 * @param[in]     options                 Numerical limits of the solves.
 * @param[out]    messages                Diagnostic messages collected during the analysis; may be null.
 * @return  The transient waveforms, or an error description.
 */
std::expected<TransientResult, std::string> LiveSession::ComputeTransient(const TransientConfig &config,
                                                                          const bool has_initial_conditions,
                                                                          const RunMonitor &monitor,
                                                                          const ConvergenceOptions &options,
                                                                          std::vector<DiagnosticMessage> *messages) {
    const std::vector<double> *initial =
        !has_initial_conditions && m_Impl->LastSolution ? &*m_Impl->LastSolution : nullptr;
    if (initial != nullptr && messages != nullptr) {
        messages->push_back({"nodalys: live session seeded the transient from the previous solution", false});
    }
    TransientSessionGuard guard(m_Impl->Compiled);
    const RunMonitor session_monitor = guard.WrapMonitor(monitor);
    return Nodalys::ComputeTransient(m_Impl->Compiled,
                                     config,
                                     has_initial_conditions,
                                     session_monitor,
                                     options,
                                     messages,
                                     initial);
}

} // namespace Nodalys