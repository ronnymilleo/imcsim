/**
 * @file    live_session.h
 * @brief   A simulation session that keeps the compiled model and the previous solution in memory, so value-only
 *          re-runs warm-start instead of recompiling.
 */

#ifndef NODALYS_LIVE_SESSION_H
#define NODALYS_LIVE_SESSION_H

#include "nodalys/analyses.h"
#include "nodalys/results.h"
#include "nodalys/types.h"
#include <expected>
#include <memory>
#include <string>
#include <vector>

namespace Nodalys {

class Circuit;
class CircuitBuilder;

/**
 * @class   LiveSession
 * @brief   Keeps one compiled circuit and its last operating point in memory across analyses.
 * @details The base of live simulation: after a value-only change (a switch, a potentiometer, a resistor or a source
 *          value), ApplyChanges updates the kept model without recompiling, and the next operating point warm-starts
 *          from the previous solution, so Newton refactors numbers only — the symbolic ordering is reused while the
 *          sparsity pattern is unchanged. A topology change needs a new session. The DC and AC sweeps run on the kept
 *          model and seed their first solve from the last operating point; they do not replace it, since a swept point
 *          is not the operating point of the circuit as it stands. ForgetSolution drops the previous solution, so the
 *          next analysis starts cold, which a batch of value-only runs needs to keep its answers independent of the
 *          order the runs execute in.
 * @note    Not thread-safe: one session belongs to the thread that runs its analyses.
 */
class LiveSession {
public:
    // Lifecycle
    [[nodiscard]] static std::expected<LiveSession, std::string> Create(const Circuit &circuit);
    /**
     * @brief   Builds a live session and retains the builder inputs for subsequent updates.
     * @param[in,out] builder  Unused builder to consume upon success.
     * @return  The built session, or the reason the circuit cannot be simulated.
     */
    [[nodiscard]] static std::expected<LiveSession, std::string> Create(CircuitBuilder &&builder);
    ~LiveSession();
    LiveSession(LiveSession &&) noexcept;
    LiveSession &operator=(LiveSession &&) noexcept;
    LiveSession(const LiveSession &) = delete;
    LiveSession &operator=(const LiveSession &) = delete;

    // Changes
    std::vector<std::string> ApplyChanges(const std::vector<LiveChange> &changes);
    void ForgetSolution();

    /**
     * @brief   Updates a kept session when the builder changed only live-editable device values.
     * @param[in,out] builder  Inputs for the requested run, consumed on success.
     * @return  True when the session matches the requested inputs. False calls for a rebuild.
     */
    [[nodiscard]] bool TryUpdate(CircuitBuilder &&builder);

    // Analyses
    [[nodiscard]] std::expected<OperatingPointResult, std::string>
    ComputeOperatingPoint(const ConvergenceOptions &options = {}, std::vector<DiagnosticMessage> *messages = nullptr);
    [[nodiscard]] std::expected<DcSweepResult, std::string>
    ComputeDCSweep(const DcSweepConfig &config,
                   const ConvergenceOptions &options = {},
                   std::vector<DiagnosticMessage> *messages = nullptr,
                   const RunMonitor &monitor = {});
    [[nodiscard]] std::expected<AcSweepResult, std::string>
    ComputeACSweep(const AcSweepConfig &config,
                   const ConvergenceOptions &options = {},
                   std::vector<DiagnosticMessage> *messages = nullptr,
                   const RunMonitor &monitor = {});
    [[nodiscard]] std::expected<TransientResult, std::string>
    ComputeTransient(const TransientConfig &config,
                     bool has_initial_conditions = false,
                     const RunMonitor &monitor = {},
                     const ConvergenceOptions &options = {},
                     std::vector<DiagnosticMessage> *messages = nullptr);

private:
    struct Impl;

    std::unique_ptr<Impl> m_Impl;

    explicit LiveSession(std::unique_ptr<Impl> impl);
};

} // namespace Nodalys

#endif // NODALYS_LIVE_SESSION_H