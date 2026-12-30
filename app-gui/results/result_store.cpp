/**
 * @file    result_store.cpp
 * @brief   The results of the simulations of the schematic, with their steps and versions.
 */

#include "results/result_store.h"

#include "results/ac_sensitivity_view.h"
#include <algorithm>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace GUI {

namespace {

/**
 * @brief   The warnings of a result, or none when there is no result.
 */
template <typename Result>
std::vector<std::string> ListWarnings(const std::optional<Result> &result) {
    return result ? result->Warnings : std::vector<std::string>();
}

} // namespace

/**
 * @brief   Drops every result, since none matches the circuit any more.
 */
void ResultStore::OnCircuitChanged() {
    m_Transient.reset();
    m_TransientBackendName.reset();
    m_TransientSettings.reset();
    m_TransientSteps.reset();
    m_TransientGrid.reset();
    m_DiagnosticMarkers.clear();
    OnLiveChanged();
}

/**
 * @brief   Drops the results a live run does not make, which no longer match the circuit; the transient stays.
 */
void ResultStore::OnLiveChanged() {
    m_OperatingPoint.reset();
    m_OperatingPointSteps.reset();
    m_OperatingPointGrid.reset();
    m_ACSweep.reset();
    m_ACSweepSteps.reset();
    m_ACSweepGrid.reset();
    m_DCSweep.reset();
    ClearMonteCarlo();
    m_Noise.reset();
    m_TransferFunction.reset();
    m_Sensitivity.reset();
    m_ACSensitivity.reset();
    m_PoleZero.reset();
    m_SParameters.reset();
    m_TruthTable.reset();
    m_HarmonicBalance.reset();
    m_PowerSweep.reset();
    m_LoadPull.reset();
    m_LoopStability.reset();
}

/**
 * @brief   Stores the result of an operating point simulation of the current schematic.
 * @param[in] operating_point  Node voltages, numbered like Schematic::GetConnectivity(), or no value to clear them.
 * @note    The result is dropped on the next change, since it no longer matches the circuit.
 */
void ResultStore::SetOperatingPoint(std::optional<Core::OperatingPoint> operating_point) {
    m_OperatingPointSteps.reset();
    m_OperatingPointGrid.reset();
    ClearMonteCarlo();
    m_OperatingPoint = std::move(operating_point);
    ++m_OperatingPointVersion;
}

/**
 * @brief   Returns the last operating point simulated for the current schematic.
 * @return  The node voltages, or no value when there was no simulation since the last change.
 */
const std::optional<Core::OperatingPoint> &ResultStore::GetOperatingPoint() const {
    return m_OperatingPoint;
}

/**
 * @brief   Stores the operating points of a stepped run, one per value of its parameter or per Monte Carlo run.
 * @param[in] steps  Every step, with at least one result, and the selected one, which GetOperatingPoint() returns, so
 *                   the schematic shows it.
 * @note    The results are dropped on the next change, like those of a single run.
 */
void ResultStore::SetOperatingPointSteps(StepFamily<Core::OperatingPoint> steps) {
    m_OperatingPointGrid.reset();
    ClearMonteCarlo();
    steps.Selected = std::min(steps.Selected, steps.Results.size() - 1);
    m_OperatingPoint = steps.Results[steps.Selected];
    m_OperatingPointSteps = std::move(steps);
    ++m_OperatingPointVersion;
}

/**
 * @brief   Returns every step of the last stepped operating point.
 * @return  The steps, or no value when the last operating point was a single run or there is none.
 */
const std::optional<StepFamily<Core::OperatingPoint>> &ResultStore::GetOperatingPointSteps() const {
    return m_OperatingPointSteps;
}

/**
 * @brief   Shows another step of the stepped operating point wherever one result is shown: the schematic and the
 *          tables of the Operating point tab.
 * @param[in] step  Index of the step; ignored when out of range or without steps.
 */
void ResultStore::SelectOperatingPointStep(const std::size_t step) {
    if (!m_OperatingPointSteps || step >= m_OperatingPointSteps->Results.size()
        || step == m_OperatingPointSteps->Selected) {
        return;
    }
    m_OperatingPointSteps->Selected = step;
    m_OperatingPoint = m_OperatingPointSteps->Results[step];
    if (m_OperatingPointGrid) {
        m_OperatingPointGrid->Families[m_OperatingPointGrid->Selected].Selected = step;
    }
    ++m_OperatingPointVersion;
}

/**
 * @brief   Stores the grid of a two-dimensional step, one inner family per outer value, and shows the selected pair.
 * @param[in] grid  Every pair's result, with at least one family and one result each; the views read the selected
 *                  inner family through GetOperatingPointSteps().
 * @note    The results are dropped on the next change, like those of a single run.
 */
void ResultStore::SetOperatingPointGrid(StepFamily2D<Core::OperatingPoint> grid) {
    ClearMonteCarlo();
    grid.Selected = std::min(grid.Selected, grid.Families.size() - 1);
    StepFamily<Core::OperatingPoint> &inner = grid.Families[grid.Selected];
    inner.Selected = std::min(inner.Selected, inner.Results.size() - 1);
    m_OperatingPoint = inner.Results[inner.Selected];
    m_OperatingPointSteps = inner;
    m_OperatingPointGrid = std::move(grid);
    ++m_OperatingPointVersion;
}

