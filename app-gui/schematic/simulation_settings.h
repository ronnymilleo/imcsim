/**
 * @file    simulation_settings.h
 * @brief   Settings of every analysis, saved with the schematic.
 */

#ifndef IMCSIM_SIMULATION_SETTINGS_H
#define IMCSIM_SIMULATION_SETTINGS_H

#include "base/helpers.h"
#include "circuit/solver_options.h"
#include "schematic/parameter_step_settings.h"
#include "simulation/monte_carlo.h"
#include "simulation/simulation_backend.h"
#include "simulation/simulator.h"
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace GUI {

/**
 * @enum    Analysis
 * @brief   The analyses imcsim runs, one at a time.
 */
enum class Analysis {
    OPERATING_POINT,
    TRANSIENT,
    AC_SWEEP,
    DC_SWEEP,
    NOISE,
    TRANSFER_FUNCTION,
    SENSITIVITY,
    POLE_ZERO,
    S_PARAMETERS,
    TRUTH_TABLE,
    HARMONIC_BALANCE,
    LOOP_STABILITY
};

constexpr std::size_t ANALYSIS_COUNT = 12;

/// Every analysis, in the order of the enum, for the lists that show them all; built from the count, so a new analysis
/// joins it.
constexpr std::array<Analysis, ANALYSIS_COUNT> ALL_ANALYSES = [] {
    std::array<Analysis, ANALYSIS_COUNT> analyses{};
    for (std::size_t index = 0; index < ANALYSIS_COUNT; ++index) {
        analyses[index] = static_cast<Analysis>(index);
    }
    return analyses;
}();

/**
 * @enum    SensitivityKind
 * @brief   What the sensitivity analysis measures: the DC voltage of a node, or its response to an AC source across
 *          frequency.
 */
enum class SensitivityKind {
    DC,
    AC
};

/// Wall seconds a live transient takes to cover its stop time, at first.
constexpr double DEFAULT_LIVE_SECONDS = 10.0;
/// Fewest wall seconds the user may set.
constexpr double MIN_LIVE_SECONDS = 2.0;
/// Most wall seconds the user may set.
constexpr double MAX_LIVE_SECONDS = 60.0;
/// A live transient goes on until it is stopped, up to an hour on the clock or the most time steps a transient may
/// span, whichever comes first: ngspice keeps every point it makes and cannot drop the old ones, so its memory grows
/// with the run.
constexpr double LIVE_RUN_LIMIT_SECONDS = 3600.0;

/**
 * @struct  MonteCarloYield
 * @brief   The specification a Monte Carlo analysis counts its runs against: one measured column within two bounds.
 * @details Column indexes the columns of the Monte Carlo table, which the measured quantities of the analysis define;
 *          a run passes when its value lies from Min to Max, both included. A run that failed to converge never passes.
 */
struct MonteCarloYield {
    bool Enabled = false;
    int Column = 0;
    double Min = 0.0;
    double Max = 0.0;

    /**
     * @brief   Checks whether two MonteCarloYield instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const MonteCarloYield &) const = default;
};

/**
 * @struct  AudioQualitySettings
 * @brief   Reconstruction for the next WAV import and the shared Listen and WAV export filter default.
 */
struct AudioQualitySettings {
    bool IsInputBandLimited = false;
    bool IsOutputAntiAliased = false;

    /// \return True when the WAV import preference and the output filter default both match.
    bool operator==(const AudioQualitySettings &) const = default;
};

/**
 * @struct  SimulationSettings
 * @brief   Which analysis Run starts, and how each one runs: transient times, AC range, DC sweep sources and
 *          ranges, the input source and output node of the noise, transfer function and pole-zero analyses, the output
 *          node of the sensitivity analysis and its AC input and range, the logic inputs of the truth table, and how
 *          long a live transient lasts, and the options of the solver.
 * @details The operating point has no settings. A sweep, noise or transfer function source that is empty, or that
 *          left the circuit, is replaced by a default when the analysis runs, so the stored name is never rewritten
 *          behind the user. The noise, transfer function, pole-zero and sensitivity outputs are kept as points of their
 * node, as the voltage probes are, since node numbers change with any edit; one that no longer lies on a node also
 * falls back to a default. The truth table reads the voltages the schematic measures, so it keeps no outputs of its
 * own.
 */
struct SimulationSettings {
    Analysis Selected = Analysis::TRANSIENT;
    Core::TransientSettings Transient;
    AudioQualitySettings AudioQuality;
    /// Wall seconds a live transient takes to cover the stop time, which is the stretch it shows, whatever the circuit.
    double LiveSeconds = DEFAULT_LIVE_SECONDS;
    Core::ACSweepSettings ACSweep;
    Core::SweepRange SweptRange;
    Core::SweepRange SteppedRange{.Start = 0.0, .Stop = 5.0, .Step = 1.0}; ///< Keeps its values while stepping is off.
    bool StepSource = false;
    Core::ACSweepSettings NoiseRange{.StartFrequency = 10.0, .StopFrequency = 100e3, .PointsPerDecade = 20};
    std::string NoiseSource;
    std::optional<GridPoint> NoiseOutput;
    std::string TransferFunctionSource;
    std::optional<GridPoint> TransferFunctionOutput;
    std::optional<GridPoint> SensitivityOutput;
    /// Whether the sensitivity analysis measures the DC voltage or the AC response of its output.
    SensitivityKind SensitivityType = SensitivityKind::DC;
    /// Input of the AC kind of the sensitivity analysis; its output is the one of the DC kind.
    std::string ACSensitivitySource;
    Core::ACSweepSettings ACSensitivityRange{.StartFrequency = 10.0, .StopFrequency = 100e3, .PointsPerDecade = 20};
    std::string PoleZeroSource;
    std::optional<GridPoint> PoleZeroOutput;
    /// Frequency range of the S-parameter analysis; its ports are pin markers of the schematic, so it has no sources.
    Core::SParameterSettings SParameters;
    /// Logic inputs the truth table varies; none listed, or none left in the circuit, means every logic input.
    std::vector<std::string> TruthTableInputs;
    /// Fundamental frequency, harmonic count and oversampling samples of the harmonic balance analysis.
    Core::HarmonicBalanceSettings HarmonicBalance;
    /// Loop probe and logarithmic frequency sweep of the loop stability (.stb) analysis.
    Core::LoopStabilitySettings LoopStability;
    /// Runs the transient, AC sweep or DC sweep once per value of a part or of the temperature.
    ParameterStepSettings ParameterStep;
    /// A second stepped dimension: with its Enabled on together with ParameterStep's, the analysis runs once per pair
    /// of the two parameters' values, a grid. The two parameters must differ.
    ParameterStepSettings ParameterStep2;
    /// Runs the transient, AC sweep or DC sweep once with the nominal values and then with values drawn within the
    /// tolerances of the parts; the step and Monte Carlo are never both on.
    Core::MonteCarloSettings MonteCarlo;
    MonteCarloYield Yield; ///< The specification the runs of a Monte Carlo analysis are counted against, when on.
    /// Tolerances, integration method and nominal temperature of every analysis, on both engines.
    Core::SolverOptions Solver;

    /**
     * @brief   Checks whether two SimulationSettings instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const SimulationSettings &) const = default;
};

// Names
const char *GetAnalysisName(Analysis analysis);

// Backend kinds
Core::AnalysisKind ToKind(Analysis analysis);

// Live runs
bool IsValidLiveSeconds(double seconds);

// Run modes
bool IsRepeatable(Analysis analysis);
bool IsMonteCarloRun(const SimulationSettings &settings);

} // namespace GUI

#endif // IMCSIM_SIMULATION_SETTINGS_H
