/**
 * @file    analyses.h
 * @brief   Declarations of simulation analyses and configurations for Nodalys.
 */

#ifndef NODALYS_ANALYSES_H
#define NODALYS_ANALYSES_H

#include "nodalys/results.h"
#include "nodalys/types.h"
#include <complex>
#include <cstddef>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Nodalys {

class Circuit;

/**
 * @enum    FrequencySweepType
 * @brief   Frequency spacing mode for AC, noise, AC sensitivity and S-parameter frequency sweeps.
 */
enum class FrequencySweepType {
    LINEAR,
    DECADE,
    OCTAVE
};

/**
 * @enum    MixingTruncation
 * @brief   Which mixing products \f$m_1 f_1 + m_2 f_2\f$ a two-tone harmonic balance keeps.
 */
enum class MixingTruncation {
    DIAMOND, ///< \f$|m_1| + |m_2| \le N\f$: every product up to an order, the usual set for intermodulation.
    BOX      ///< \f$|m_1| \le N_1\f$ and \f$|m_2| \le N_2\f$: each tone up to its own harmonic.
};

// Solver control

/**
 * @struct  ConvergenceOptions
 * @brief   Numerical tolerances and iteration limits for Newton-Raphson and LTE step control.
 */
struct ConvergenceOptions {
    double RelTol = 1e-3;
    double VoltageAbsTol = 1e-6;
    double CurrentAbsTol = 1e-12;
    int MaxIterations = 150;
    double Gmin = 1e-12;
    int GminSteps = 10;
    int SourceSteps = 10;
    double NormalStepFactor = 2.0;
    double MaxStepFactor = 8.0;
    double CutbackFactor = 0.125;
    /// Receives one record per Newton iteration when non-null; the operating point entries set it to keep the trace
    /// of the solve. Null leaves the loop untouched, as every batch and transient step runs it.
    std::vector<NewtonIteration> *Trace = nullptr;
};

/**
 * @struct  RunMonitor
 * @brief   Asynchronous control and streaming callbacks for interactive/live simulation.
 */
struct RunMonitor {
    std::function<bool()> ShouldStop = nullptr;
    std::function<void(double progress)> OnProgress = nullptr;
    std::function<std::vector<LiveChange>()> TakeLiveChanges = nullptr;
    std::function<void(const TransientResult &chunk)> PostTransientChunk = nullptr;
    /// Receives the AC sweep made so far, in frequency order, from the worker thread; each call replaces the previous
    /// partial result, and the returned result is the whole sweep. Empty when the caller does not stream.
    std::function<void(const AcSweepResult &partial)> PostAcChunk = nullptr;
    /// Receives the DC sweep made so far, from the worker thread; each call replaces the previous partial result.
    /// With a stepped source the partial holds the completed curves plus the current one, which may be partial.
    std::function<void(const DcSweepResult &partial)> PostDcChunk = nullptr;
    /// Simulated seconds after which a chunk ends, besides the clock interval; 0 ends chunks by the clock only.
    double ChunkSpan = 0.0;
    /// Returns the simulated seconds for the next chunk when chunk length changes during a run, or empty to use
    /// ChunkSpan.
    std::function<double()> NextChunkSpan = nullptr;
    /// Called after each chunk with the simulated time reached; it may block, to pace a live run or hold it while
    /// paused, and returns false to stop the run.
    std::function<bool(double time)> AfterChunk = nullptr;
    /// Upper bound on the worker team of this run, or 0 for the hardware concurrency; an outer batch that already
    /// occupies the cores sets 1 so the inner sweep stays serial.
    std::size_t MaxThreads = 0;
};

// Analysis configurations

/**
 * @struct  AcSensitivityConfig
 * @brief   Configuration for small-signal AC sensitivity analysis: the output voltage, the source that drives the
 *          circuit and the frequency range.
 */
struct AcSensitivityConfig {
    int OutputPositiveNode = 0;
    int OutputNegativeNode = 0;
    std::string InputSource; ///< Independent source with an AC magnitude; the others are silent for this analysis.
    double StartFrequency = 1.0;
    double StopFrequency = 1e6;
    /// Points per decade or per octave of a logarithmic sweep, or the points in all of a linear one.
    int PointsPerDecade = 10;
    FrequencySweepType SweepType = FrequencySweepType::DECADE;
};