/**
 * @brief   Returns the grid of the last two-dimensional step.
 * @return  The grid, or no value when the last run was single, one-dimensional or there is none.
 */
const std::optional<StepFamily2D<Core::OperatingPoint>> &ResultStore::GetOperatingPointGrid() const {
    return m_OperatingPointGrid;
}

/**
 * @brief   Shows another outer value of the two-dimensional step at the inner value currently shown.
 * @param[in] step  Index of the outer value; ignored when out of range or without a grid.
 */
void ResultStore::SelectOperatingPointOuterStep(const std::size_t step) {
    if (!m_OperatingPointGrid || step >= m_OperatingPointGrid->Families.size()
        || step == m_OperatingPointGrid->Selected) {
        return;
    }
    m_OperatingPointGrid->Selected = step;
    StepFamily<Core::OperatingPoint> &inner = m_OperatingPointGrid->Families[step];
    // The steps are kept whenever the grid is; the guard says so to the optional-access check as well
    const std::size_t inner_pick = m_OperatingPointSteps ? m_OperatingPointSteps->Selected : 0;
    inner.Selected = std::min(inner_pick, inner.Results.size() - 1);
    m_OperatingPoint = inner.Results[inner.Selected];
    m_OperatingPointSteps = inner;
    ++m_OperatingPointVersion;
}

/**
 * @brief   Returns a number that changes whenever an operating point result is stored.
 * @return  The operating point version; compare it with a stored one to know whether the result was replaced.
 */
std::size_t ResultStore::GetOperatingPointVersion() const {
    return m_OperatingPointVersion;
}

/**
 * @brief   Stores the result of a transient simulation of the current schematic.
 * @param[in] transient  Node voltages over time, numbered like Schematic::GetConnectivity(), or no value to clear them.
 * @note    The result is dropped on the next change, since it no longer matches the circuit.
 */
void ResultStore::SetTransient(std::optional<Core::Transient> transient) {
    m_TransientSteps.reset();
    m_TransientGrid.reset();
    ClearMonteCarlo();
    if (!transient) {
        m_TransientBackendName.reset();
        m_TransientSettings.reset();
    }
    m_Transient = std::move(transient);
    ++m_TransientVersion;
    ++m_TransientDataVersion;
}

/**
 * @brief   Adds the points a transient has made since the last call to the one being made.
 * @param[in] chunk  The new points, numbered like Schematic::GetConnectivity(); the first chunk starts the result.
 * @note    The result stays incomplete until SetTransient() stores the whole run. A chunk that does not fit the
 *          result, because the circuit changed under it, is dropped.
 */
void ResultStore::AppendTransient(Core::Transient chunk) {
    if (!m_Transient) {
        chunk.IsComplete = false;
        SetTransient(std::move(chunk));
        return;
    }
    Core::Transient &whole = *m_Transient;
    const bool fits = whole.NodeVoltages.size() == chunk.NodeVoltages.size()
                   && std::ranges::equal(whole.Currents,
                                         chunk.Currents,
                                         {},
                                         &Core::ComponentTrace::Name,
                                         &Core::ComponentTrace::Name);
    if (!fits) {
        return;
    }
    whole.Times.insert(whole.Times.end(), chunk.Times.begin(), chunk.Times.end());
    for (std::size_t node = 0; node < chunk.NodeVoltages.size(); ++node) {
        whole.NodeVoltages[node].insert(whole.NodeVoltages[node].end(),
                                        chunk.NodeVoltages[node].begin(),
                                        chunk.NodeVoltages[node].end());
    }
    for (std::size_t current = 0; current < chunk.Currents.size(); ++current) {
        whole.Currents[current].Values.insert(whole.Currents[current].Values.end(),
                                              chunk.Currents[current].Values.begin(),
                                              chunk.Currents[current].Values.end());
    }
    ++m_TransientDataVersion;
}

/**
 * @brief   Returns the last transient simulated for the current schematic.
 * @return  The node voltages over time, or no value when there was no simulation since the last change.
 */
const std::optional<Core::Transient> &ResultStore::GetTransient() const {
    return m_Transient;
}

/**
 * @brief   Records the simulation backend name and transient settings that produced the stored transient.
 * @param[in] backend_name  Backend name captured when the run started, or empty when unknown.
 * @param[in] settings      Transient settings used for the run, or empty when unknown.
 */
void ResultStore::SetTransientProvenance(std::optional<std::string> backend_name,
                                         std::optional<Core::TransientSettings> settings) {
    m_TransientBackendName = std::move(backend_name);
    m_TransientSettings = std::move(settings);
}

/**
 * @brief   Returns the backend name recorded for the stored transient, if known.
 * @return  Backend name, or no value when unavailable.
 */
const std::optional<std::string> &ResultStore::GetTransientBackendName() const {
    return m_TransientBackendName;
}

