/**
 * @file    session_cache.h
 * @brief   Keeps one Nodalys live session across runs, reusing the compiled model when only reusable values changed.
 */

#ifndef IMCSIM_NODALYS_SESSION_CACHE_H
#define IMCSIM_NODALYS_SESSION_CACHE_H

#include "backends/nodalys/nodalys_diagnostics.h"
#include "simulation/simulation_results.h"
#include <cstddef>
#include <expected>
#include <format>
#include <nodalys/live_session.h>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Core {

class Circuit;

/**
 * @class   NodalysSessionCache
 * @brief   The kept Nodalys model of the last run, reused when the next circuit differs only in values the model can
 *          take without recompiling.
 * @details The netlist of the last run is the key: it carries the topology, the values, the models, the subcircuits
 *          and the solver options, and every compile-relevant figure of every part, so a line-by-line diff tells
 *          reuse from rebuild. Only the value token of a resistor, capacitor, inductor, DC voltage source or
 *          live-changeable part (switch, push button, logic input, potentiometer) may differ; any other changed line
 *          rebuilds the session, which is always correct, only slower. The temperature of the run is part of the key
 *          too.
 * @note    Not thread-safe: one cache belongs to one thread. The backend keeps one for warm interactive runs on the
 *          simulation worker, and one per thread for cold runs, so concurrent batch draws share no model.
 */
class NodalysSessionCache {
public:
    NodalysSessionCache() = default;

    [[nodiscard]] std::expected<Nodalys::LiveSession *, std::string>
    Acquire(const Circuit &circuit,
            const std::optional<double> &temperature_celsius,
            std::vector<SimulatorMessage> *messages = nullptr);

    // Diagnostics
    std::size_t GetReuseCount() const;
    std::size_t GetRebuildCount() const;

private:
    struct Entry {
        std::string Netlist;
        std::optional<double> Temperature;
        Nodalys::LiveSession Session;
    };

    std::optional<Entry> m_Entry;
    std::size_t m_Reuses = 0;
    std::size_t m_Rebuilds = 0;
};

/**
 * @brief   Runs one analysis on a kept live session and turns the result into the one of imcsim.
 * @details The messages carry the compile warnings of the rebuild that made the session, when there was one, and the
 *          diagnostics of this run.
 * @param[in]     circuit   Circuit compiled for this session, used to map diagnostics back to schematic parts.
 * @param[in,out] session   Kept model to run on.
 * @param[in]     compute   Runs the analysis on the session, filling the messages it is handed.
 * @param[in]     convert   Turns the result of Nodalys into the result of imcsim.
 * @param[in]     messages  Compile warnings of the session's rebuild, moved into the run.
 * @return  The run with its result or error, and the messages of the rebuild and the analysis.
 */
template <typename Run, typename Compute, typename Convert>
Run RunOnSession(const Circuit &circuit,
                 Nodalys::LiveSession &session,
                 Compute compute,
                 Convert convert,
                 std::vector<SimulatorMessage> messages) {
    Run run;
    run.Messages = std::move(messages);
    std::vector<Nodalys::DiagnosticMessage> diagnostics;
    auto result = compute(session, &diagnostics);
    AppendNodalysDiagnostics(circuit, std::move(diagnostics), run.Messages);
    if (!result) {
        run.Result = std::unexpected(EnrichNodalysFailure(std::move(result.error()), run.Messages));
        return run;
    }
    run.Result = convert(std::move(*result));
    return run;
}

/**
 * @brief   Acquires the kept session for a circuit and runs one analysis on it, warm or cold.
 * @param[in]     circuit              Circuit to simulate, already checked.
 * @param[in]     temperature_celsius  Simulation temperature in degrees Celsius, or none for the nominal one.
 * @param[in,out] cache                The kept model of the thread that runs.
 * @param[in]     compute              Runs the analysis on the session, filling the messages it is handed.
 * @param[in]     convert              Turns the result of Nodalys into the result of imcsim.
 * @param[in]     allow_warm_start     True continues from the previous solution; false forgets it first, so the answer
 *                                     never depends on the runs this thread made before, as a batch draw requires.
 * @return  The run, or the reason the circuit cannot be compiled.
 */
template <typename Run, typename Compute, typename Convert>
Run RunOnCachedSession(const Circuit &circuit,
                       const std::optional<double> &temperature_celsius,
                       NodalysSessionCache &cache,
                       Compute compute,
                       Convert convert,
                       bool allow_warm_start) {
    std::vector<SimulatorMessage> warnings;
    const std::expected<Nodalys::LiveSession *, std::string> session =
        cache.Acquire(circuit, temperature_celsius, &warnings);
    if (!session) {
        return {std::unexpected(std::format("Nodalys cannot simulate this circuit: {}", session.error())), {}};
    }
    if (!allow_warm_start) {
        (*session)->ForgetSolution();
    }
    return RunOnSession<Run>(circuit, **session, compute, convert, std::move(warnings));
}

} // namespace Core

#endif // IMCSIM_NODALYS_SESSION_CACHE_H