/**
 * @struct  AcSweepConfig
 * @brief   Configuration for small-signal AC frequency sweep (.ac).
 */
struct AcSweepConfig {
    double StartFrequency = 1.0;
    double StopFrequency = 1e6;
    /// Points per decade or per octave of a logarithmic sweep, or the points in all of a linear one.
    int PointsPerDecade = 10;
    FrequencySweepType SweepType = FrequencySweepType::DECADE;
};

/**
 * @struct  DcSweepConfig
 * @brief   Configuration for a 1D or 2D DC sweep (.dc).
 */
struct DcSweepConfig {
    std::string SweptSource;
    double SweptStart = 0.0;
    double SweptStop = 0.0;
    double SweptStep = 0.0;
    std::string SteppedSource;
    double SteppedStart = 0.0;
    double SteppedStop = 0.0;
    double SteppedStep = 0.0;
};

/**
 * @struct  HarmonicBalanceTone
 * @brief   The second tone of a two-tone harmonic balance and the mixing products it keeps with the first.
 * @details The two tones need not be commensurate. A source follows the tone its frequency is a harmonic of.
 */
struct HarmonicBalanceTone {
    double Frequency = 0.0; ///< Frequency f2 of the second tone in Hz.
    int Harmonics = 3;      ///< Highest harmonic N2 of the second tone in a box truncation; a diamond ignores it.
    MixingTruncation Truncation = MixingTruncation::DIAMOND;

    /**
     * @brief   Compares two second-tone configurations for equality.
     * @return  True when all fields match.
     */
    bool operator==(const HarmonicBalanceTone &) const = default;
};

/**
 * @struct  HarmonicBalanceConfig
 * @brief   Configuration for periodic steady-state Harmonic Balance analysis (.hb).
 * @details With a second tone the balance is quasi-periodic: it solves the mixing products of the two tones, and
 *          Harmonics is the order of those it keeps (the highest \f$|m_1| + |m_2|\f$ in a diamond, the highest
 *          \f$|m_1|\f$ in a box).
 */
struct HarmonicBalanceConfig {
    double FundamentalFrequency = 1e3;             ///< Fundamental frequency f0 in Hz, the first tone f1 of two tones.
    int Harmonics = 8;                             ///< Highest harmonic order H >= 0 (solves DC + harmonics 1..H).
    std::optional<HarmonicBalanceTone> SecondTone; ///< The second tone, or none for a one-tone balance.
    /// Time samples M per period (power of two); 0 chooses >= max(4K, 16) for K harmonics or mixing products.
    int Samples = 0;
    int SourceSteps = 0; ///< Amplitude homotopy steps on failure; 0 uses ConvergenceOptions.SourceSteps.
    /// Asked before each Newton iteration, since one run can take long; returning true stops it with an error.
    std::function<bool()> ShouldStop = nullptr;
};

/**
 * @struct  LoadPullConfig
 * @brief   Configuration for a harmonic balance load-pull: the balance, the ports, the input power and the grid of
 * loads.
 * @details Port 1 is driven as in the power sweep, at a fixed available power. At the fundamental, port 2 is terminated
 *          by the load whose reflection coefficient, against the reference impedance of the port, steps over a square
 *          grid of PointsPerSide by PointsPerSide points across the disc of radius GridRadius around GridCenter; the
 *          points outside the disc are left out. At DC and at the harmonics, port 2 is terminated by its reference
 *          impedance, as every other port is at every frequency.
 */
struct LoadPullConfig {
    HarmonicBalanceConfig Balance; ///< Fundamental, harmonics, samples and the stop callback, asked between loads too.
    double InputPowerDbm = 0.0;    ///< Power the source of port 1 makes available.
    std::complex<double> GridCenter; ///< Reflection coefficient at the center of the grid.
    double GridRadius = 0.9;         ///< Largest distance of a load from the center, in reflection coefficient.
    int PointsPerSide = 15;          ///< Points across the diameter of the disc, along each axis.
    std::vector<CircuitPort> Ports;  ///< The ports, or empty for those of the circuit.
    /// Receives each load as soon as it converges, on the thread of the load-pull, or empty.
    std::function<void(const LoadPullPoint &point)> OnPoint = nullptr;
};