/**
 * @brief   Returns the transient settings recorded for the stored transient, if known.
 * @return  Transient settings, or no value when unavailable.
 */
const std::optional<Core::TransientSettings> &ResultStore::GetTransientSettings() const {
    return m_TransientSettings;
}

/**
 * @brief   Stores the transients of a stepped run, one per value of its parameter.
 * @param[in] steps  Every step, with at least one result, and the selected one, which GetTransient() returns.
 * @note    The results are dropped on the next change, like those of a single run.
 */
void ResultStore::SetTransientSteps(StepFamily<Core::Transient> steps) {
    m_TransientGrid.reset();
    ClearMonteCarlo();
    steps.Selected = std::min(steps.Selected, steps.Results.size() - 1);
    m_Transient = steps.Results[steps.Selected];
    m_TransientSteps = std::move(steps);
    ++m_TransientVersion;
    ++m_TransientDataVersion;
}

/**
 * @brief   Returns every step of the last stepped transient.
 * @return  The steps, or no value when the last transient was a single run or there is none.
 */
const std::optional<StepFamily<Core::Transient>> &ResultStore::GetTransientSteps() const {
    return m_TransientSteps;
}

/**
 * @brief   Shows another step of the stepped transient wherever one result is shown: the schematic, the statistics
 *          and the spectrum.
 * @param[in] step  Index of the step; ignored when out of range or without steps.
 */
void ResultStore::SelectTransientStep(const std::size_t step) {
    if (!m_TransientSteps || step >= m_TransientSteps->Results.size() || step == m_TransientSteps->Selected) {
        return;
    }
    m_TransientSteps->Selected = step;
    m_Transient = m_TransientSteps->Results[step];
    if (m_TransientGrid) {
        m_TransientGrid->Families[m_TransientGrid->Selected].Selected = step;
    }
    ++m_TransientVersion;
    ++m_TransientDataVersion;
}

/**
 * @brief   Stores the grid of a two-dimensional step, one inner family per outer value, and shows the selected pair.
 * @param[in] grid  Every pair's result, with at least one family and one result each; the views read the selected
 *                  inner family through GetTransientSteps().
 * @note    The results are dropped on the next change, like those of a single run.
 */
void ResultStore::SetTransientGrid(StepFamily2D<Core::Transient> grid) {
    ClearMonteCarlo();
    grid.Selected = std::min(grid.Selected, grid.Families.size() - 1);
    StepFamily<Core::Transient> &inner = grid.Families[grid.Selected];
    inner.Selected = std::min(inner.Selected, inner.Results.size() - 1);
    m_Transient = inner.Results[inner.Selected];
    m_TransientSteps = inner;
    m_TransientGrid = std::move(grid);
    ++m_TransientVersion;
    ++m_TransientDataVersion;
}

/**
 * @brief   Returns the grid of the last two-dimensional step.
 * @return  The grid, or no value when the last run was single, one-dimensional or there is none.
 */
const std::optional<StepFamily2D<Core::Transient>> &ResultStore::GetTransientGrid() const {
    return m_TransientGrid;
}

/**
 * @brief   Shows another outer value of the two-dimensional step at the inner value currently shown.
 * @param[in] step  Index of the outer value; ignored when out of range or without a grid.
 */
void ResultStore::SelectTransientOuterStep(const std::size_t step) {
    if (!m_TransientGrid || step >= m_TransientGrid->Families.size() || step == m_TransientGrid->Selected) {
        return;
    }
    m_TransientGrid->Selected = step;
    StepFamily<Core::Transient> &inner = m_TransientGrid->Families[step];
    // The steps are kept whenever the grid is; the guard says so to the optional-access check as well
    const std::size_t inner_pick = m_TransientSteps ? m_TransientSteps->Selected : 0;
    inner.Selected = std::min(inner_pick, inner.Results.size() - 1);
    m_Transient = inner.Results[inner.Selected];
    m_TransientSteps = inner;
    ++m_TransientVersion;
    ++m_TransientDataVersion;
}

/**
 * @brief   Returns a number that changes whenever a transient result is stored.
 * @return  The transient version; compare it with a stored one to know whether the result was replaced.
 */
std::size_t ResultStore::GetTransientVersion() const {
    return m_TransientVersion;
}

/**
 * @brief   Returns a number that changes whenever the transient result changes, as a chunk is added too.
 * @return  The data version; compare it with a stored one to know whether the points to draw changed.
 */
std::size_t ResultStore::GetTransientDataVersion() const {
    return m_TransientDataVersion;
}

/**
 * @brief   Stores the result of an AC sweep of the current schematic.
 * @param[in] sweep  Node responses across frequency, numbered like Schematic::GetConnectivity(), or no value to clear
 * them.
 * @note    The result is dropped on the next change, since it no longer matches the circuit.
 */
void ResultStore::SetACSweep(std::optional<Core::ACSweep> sweep) {
    m_ACSweepSteps.reset();
    m_ACSweepGrid.reset();
    ClearMonteCarlo();
    m_ACSweep = std::move(sweep);
    ++m_ACSweepVersion;
}

