/**
 * @file    session_cache.cpp
 * @brief   Keeps one Nodalys live session across runs, reusing the compiled model when only reusable values changed.
 */

#include "backends/nodalys/session_cache.h"

#include "backends/nodalys/compiler.h"
#include "backends/nodalys/nodalys_configs.h"
#include "circuit/circuit.h"
#include "circuit/components/component.h"
#include <utility>

namespace Core {

namespace {

std::vector<ComponentFidelity> GetFidelities(const Circuit &circuit) {
    std::vector<ComponentFidelity> fidelities;
    fidelities.reserve(circuit.GetEntries().size());
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        fidelities.push_back(entry.Part->GetFidelity());
    }
    return fidelities;
}

} // namespace

/**
 * @brief   Returns the session for a circuit, reusing the kept model when only reusable values changed.
 * @param[in]     circuit              Circuit to simulate, already checked.
 * @param[in]     temperature_celsius  Simulation temperature in degrees Celsius, or none for the nominal one.
 * @param[out]    messages             Receives the compile warnings of a rebuild; may be null.
 * @return  The session to run on, or the reason the circuit cannot be compiled.
 */
std::expected<Nodalys::LiveSession *, std::string>
NodalysSessionCache::Acquire(const Circuit &circuit,
                             const std::optional<double> &temperature_celsius,
                             std::vector<SimulatorMessage> *messages) {
    std::vector<std::string> warnings;
    std::expected<Nodalys::CircuitBuilder, std::string> inputs = CollectCircuitInputs(circuit, &warnings);
    if (!inputs) {
        return std::unexpected(std::move(inputs.error()));
    }
    ApplyRunTemperature(*inputs, circuit, temperature_celsius);
    const SolverOptions &options = circuit.GetSolverOptions();
    std::vector<ComponentFidelity> fidelities = GetFidelities(circuit);
    if (m_Entry && m_Entry->Options == options && m_Entry->Fidelities == fidelities
        && m_Entry->Temperature == temperature_celsius && m_Entry->Session.TryUpdate(std::move(*inputs))) {
        ++m_Reuses;
        return &m_Entry->Session;
    }

    m_Entry.reset();
    std::expected<Nodalys::LiveSession, std::string> session = Nodalys::LiveSession::Create(std::move(*inputs));
    if (!session) {
        return std::unexpected(std::move(session.error()));
    }
    if (messages != nullptr) {
        for (std::string &warning : warnings) {
            messages->push_back({std::move(warning), false});
        }
    }
    m_Entry = Entry{.Options = options,
                    .Fidelities = std::move(fidelities),
                    .Temperature = temperature_celsius,
                    .Session = std::move(*session)};
    ++m_Rebuilds;
    return &m_Entry->Session;
}

/**
 * @brief   How many runs reused the kept model since the cache was made.
 * @return  The reuse count.
 */
std::size_t NodalysSessionCache::GetReuseCount() const {
    return m_Reuses;
}

/**
 * @brief   How many runs compiled a new model since the cache was made.
 * @return  The rebuild count.
 */
std::size_t NodalysSessionCache::GetRebuildCount() const {
    return m_Rebuilds;
}

} // namespace Core