/**
 * @struct  LoopStabilityConfig
 * @brief   Configuration for bilateral small-signal loop stability analysis (.stb).
 */
struct LoopStabilityConfig {
    std::string ProbeSource; ///< Zero-volt voltage source placed in series with the feedback loop.
    double StartFrequency = 1.0;
    double StopFrequency = 10e6;
    /// Points per decade or per octave of a logarithmic sweep, or the points in all of a linear one.
    int PointsPerDecade = 20;
    FrequencySweepType SweepType = FrequencySweepType::DECADE;
};

/**
 * @struct  NoiseConfig
 * @brief   Configuration for small-signal AC noise analysis (.noise).
 */
struct NoiseConfig {
    int OutputPositiveNode = 0; ///< Positive terminal of the output voltage (0 for ground).
    int OutputNegativeNode = 0; ///< Negative terminal of the output voltage (0 for ground).
    std::string InputSource;
    double StartFrequency = 1.0;
    double StopFrequency = 1e6;
    /// Points per decade or per octave of a logarithmic sweep, or the points in all of a linear one.
    int PointsPerDecade = 10;
    FrequencySweepType SweepType = FrequencySweepType::DECADE;
};

/**
 * @struct  PoleZeroConfig
 * @brief   Configuration for small-signal pole-zero analysis (.pz).
 */
struct PoleZeroConfig {
    int OutputNode = 0;
    std::string InputSource;
    bool FindPoles = true;
    bool FindZeros = true;
};

/**
 * @struct  PowerSweepConfig
 * @brief   Configuration for a harmonic balance power sweep: the balance, the ports and the range of input powers.
 * @details Port 1 is the input: a source behind the reference impedance of port 1 drives it with a fundamental sine (or
 *          two equal-amplitude tones when Balance.SecondTone is set), its available power per tone stepping from
 *          StartPowerDbm to StopPowerDbm. Port 2 is the output, its reference impedance the load. Every port is
 *          terminated by its reference impedance.
 */
struct PowerSweepConfig {
    HarmonicBalanceConfig Balance; ///< Fundamental, harmonics, samples and the stop callback, asked between points too.
    double StartPowerDbm = -30.0;
    double StopPowerDbm = 10.0;
    double StepPowerDbm = 1.0;
    std::vector<CircuitPort> Ports; ///< The ports, or empty for those of the circuit.
    /// Receives each point as soon as it converges, on the thread of the sweep, or empty.
    std::function<void(const PowerSweepPoint &point)> OnPoint = nullptr;
};

/**
 * @struct  SParameterConfig
 * @brief   Configuration for multiport small-signal scattering parameter analysis (.sp).
 */
struct SParameterConfig {
    FrequencySweepType SweepType = FrequencySweepType::DECADE;
    double StartFrequency = 1e6;
    double StopFrequency = 1e9;
    int Points = 100;
    std::vector<CircuitPort> Ports;
};

/**
 * @struct  SensitivityConfig
 * @brief   Configuration for small-signal DC sensitivity analysis (.sens).
 */
struct SensitivityConfig {
    int OutputPositiveNode = 0;
    int OutputNegativeNode = 0;
};

/**
 * @struct  TransferFunctionConfig
 * @brief   Configuration for small-signal DC transfer function (.tf).
 */
struct TransferFunctionConfig {
    std::string InputSource;
    int OutputPositiveNode = 0;
    int OutputNegativeNode = 0;
};

/**
 * @struct  TransientConfig
 * @brief   Configuration for time-domain transient analysis (.tran).
 */
struct TransientConfig {
    double StopTime = 0.0;
    double TimeStep = 0.0;
    double MaxStep = 0.0;
    bool UseInitialConditions = false;
    IntegrationMethod Method = IntegrationMethod::TRAPEZOIDAL;
    unsigned int Seed = 0; ///< Seed for TRNOISE and TRRANDOM sources; 0 draws a new sequence on each run.
};