/**
 * @brief   Returns the last AC sweep simulated for the current schematic.
 * @return  The node responses, or no value when there was no simulation since the last change.
 */
const std::optional<Core::ACSweep> &ResultStore::GetACSweep() const {
    return m_ACSweep;
}

/**
 * @brief   Stores the AC sweeps of a stepped run, one per value of its parameter.
 * @param[in] steps  Every step, with at least one result, and the selected one, which GetACSweep() returns.
 * @note    The results are dropped on the next change, like those of a single run.
 */
void ResultStore::SetACSweepSteps(StepFamily<Core::ACSweep> steps) {
    m_ACSweepGrid.reset();
    ClearMonteCarlo();
    steps.Selected = std::min(steps.Selected, steps.Results.size() - 1);
    m_ACSweep = steps.Results[steps.Selected];
    m_ACSweepSteps = std::move(steps);
    ++m_ACSweepVersion;
}

/**
 * @brief   Returns every step of the last stepped AC sweep.
 * @return  The steps, or no value when the last AC sweep was a single run or there is none.
 */
const std::optional<StepFamily<Core::ACSweep>> &ResultStore::GetACSweepSteps() const {
    return m_ACSweepSteps;
}

/**
 * @brief   Measures another step of the stepped AC sweep in the statistics.
 * @param[in] step  Index of the step; ignored when out of range or without steps.
 */
void ResultStore::SelectACSweepStep(const std::size_t step) {
    if (!m_ACSweepSteps || step >= m_ACSweepSteps->Results.size() || step == m_ACSweepSteps->Selected) {
        return;
    }
    m_ACSweepSteps->Selected = step;
    m_ACSweep = m_ACSweepSteps->Results[step];
    if (m_ACSweepGrid) {
        m_ACSweepGrid->Families[m_ACSweepGrid->Selected].Selected = step;
    }
    ++m_ACSweepVersion;
}

/**
 * @brief   Stores the grid of a two-dimensional step, one inner family per outer value, and shows the selected pair.
 * @param[in] grid  Every pair's result, with at least one family and one result each; the views read the selected
 *                  inner family through GetACSweepSteps().
 * @note    The results are dropped on the next change, like those of a single run.
 */
void ResultStore::SetACSweepGrid(StepFamily2D<Core::ACSweep> grid) {
    ClearMonteCarlo();
    grid.Selected = std::min(grid.Selected, grid.Families.size() - 1);
    StepFamily<Core::ACSweep> &inner = grid.Families[grid.Selected];
    inner.Selected = std::min(inner.Selected, inner.Results.size() - 1);
    m_ACSweep = inner.Results[inner.Selected];
    m_ACSweepSteps = inner;
    m_ACSweepGrid = std::move(grid);
    ++m_ACSweepVersion;
}

/**
 * @brief   Returns the grid of the last two-dimensional step.
 * @return  The grid, or no value when the last run was single, one-dimensional or there is none.
 */
const std::optional<StepFamily2D<Core::ACSweep>> &ResultStore::GetACSweepGrid() const {
    return m_ACSweepGrid;
}

/**
 * @brief   Shows another outer value of the two-dimensional step at the inner value currently shown.
 * @param[in] step  Index of the outer value; ignored when out of range or without a grid.
 */
void ResultStore::SelectACSweepOuterStep(const std::size_t step) {
    if (!m_ACSweepGrid || step >= m_ACSweepGrid->Families.size() || step == m_ACSweepGrid->Selected) {
        return;
    }
    m_ACSweepGrid->Selected = step;
    StepFamily<Core::ACSweep> &inner = m_ACSweepGrid->Families[step];
    // The steps are kept whenever the grid is; the guard says so to the optional-access check as well
    const std::size_t inner_pick = m_ACSweepSteps ? m_ACSweepSteps->Selected : 0;
    inner.Selected = std::min(inner_pick, inner.Results.size() - 1);
    m_ACSweep = inner.Results[inner.Selected];
    m_ACSweepSteps = inner;
    ++m_ACSweepVersion;
}

/**
 * @brief   Returns a number that changes whenever an AC sweep result is stored.
 * @return  The AC sweep version; compare it with a stored one to know whether the result was replaced.
 */
std::size_t ResultStore::GetACSweepVersion() const {
    return m_ACSweepVersion;
}

/**
 * @brief   Stores the result of a DC sweep of the current schematic.
 * @param[in] sweep  Node voltages and currents along the sweep, numbered like Schematic::GetConnectivity(), or no value
 * to clear them.
 * @note    The result is dropped on the next change, since it no longer matches the circuit.
 */
void ResultStore::SetDCSweep(std::optional<Core::DCSweep> sweep) {
    ClearMonteCarlo();
    m_DCSweep = std::move(sweep);
    ++m_DCSweepVersion;
}

/**
 * @brief   Returns the last DC sweep simulated for the current schematic.
 * @return  The curves of the sweep, or no value when there was no simulation since the last change.
 */
const std::optional<Core::DCSweep> &ResultStore::GetDCSweep() const {
    return m_DCSweep;
}

/**
 * @brief   Returns a number that changes whenever a DC sweep result is stored.
 * @return  The DC sweep version; compare it with a stored one to know whether the result was replaced.
 */
std::size_t ResultStore::GetDCSweepVersion() const {
    return m_DCSweepVersion;
}

/**
 * @brief   Stores what the runs of a Monte Carlo analysis drew and measured.
 * @param[in] table  Every run, the nominal one first.
 * @note    Call it after storing the traces of the runs, which drop the table of an earlier analysis. It is dropped on
 *          the next change, like the traces.
 */
void ResultStore::SetMonteCarlo(MonteCarloTable table) {
    m_MonteCarlo = std::move(table);
    ++m_MonteCarloVersion;
}

/**
 * @brief   Returns the runs of the last Monte Carlo analysis.
 * @return  The table, or no value when the last analysis was not a Monte Carlo one or there is none.
 */
const std::optional<MonteCarloTable> &ResultStore::GetMonteCarlo() const {
    return m_MonteCarlo;
}

/**
 * @return  The Monte Carlo version; compare it with a stored one to know whether the table was replaced.
 */
std::size_t ResultStore::GetMonteCarloVersion() const {
    return m_MonteCarloVersion;
}

/**
 * @brief   Stores the result of a noise analysis of the current schematic.
 * @param[in] noise  Noise densities, totals and contributions, or no value to clear them.
 * @note    The result is dropped on the next change, since it no longer matches the circuit.
 */
void ResultStore::SetNoise(std::optional<Core::Noise> noise) {
    m_Noise = std::move(noise);
    ++m_NoiseVersion;
}

/**
 * @brief   Returns the last noise analysis simulated for the current schematic.
 * @return  The noise result, or no value when there was no simulation since the last change.
 */
const std::optional<Core::Noise> &ResultStore::GetNoise() const {
    return m_Noise;
}

/**
 * @brief   Returns a number that changes whenever a noise result is stored.
 * @return  The noise version; compare it with a stored one to know whether the result was replaced.
 */
std::size_t ResultStore::GetNoiseVersion() const {
    return m_NoiseVersion;
}

/**
 * @brief   Stores the result of a transfer function analysis of the current schematic.
 * @param[in] transfer_function  Gain, input impedance and output impedance, or no value to clear them.
 * @note    The result is dropped on the next change, since it no longer matches the circuit.
 */
void ResultStore::SetTransferFunction(std::optional<Core::TransferFunction> transfer_function) {
    m_TransferFunction = std::move(transfer_function);
    ++m_TransferFunctionVersion;
}

/**
 * @brief   Returns the last transfer function simulated for the current schematic.
 * @return  The transfer function result, or no value when there was no simulation since the last change.
 */
const std::optional<Core::TransferFunction> &ResultStore::GetTransferFunction() const {
    return m_TransferFunction;
}

/**
 * @brief   Returns a number that changes whenever a transfer function result is stored.
 * @return  The transfer function version; compare it with a stored one to know whether the result was replaced.
 */
std::size_t ResultStore::GetTransferFunctionVersion() const {
    return m_TransferFunctionVersion;
}

/**
 * @brief   Stores the result of a sensitivity analysis of the current schematic.
 * @param[in] sensitivity  Sensitivity of the output node to each part, or no value to clear it.
 * @note    The result is dropped on the next change, since it no longer matches the circuit. It replaces an AC
 *          result, since the Sensitivity tab shows the last one made.
 */
void ResultStore::SetSensitivity(std::optional<Core::Sensitivity> sensitivity) {
    m_ACSensitivity.reset();
    m_Sensitivity = std::move(sensitivity);
    ++m_SensitivityVersion;
}

/**
 * @brief   Returns the last sensitivity simulated for the current schematic.
 * @return  The sensitivity result, or no value when there was no simulation since the last change.
 */
const std::optional<Core::Sensitivity> &ResultStore::GetSensitivity() const {
    return m_Sensitivity;
}

/**
 * @brief   Returns a number that changes whenever a sensitivity result, DC or AC, is stored.
 * @return  The sensitivity version; compare it with a stored one to know whether the result was replaced.
 */
std::size_t ResultStore::GetSensitivityVersion() const {
    return m_SensitivityVersion;
}

/**
 * @brief   Stores the result of an AC sensitivity analysis of the current schematic.
 * @param[in] sensitivity  Sensitivity of the output node to each part across frequency, or no value to clear it.
 * @note    The result is dropped on the next change, since it no longer matches the circuit. It replaces a DC result,
 *          since the Sensitivity tab shows the last one made, and the frequency it is read at starts at the -3 dB
 *          point of the response.
 */
void ResultStore::SetACSensitivity(std::optional<Core::ACSensitivity> sensitivity) {
    m_Sensitivity.reset();
    if (sensitivity) {
        m_ACSensitivityFrequency = FindCornerFrequencyIndex(*sensitivity);
    }
    m_ACSensitivity = std::move(sensitivity);
    ++m_SensitivityVersion;
}

/**
 * @brief   Returns the last AC sensitivity simulated for the current schematic.
 * @return  The AC sensitivity result, or no value when there was no simulation since the last change.
 */