// Top-level analysis entry points
[[nodiscard]] std::expected<AcSweepResult, std::string>
ComputeACSweep(const Circuit &circuit,
               const AcSweepConfig &config,
               const ConvergenceOptions &options = {},
               std::vector<DiagnosticMessage> *messages = nullptr,
               const RunMonitor &monitor = {});

[[nodiscard]] std::expected<AcSensitivityResult, std::string>
ComputeAcSensitivity(const Circuit &circuit,
                     const AcSensitivityConfig &config,
                     const ConvergenceOptions &options = {},
                     std::vector<DiagnosticMessage> *messages = nullptr);

[[nodiscard]] std::expected<DcSweepResult, std::string>
ComputeDCSweep(const Circuit &circuit,
               const DcSweepConfig &config,
               const ConvergenceOptions &options = {},
               std::vector<DiagnosticMessage> *messages = nullptr,
               const RunMonitor &monitor = {});

[[nodiscard]] std::expected<HarmonicBalanceResult, std::string>
ComputeHarmonicBalance(const Circuit &circuit,
                       const HarmonicBalanceConfig &config,
                       const ConvergenceOptions &options = {},
                       std::vector<DiagnosticMessage> *messages = nullptr);

[[nodiscard]] std::expected<PowerSweepResult, std::string>
ComputeHarmonicBalancePowerSweep(const Circuit &circuit,
                                 const PowerSweepConfig &config,
                                 const ConvergenceOptions &options = {},
                                 std::vector<DiagnosticMessage> *messages = nullptr);

[[nodiscard]] std::expected<LoadPullResult, std::string>
ComputeHarmonicBalanceLoadPull(const Circuit &circuit,
                               const LoadPullConfig &config,
                               const ConvergenceOptions &options = {},
                               std::vector<DiagnosticMessage> *messages = nullptr);

[[nodiscard]] std::expected<LoopStabilityResult, std::string>
ComputeLoopStability(const Circuit &circuit,
                     const LoopStabilityConfig &config,
                     const ConvergenceOptions &options = {},
                     std::vector<DiagnosticMessage> *messages = nullptr);

[[nodiscard]] std::expected<NoiseResult, std::string> ComputeNoise(const Circuit &circuit,
                                                                   const NoiseConfig &config,
                                                                   const ConvergenceOptions &options = {},
                                                                   std::vector<DiagnosticMessage> *messages = nullptr);

[[nodiscard]] std::expected<OperatingPointResult, std::string>
ComputeOperatingPoint(const Circuit &circuit,
                      const ConvergenceOptions &options = {},
                      std::vector<DiagnosticMessage> *messages = nullptr);

[[nodiscard]] std::expected<PoleZeroResult, std::string>
ComputePoleZero(const Circuit &circuit,
                const PoleZeroConfig &config,
                const ConvergenceOptions &options = {},
                std::vector<DiagnosticMessage> *messages = nullptr);

[[nodiscard]] std::expected<SParameterResult, std::string>
ComputeSParameters(const Circuit &circuit,
                   const SParameterConfig &config,
                   const ConvergenceOptions &options = {},
                   std::vector<DiagnosticMessage> *messages = nullptr);

[[nodiscard]] std::expected<SensitivityResult, std::string>
ComputeSensitivity(const Circuit &circuit,
                   const SensitivityConfig &config,
                   const ConvergenceOptions &options = {},
                   std::vector<DiagnosticMessage> *messages = nullptr);

[[nodiscard]] std::expected<TransferFunctionResult, std::string>
ComputeTransferFunction(const Circuit &circuit,
                        const TransferFunctionConfig &config,
                        const ConvergenceOptions &options = {},
                        std::vector<DiagnosticMessage> *messages = nullptr);

[[nodiscard]] std::expected<TransientResult, std::string>
ComputeTransient(const Circuit &circuit,
                 const TransientConfig &config,
                 bool has_initial_conditions = false,
                 const RunMonitor &monitor = {},
                 const ConvergenceOptions &options = {},
                 std::vector<DiagnosticMessage> *messages = nullptr);

} // namespace Nodalys

#endif // NODALYS_ANALYSES_H