const std::optional<Core::ACSensitivity> &ResultStore::GetACSensitivity() const {
    return m_ACSensitivity;
}

/**
 * @brief   Picks the frequency the AC sensitivity table and the schematic read.
 * @param[in] frequency_index  Index into the frequencies of the AC sensitivity result.
 */
void ResultStore::SetACSensitivityFrequency(const std::size_t frequency_index) {
    m_ACSensitivityFrequency = frequency_index;
}

/**
 * @brief   Returns the frequency the AC sensitivity table and the schematic read.
 * @return  Index into the frequencies of the AC sensitivity result; the -3 dB point until the user picks another.
 */
std::size_t ResultStore::GetACSensitivityFrequency() const {
    return m_ACSensitivityFrequency;
}

/**
 * @brief   Stores the result of a pole-zero analysis of the current schematic.
 * @param[in] pole_zero  Poles and zeros from the input source to the output node, or no value to clear them.
 * @note    The result is dropped on the next change, since it no longer matches the circuit.
 */
void ResultStore::SetPoleZero(std::optional<Core::PoleZero> pole_zero) {
    m_PoleZero = std::move(pole_zero);
    ++m_PoleZeroVersion;
}

/**
 * @brief   Returns the last pole-zero analysis run for the current schematic.
 * @return  The poles and zeros, or no value when there was no analysis since the last change.
 */
const std::optional<Core::PoleZero> &ResultStore::GetPoleZero() const {
    return m_PoleZero;
}

/**
 * @brief   Returns a number that changes whenever a pole-zero result is stored.
 * @return  The pole-zero version; compare it with a stored one to know whether the result was replaced.
 */
std::size_t ResultStore::GetPoleZeroVersion() const {
    return m_PoleZeroVersion;
}

/**
 * @brief   Stores the result of an S-parameter analysis of the current schematic.
 * @param[in] s_parameters  The scattering matrix over the sweep, or no value to clear it.
 * @note    The result is dropped on the next change, since it no longer matches the circuit.
 */
void ResultStore::SetSParameters(std::optional<Core::SParameters> s_parameters) {
    m_SParameters = std::move(s_parameters);
    ++m_SParametersVersion;
}

/**
 * @brief   Returns the last S-parameter analysis run for the current schematic.
 * @return  The scattering matrix, or no value when there was no analysis since the last change.
 */
const std::optional<Core::SParameters> &ResultStore::GetSParameters() const {
    return m_SParameters;
}

/**
 * @brief   Returns a number that changes whenever an S-parameter result is stored.
 * @return  The S-parameter version; compare it with a stored one to know whether the result was replaced.
 */
std::size_t ResultStore::GetSParametersVersion() const {
    return m_SParametersVersion;
}

/**
 * @brief   Stores the result of a truth table analysis of the current schematic.
 * @param[in] truth_table  The rows of the table, or no value to clear it.
 * @note    The result is dropped on the next change, since it no longer matches the circuit.
 */
void ResultStore::SetTruthTable(std::optional<Core::TruthTable> truth_table) {
    m_TruthTable = std::move(truth_table);
    ++m_TruthTableVersion;
}

/**
 * @brief   Returns the last truth table simulated for the current schematic.
 * @return  The truth table, or no value when there was no simulation since the last change.
 */
const std::optional<Core::TruthTable> &ResultStore::GetTruthTable() const {
    return m_TruthTable;
}

/**
 * @brief   Returns a number that changes whenever a truth table result is stored.
 * @return  The truth table version; compare it with a stored one to know whether the result was replaced.
 */
std::size_t ResultStore::GetTruthTableVersion() const {
    return m_TruthTableVersion;
}

/**
 * @brief   Stores the result of a harmonic balance analysis of the current schematic.
 * @param[in] harmonic_balance  The harmonic spectra and reconstructed waveforms, or no value to clear it.
 * @note    The result is dropped on the next change, since it no longer matches the circuit.
 */
void ResultStore::SetHarmonicBalance(std::optional<Core::HarmonicBalance> harmonic_balance) {
    if (harmonic_balance) {
        SetPowerSweep(std::nullopt);
        SetLoadPull(std::nullopt);
    }
    m_HarmonicBalance = std::move(harmonic_balance);
    ++m_HarmonicBalanceVersion;
}

/**
 * @brief   Returns the last harmonic balance analysis run for the current schematic.
 * @return  The harmonic balance result, or no value when there was no simulation since the last change.
 */
const std::optional<Core::HarmonicBalance> &ResultStore::GetHarmonicBalance() const {
    return m_HarmonicBalance;
}

/**
 * @brief   Returns a number that changes whenever a harmonic balance result is stored.
 * @return  The harmonic balance version; compare it with a stored one to know whether the result was replaced.
 */
std::size_t ResultStore::GetHarmonicBalanceVersion() const {
    return m_HarmonicBalanceVersion;
}

/**
 * @brief   Stores the power sweep a harmonic balance made, in place of a single balance.
 * @param[in] power_sweep  The response at each input power and the 1 dB compression point, or no value to clear it.
 * @note    The result is dropped on the next change, since it no longer matches the circuit. Storing one drops the
 *          single balance and the load-pull, since the harmonic balance has one result at a time.
 */
void ResultStore::SetPowerSweep(std::optional<Core::PowerSweep> power_sweep) {
    if (power_sweep) {
        SetHarmonicBalance(std::nullopt);
        SetLoadPull(std::nullopt);
    }
    m_PowerSweep = std::move(power_sweep);
    ++m_PowerSweepVersion;
}

/**
 * @brief   Adds a point to the power sweep being made, which starts it when there is none, marked as not complete.
 * @param[in] point  The point that has just converged; the finished sweep replaces all of them with its own.
 */
void ResultStore::AppendPowerSweepPoint(const Core::PowerSweepPoint &point) {
    if (!m_PowerSweep) {
        SetPowerSweep(Core::PowerSweep{.IsComplete = false});
    }
    if (m_PowerSweep) {
        m_PowerSweep->Points.push_back(point);
        ++m_PowerSweepVersion;
    }
}

/**
 * @brief   Returns the last power sweep run for the current schematic.
 * @return  The power sweep, or no value when the last harmonic balance solved the circuit once or none ran since the
 *          last change.
 */
const std::optional<Core::PowerSweep> &ResultStore::GetPowerSweep() const {
    return m_PowerSweep;
}

/**
 * @brief   Returns a number that changes whenever a power sweep is stored or grows by a point.
 * @return  The power sweep version; compare it with a stored one to know whether the result changed.
 */
std::size_t ResultStore::GetPowerSweepVersion() const {
    return m_PowerSweepVersion;
}

/**
 * @brief   Stores the load-pull a harmonic balance made, in place of a single balance.
 * @param[in] load_pull  The response at each load of the grid, or no value to clear it.
 * @note    The result is dropped on the next change, since it no longer matches the circuit. Storing one drops the
 *          single balance and the power sweep, since the harmonic balance has one result at a time.
 */
void ResultStore::SetLoadPull(std::optional<Core::LoadPull> load_pull) {
    if (load_pull) {
        SetHarmonicBalance(std::nullopt);
        SetPowerSweep(std::nullopt);
    }
    m_LoadPull = std::move(load_pull);
    ++m_LoadPullVersion;
}

/**
 * @brief   Adds a load to the load-pull being made, which starts it when there is none, marked as not complete.
 * @param[in] point  The load that has just converged; the finished load-pull replaces all of them with its own.
 * @note    A load-pull started this way knows its points only, not its grid, until the finished one arrives.
 */
void ResultStore::AppendLoadPullPoint(const Core::LoadPullPoint &point) {
    if (!m_LoadPull) {
        SetLoadPull(Core::LoadPull{.IsComplete = false});
    }
    if (m_LoadPull) {
        m_LoadPull->Points.push_back(point);
        ++m_LoadPullVersion;
    }
}

/**
 * @brief   Returns the last load-pull run for the current schematic.
 * @return  The load-pull, or no value when the last harmonic balance did something else or none ran since the last
 *          change.
 */
const std::optional<Core::LoadPull> &ResultStore::GetLoadPull() const {
    return m_LoadPull;
}

/**
 * @brief   Returns a number that changes whenever a load-pull is stored or grows by a load.
 * @return  The load-pull version; compare it with a stored one to know whether the result changed.
 */
std::size_t ResultStore::GetLoadPullVersion() const {
    return m_LoadPullVersion;
}

/**
 * @brief   Stores the result of a loop stability (.stb) analysis of the current schematic.
 * @param[in] loop_stability  The bilateral loop gain and stability margins, or no value to clear it.
 * @note    The result is dropped on the next change, since it no longer matches the circuit.
 */
void ResultStore::SetLoopStability(std::optional<Core::LoopStability> loop_stability) {
    m_LoopStability = std::move(loop_stability);
    ++m_LoopStabilityVersion;
}

/**
 * @brief   Returns the last loop stability analysis run for the current schematic.
 * @return  The loop stability result, or no value when there was no simulation since the last change.
 */
const std::optional<Core::LoopStability> &ResultStore::GetLoopStability() const {
    return m_LoopStability;
}

/**
 * @brief   Returns a number that changes whenever a loop stability result is stored.
 * @return  The loop stability version; compare it with a stored one to know whether the result was replaced.
 */
std::size_t ResultStore::GetLoopStabilityVersion() const {
    return m_LoopStabilityVersion;
}

/**
 * @brief   Tells whether an analysis has a result for the current schematic.
 * @param[in] analysis  Analysis to check.
 * @return  True when its result is stored; the sensitivity analysis has one when either its DC or its AC result is,
 *          the harmonic balance when its single balance, its power sweep or its load-pull is.
 */
bool ResultStore::HasResult(const Analysis analysis) const {
    switch (analysis) {
    case Analysis::OPERATING_POINT:
        return m_OperatingPoint.has_value();
    case Analysis::TRANSIENT:
        return m_Transient.has_value();
    case Analysis::AC_SWEEP:
        return m_ACSweep.has_value();
    case Analysis::DC_SWEEP:
        return m_DCSweep.has_value();
    case Analysis::NOISE:
        return m_Noise.has_value();
    case Analysis::TRANSFER_FUNCTION:
        return m_TransferFunction.has_value();
    case Analysis::SENSITIVITY:
        return m_Sensitivity.has_value() || m_ACSensitivity.has_value();
    case Analysis::POLE_ZERO:
        return m_PoleZero.has_value();
    case Analysis::S_PARAMETERS:
        return m_SParameters.has_value();
    case Analysis::TRUTH_TABLE:
        return m_TruthTable.has_value();
    case Analysis::HARMONIC_BALANCE:
        return m_HarmonicBalance.has_value() || m_PowerSweep.has_value() || m_LoadPull.has_value();
    case Analysis::LOOP_STABILITY:
        return m_LoopStability.has_value();
    default:
        return false;
    }
}

/**
 * @brief   Clears the result of an analysis, as storing no value would, so its version changes.
 * @param[in] analysis  Analysis whose result goes; for the sensitivity analysis, both the DC and the AC result, for
 *                      the harmonic balance, the single balance, the power sweep and the load-pull.
 */
void ResultStore::Clear(const Analysis analysis) {
    switch (analysis) {
    case Analysis::OPERATING_POINT:
        SetOperatingPoint(std::nullopt);
        break;
    case Analysis::TRANSIENT:
        SetTransient(std::nullopt);
        break;
    case Analysis::AC_SWEEP:
        SetACSweep(std::nullopt);
        break;
    case Analysis::DC_SWEEP:
        SetDCSweep(std::nullopt);
        break;
    case Analysis::NOISE:
        SetNoise(std::nullopt);
        break;
    case Analysis::TRANSFER_FUNCTION:
        SetTransferFunction(std::nullopt);
        break;
    case Analysis::SENSITIVITY:
        SetSensitivity(std::nullopt);
        SetACSensitivity(std::nullopt);
        break;
    case Analysis::POLE_ZERO:
        SetPoleZero(std::nullopt);
        break;
    case Analysis::S_PARAMETERS:
        SetSParameters(std::nullopt);
        break;
    case Analysis::TRUTH_TABLE:
        SetTruthTable(std::nullopt);
        break;
    case Analysis::HARMONIC_BALANCE:
        SetHarmonicBalance(std::nullopt);
        SetPowerSweep(std::nullopt);
        SetLoadPull(std::nullopt);
        break;
    case Analysis::LOOP_STABILITY:
        SetLoopStability(std::nullopt);
        break;
    default:
        break;
    }
}

/**
 * @brief   Lists the warnings the result of an analysis carries, such as a transistor past its maximum voltage or the
 *          combinations of a truth table that have no operating point.
 * @param[in] analysis  Analysis whose result is read.
 * @return  The warnings, or none when the analysis has no result or its kind of result carries no warnings; the
 *          sensitivity analysis reads those of its AC result, as the DC one has none.
 */
std::vector<std::string> ResultStore::GetWarnings(const Analysis analysis) const {
    switch (analysis) {
    case Analysis::OPERATING_POINT:
        return ListWarnings(m_OperatingPoint);
    case Analysis::TRANSIENT:
        return ListWarnings(m_Transient);
    case Analysis::SENSITIVITY:
        return ListWarnings(m_ACSensitivity);
    case Analysis::POLE_ZERO:
        return ListWarnings(m_PoleZero);
    case Analysis::S_PARAMETERS:
        return ListWarnings(m_SParameters);
    case Analysis::TRUTH_TABLE:
        return ListWarnings(m_TruthTable);
    case Analysis::HARMONIC_BALANCE:
        if (m_LoadPull) {
            return m_LoadPull->Warnings;
        }
        return m_PowerSweep ? m_PowerSweep->Warnings : ListWarnings(m_HarmonicBalance);
    case Analysis::LOOP_STABILITY:
        return ListWarnings(m_LoopStability);
    case Analysis::AC_SWEEP:
    case Analysis::DC_SWEEP:
    case Analysis::NOISE:
    case Analysis::TRANSFER_FUNCTION:
    default:
        return {};
    }
}

/**
 * @brief   Stores diagnostic markers for the current circuit so schematic overlays can highlight offending nodes and
 *          components.
 * @param[in] markers  Active diagnostic highlights from the latest run.
 */
void ResultStore::SetDiagnosticMarkers(std::vector<DiagnosticMarker> markers) {
    m_DiagnosticMarkers = std::move(markers);
}

/**
 * @brief   Returns the diagnostic markers active for the current circuit.
 * @return  The list of markers, empty before any run with targets or after a circuit edit.
 */
const std::vector<DiagnosticMarker> &ResultStore::GetDiagnosticMarkers() const {
    return m_DiagnosticMarkers;
}

/**
 * @brief   Drops the table of a Monte Carlo analysis, which no longer matches the traces next to it.
 */
void ResultStore::ClearMonteCarlo() {
    if (m_MonteCarlo) {
        m_MonteCarlo.reset();
        ++m_MonteCarloVersion;
    }
}

} // namespace GUI
