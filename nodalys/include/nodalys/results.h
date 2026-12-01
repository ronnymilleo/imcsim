/**
 * @file    results.h
 * @brief   Output data structures for Nodalys numerical simulation analyses.
 */

#ifndef NODALYS_RESULTS_H
#define NODALYS_RESULTS_H

#include <algorithm>
#include <cmath>
#include <complex>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace Nodalys {

/// A square complex matrix of the ports at one frequency, row by row.
using PortMatrix = std::vector<std::complex<double>>;

/**
 * @enum    SensitivityParameter
 * @brief   Which value of an element a sensitivity is taken with respect to.
 */
enum class SensitivityParameter {
    RESISTANCE,
    CAPACITANCE,
    INDUCTANCE,
    VOLTAGE, ///< DC value of a voltage source.
    CURRENT, ///< DC value of a current source.
    GAIN     ///< Gain of a controlled source.
};

// Shared result records

/**
 * @struct  AcElementSensitivity
 * @brief   How the complex output of an AC analysis changes with the value of one element, at every frequency.
 * @details Derivatives are \f$\partial V / \partial p\f$ in volts per unit of the value. The two figures are what a
 * user reads: the change of the magnitude in decibels and of the phase in degrees for a 1 % change of the value, none
 * at a frequency where the output is too small for a relative change to mean anything.
 */
struct AcElementSensitivity {
    std::string Name; ///< Lower case name of the element, as the netlist writes it ("r1", "x1.r1" inside a block).
    SensitivityParameter Parameter = SensitivityParameter::RESISTANCE;
    double Value = 0.0; ///< Value of the element: ohms, farads, henries, volts, amperes or the gain.
    std::vector<std::complex<double>> Derivatives;
    std::vector<std::optional<double>> MagnitudeDecibelsPerPercent;
    std::vector<std::optional<double>> PhaseDegreesPerPercent;
};

/**
 * @struct  ComponentCurrent
 * @brief   Current through one circuit component at the DC operating point.
 */
struct ComponentCurrent {
    std::string Name;
    double Current = 0.0;
};

/**
 * @struct  ComponentPhasors
 * @brief   Complex peak harmonic phasors for one monitored component current (indexed 0..H).
 */
struct ComponentPhasors {
    std::string Name;
    std::vector<std::complex<double>> Phasors;
};

/**
 * @struct  ComponentTrace
 * @brief   A series of numerical values for one component across sweep/time steps.
 */
struct ComponentTrace {
    std::string Name;
    std::vector<double> Values;
};

/**
 * @struct  CompressionPoint
 * @brief   Where the gain of a power sweep has fallen by 1 dB from its small-signal value.
 * @details The output power is the input power plus the compressed gain, so the two read the same point.
 */
struct CompressionPoint {
    double InputPowerDbm = 0.0;
    double OutputPowerDbm = 0.0;
};

/**
 * @struct  DcSweepCurve
 * @brief   A single curve of a DC sweep for one value of the stepped source.
 */
struct DcSweepCurve {
    double StepValue = 0.0;
    std::vector<std::vector<double>> NodeVoltages;
    std::vector<ComponentTrace> Currents;
};

/**
 * @struct  NoiseContribution
 * @brief   Individual component spectral noise density and integrated total RMS noise.
 */
struct NoiseContribution {
    std::string Name;
    std::vector<double> OutputDensities;
    double OutputTotal = 0.0;
};

/**
 * @struct  PowerSweepPoint
 * @brief   The large-signal response of a two-port at one input power of a harmonic balance power sweep.
 * @details Powers are those of the fundamental, with peak power waves \f$a = (V + Z_0 I) / (2\sqrt{Z_0})\f$ and
 *          \f$b = (V - Z_0 I) / (2\sqrt{Z_0})\f$. The input power is the power the source of port 1 makes available,
 *          \f$|a_1|^2 / 2\f$, which a matched input would take; the output power is the one the fundamental delivers
 *          into the reference impedance of port 2, \f$|b_2|^2 / 2\f$. Their ratio is the transducer gain,
 *          \f$|S_{21}|^2\f$.
 */
struct PowerSweepPoint {
    double InputPowerDbm = 0.0;
    double OutputPowerDbm = 0.0;
    double GainDecibels = 0.0;
    std::complex<double> TransmissionS21; ///< Large-signal \f$b_2 / a_1\f$ at the fundamental.
    double PhaseDegrees = 0.0;            ///< Phase of TransmissionS21, unwrapped along the sweep.
    /// DC power the independent sources of the circuit deliver, \f$-\sum V_{\text{dc}} I_{\text{dc}}\f$, in watts.
    double SupplyPowerWatts = 0.0;
    /// Power-added efficiency \f$(P_{\text{out}} - P_{\text{in}}) / P_{\text{dc}}\f$ in percent; none without DC power.
    std::optional<double> PowerAddedEfficiencyPercent;
    int Iterations = 0; ///< Newton iterations the point took from the one before it.
};

/**
 * @struct  TwoPortNoise
 * @brief   The noise parameters of a two-port at one frequency, port 1 being the input and port 2 the output.
 * @details The noise factor is referred to the standard noise temperature \f$T_0 = 290\f$ K of the source, as IEEE
 *          defines it; the devices of the circuit make their noise at the temperature of the run. The noise figure at
 *          any source reflection \f$\Gamma_s\f$, normalized to the reference impedance \f$Z_0\f$ of port 1, is
 *          \f$F = F_{\min} + \frac{4 R_n}{Z_0} \frac{|\Gamma_s - \Gamma_{\text{opt}}|^2}{(1 - |\Gamma_s|^2)
 *          |1 + \Gamma_{\text{opt}}|^2}\f$. A two-port with no noise source has \f$F = 1\f$ for every source, so its
 *          \f$R_n\f$ is 0 and its \f$\Gamma_{\text{opt}}\f$ is 0 by convention.
 */
struct TwoPortNoise {
    /// Noise figure with a source of the reference impedance of port 1, which reflects nothing, in decibels.
    double NoiseFigureDecibels = 0.0;
    double MinimumNoiseFigureDecibels = 0.0; ///< \f$F_{\min}\f$ in decibels, with the optimum source.
    double NoiseResistanceOhms = 0.0;        ///< \f$R_n\f$, how fast the noise figure grows away from the optimum.
    /// Source reflection that gives \f$F_{\min}\f$, normalized to the reference impedance of port 1.
    std::complex<double> OptimumReflection;
};

// Analysis results

/**
 * @struct  AcSensitivityResult
 * @brief   Small-signal AC sensitivity of an output voltage to every element value, across frequency.
 */
struct AcSensitivityResult {
    int OutputPositiveNode = 0;
    int OutputNegativeNode = 0;
    std::string InputSource;
    std::vector<double> Frequencies;
    /// The output phasor at each frequency, for the AC magnitude of the input source.
    std::vector<std::complex<double>> Output;
    std::vector<AcElementSensitivity> Elements;
    /// What the user should know about the run, such as the frequencies where the output is too small to measure.
    std::vector<std::string> Warnings;
};

/**
 * @struct  AcSweepResult
 * @brief   Small-Signal AC (.ac) frequency response (dB magnitude and unwrapped degrees phase).
 */
struct AcSweepResult {
    std::vector<double> Frequencies;
    std::vector<std::vector<double>> NodeMagnitudesDecibels;
    std::vector<std::vector<double>> NodePhasesDegrees;
    std::vector<ComponentTrace> CurrentMagnitudesDecibels;
    std::vector<ComponentTrace> CurrentPhasesDegrees;
};

/**
 * @struct  DcSweepResult
 * @brief   DC Sweep (.dc) 1D or 2D results.
 */
struct DcSweepResult {
    std::string SweptSource;
    std::string SweptUnit;
    std::vector<double> SweptValues;
    std::string SteppedSource;
    std::string SteppedUnit;
    std::vector<DcSweepCurve> Curves;
};

/**
 * @struct  HarmonicBalanceResult
 * @brief   Periodic steady-state Harmonic Balance (.hb) spectra, one-cycle waveforms, and diagnostics.
 * @details Phasors use peak amplitude convention: \f$x(t) = X_0 + \sum_{k=1}^{H} \text{Re}(X_k e^{j k \omega_0 t})\f$,
 *          where DC (\f$k = 0\f$) has zero imaginary part.
 */
struct HarmonicBalanceResult {
    std::vector<double> Frequencies;
    /// Complex peak phasors indexed [node][harmonic], node 0 is ground.
    std::vector<std::vector<std::complex<double>>> NodePhasors;
    std::vector<ComponentPhasors> CurrentPhasors; ///< Complex peak current phasors per monitored component.
    std::vector<double> Times;                    ///< Reconstructed time points over one period [0, T0).
    /// Reconstructed periodic node voltage waveforms indexed [node][sample].
    std::vector<std::vector<double>> NodeWaveforms;
    std::vector<ComponentTrace> CurrentWaveforms; ///< Reconstructed periodic component current waveforms.
    std::vector<std::string> Warnings;            ///< Diagnostic warnings emitted during analysis.
    int Iterations = 0;
    /// Recovery strategy used when plain Newton did not converge ("", "source stepping", or "gmin stepping").
    std::string Strategy;
};

/**
 * @struct  LoopStabilityResult
 * @brief   Small-signal bilateral loop gain and stability margins (.stb) across frequency.
 * @details `LoopGain` stores the complex return ratio \f$T(j\omega)\f$ under the negative-feedback sign convention
 *          (\f$1 + T(j\omega) = 0\f$ at the stability boundary, critical Nyquist point \f$-1 + j0\f$).
 */
struct LoopStabilityResult {
    std::string ProbeSource;
    std::vector<double> Frequencies;
    std::vector<std::complex<double>> LoopGain;
    std::vector<double> MagnitudesDecibels;
    std::vector<double> PhasesDegrees; ///< Unwrapped continuous phase in degrees.
    /// Frequency where \f$|T(j\omega)|\f$ crosses 0 dB with the smallest phase margin, or empty when none occurs.
    std::optional<double> UnityGainFrequency;
    /// Phase margin \f$180^\circ + \angle T(j\omega_{\text{ugf}})\f$ in degrees at `UnityGainFrequency`, or empty.
    std::optional<double> PhaseMarginDegrees;
    /// Frequency where unwrapped \f$\angle T(j\omega)\f$ crosses \f$-180^\circ\f$ with the smallest gain margin, or
    /// empty.
    std::optional<double> PhaseCrossoverFrequency;
    /// Gain margin \f$-20\log_{10}|T(j\omega_{180})|\f$ in dB at `PhaseCrossoverFrequency`, or empty.
    std::optional<double> GainMarginDecibels;
    std::vector<std::string> Warnings;
};

/**
 * @struct  NoiseResult
 * @brief   Small-Signal AC Noise (.noise) analysis output and input-referred results.
 */
struct NoiseResult {
    int OutputNode = 0;
    std::string InputSource;
    std::string InputUnit;
    std::vector<double> Frequencies;
    std::vector<double> OutputDensities;
    std::vector<double> InputDensities;
    double OutputTotal = 0.0;
    double InputTotal = 0.0;
    std::vector<NoiseContribution> Contributions;
};

/**
 * @struct  OperatingPointResult
 * @brief   DC Operating Point (.op) node voltages and branch currents.
 */
struct OperatingPointResult {
    std::vector<double> NodeVoltages;       ///< Node voltages indexed by NodeId (node 0 is ground and always 0 V).
    std::vector<ComponentCurrent> Currents; ///< Component currents.
    std::vector<std::string> Warnings;      ///< Warnings emitted during solution.
};

/**
 * @struct  PoleZeroResult
 * @brief   Small-Signal Pole-Zero (.pz) finite poles and zeros in rad/s.
 */
struct PoleZeroResult {
    std::vector<std::complex<double>> Poles;
    std::vector<std::complex<double>> Zeros;
    /// What makes the roots doubtful, such as roots that do not rebuild the AC response of the circuit.
    std::vector<std::string> Warnings;
};

/**
 * @struct  PowerSweepResult
 * @brief   Harmonic balance power sweep: the large-signal response at each input power and the 1 dB compression point.
 * @details The small-signal gain the compression is measured from is the gain at the lowest power of the sweep.
 */
struct PowerSweepResult {
    double FundamentalFrequency = 0.0;
    double InputReferenceOhms = 0.0;  ///< Reference impedance of port 1, the input.
    double OutputReferenceOhms = 0.0; ///< Reference impedance of port 2, the output.
    std::vector<PowerSweepPoint> Points;
    /// Interpolated between the two points around it, or none when the gain never falls by 1 dB.
    std::optional<CompressionPoint> OneDecibelCompression;
    std::vector<std::string> Warnings;
    bool IsComplete = true; ///< False when the sweep ended before its last power, stopped or without convergence.
};

/**
 * @struct  SParameterResult
 * @brief   Multiport Scattering Parameters (S-matrix) and derived RF figures of merit across frequency.
 * @details The impedance and admittance matrices are worked out from the S matrix at every frequency. A matrix is
 *          absent at a frequency where the circuit has no finite one: Z of two ports joined by a series element and
 *          nothing else (the ports float), Y of a port shorted to ground. The vectors are empty when a result is built
 *          without them.
 */
struct SParameterResult {
    std::vector<double> Frequencies;
    std::vector<double> ReferenceOhms; ///< Reference impedance in Ohms per port, ordered by 1-based port index.
    /// Flattened complex S-matrix values stored as: [freq_idx][row - 1][col - 1].
    std::vector<std::complex<double>> Values;
    /// Impedance matrix Z in ohms of each frequency, or none where no finite one exists.
    std::vector<std::optional<PortMatrix>> ImpedanceMatrices;
    /// Admittance matrix Y in siemens of each frequency, or none where no finite one exists.
    std::vector<std::optional<PortMatrix>> AdmittanceMatrices;
    /// Noise parameters of a two-port at each frequency, or none where they do not exist (no admittance matrix, or
    /// nothing reaches port 2 from port 1); empty for any other number of ports.
    std::vector<std::optional<TwoPortNoise>> NoiseParameters;
    std::vector<std::string> Warnings; ///< Diagnostic warnings.

    /**
     * @brief   Returns the number of configured RF ports.
     * @return  Port count.
     */
    int GetPortCount() const { return static_cast<int>(ReferenceOhms.size()); }

    /**
     * @brief   Reads scattering parameter \f$S_{\text{row},\text{column}}\f$ at one frequency point.
     * @param[in] frequency_idx  Zero-based index into `Frequencies`.
     * @param[in] row            One-based destination port index.
     * @param[in] column         One-based source port index.
     * @return  Complex scattering parameter.
     */
    std::complex<double> Get(const std::size_t frequency_idx, const int row, const int column) const {
        const auto ports = static_cast<std::size_t>(GetPortCount());
        return Values[(frequency_idx * ports + static_cast<std::size_t>(row - 1)) * ports
                      + static_cast<std::size_t>(column - 1)];
    }

    /**
     * @brief   Reads impedance parameter \f$Z_{\text{row},\text{column}}\f$ at one frequency point.
     * @param[in] frequency_idx  Zero-based index into `Frequencies`.
     * @param[in] row            One-based port row index.
     * @param[in] column         One-based port column index.
     * @return  Complex impedance in Ohms, or empty when no finite Z matrix exists at that frequency.
     */
    [[nodiscard]] std::optional<std::complex<double>>
    Impedance(const std::size_t frequency_idx, const int row, const int column) const {
        return ReadMatrix(ImpedanceMatrices, frequency_idx, row, column);
    }

    /**
     * @brief   Reads admittance parameter \f$Y_{\text{row},\text{column}}\f$ at one frequency point.
     * @param[in] frequency_idx  Zero-based index into `Frequencies`.
     * @param[in] row            One-based port row index.
     * @param[in] column         One-based port column index.
     * @return  Complex admittance in Siemens, or empty when no finite Y matrix exists at that frequency.
     */
    [[nodiscard]] std::optional<std::complex<double>>
    Admittance(const std::size_t frequency_idx, const int row, const int column) const {
        return ReadMatrix(AdmittanceMatrices, frequency_idx, row, column);
    }

    /**
     * @brief   Computes port return loss \f$-20 \log_{10} |S_{pp}|\f$ in dB at one frequency point.
     * @param[in] frequency_idx  Zero-based index into `Frequencies`.
     * @param[in] port           One-based port index.
     * @return  Return loss in dB, or empty when \f$|S_{pp}|\f$ is effectively zero.
     */
    [[nodiscard]] std::optional<double> ReturnLossDb(const std::size_t frequency_idx, const int port) const {
        constexpr double MIN_MAG = 1e-15;
        const auto s = Get(frequency_idx, port, port);
        const double mag = std::abs(s);
        if (mag < MIN_MAG) {
            return std::nullopt;
        }
        return -20.0 * std::log10(mag);
    }

    /**
     * @brief   Computes insertion loss \f$-20 \log_{10} |S_{\text{to},\text{from}}|\f$ in dB at one frequency point.
     * @param[in] frequency_idx  Zero-based index into `Frequencies`.
     * @param[in] to_port        One-based receiving port index.
     * @param[in] from_port      One-based exciting port index.
     * @return  Insertion loss in dB, or empty when the transmission magnitude is effectively zero.
     */
    [[nodiscard]] std::optional<double>
    InsertionLossDb(const std::size_t frequency_idx, const int to_port, const int from_port) const {
        constexpr double MIN_MAG = 1e-15;
        const auto s = Get(frequency_idx, to_port, from_port);
        const double mag = std::abs(s);
        if (mag < MIN_MAG) {
            return std::nullopt;
        }
        return -20.0 * std::log10(mag);
    }

    /**
     * @brief   Computes voltage standing-wave ratio \f$(1 + |S_{pp}|) / (1 - |S_{pp}|)\f$ at one frequency point.
     * @param[in] frequency_idx  Zero-based index into `Frequencies`.
     * @param[in] port           One-based port index.
     * @return  VSWR, or empty when \f$|S_{pp}| \ge 1\f$.
     */
    [[nodiscard]] std::optional<double> Vswr(const std::size_t frequency_idx, const int port) const {
        constexpr double TOL = 1e-12;
        const double mag = std::abs(Get(frequency_idx, port, port));
        if (mag >= 1.0 - TOL) {
            return std::nullopt;
        }
        return (1.0 + mag) / (1.0 - mag);
    }

    /**
     * @brief   Computes single-port input impedance \f$Z_0 (1 + S_{pp}) / (1 - S_{pp})\f$ at one frequency point.
     * @param[in] frequency_idx  Zero-based index into `Frequencies`.
     * @param[in] port           One-based port index.
     * @return  Complex input impedance in Ohms, or empty when the port is out of range or open-circuited.
     */
    [[nodiscard]] std::optional<std::complex<double>> InputImpedance(const std::size_t frequency_idx,
                                                                     const int port) const {
        constexpr double TOL = 1e-12;
        if (port < 1 || static_cast<std::size_t>(port) > ReferenceOhms.size()) {
            return std::nullopt;
        }
        const double z0 = ReferenceOhms[static_cast<std::size_t>(port - 1)];
        const auto s = Get(frequency_idx, port, port);
        const std::complex<double> denom = 1.0 - s;
        if (std::abs(denom) < TOL) {
            return std::nullopt;
        }
        return z0 * (1.0 + s) / denom;
    }

private:
    [[nodiscard]] std::optional<std::complex<double>> ReadMatrix(const std::vector<std::optional<PortMatrix>> &matrices,
                                                                 const std::size_t frequency_idx,
                                                                 const int row,
                                                                 const int column) const {
        if (frequency_idx >= matrices.size()) {
            return std::nullopt;
        }
        const std::optional<PortMatrix> &matrix = matrices[frequency_idx];
        if (!matrix) {
            return std::nullopt;
        }
        const auto ports = static_cast<std::size_t>(GetPortCount());
        return (*matrix)[static_cast<std::size_t>(row - 1) * ports + static_cast<std::size_t>(column - 1)];
    }
};

/**
 * @struct  SensitivityResult
 * @brief   Small-signal DC Sensitivity (.sens) vectors for circuit components and subcircuits.
 */
struct SensitivityResult {
    int OutputPositiveNode = 0;
    int OutputNegativeNode = 0;
    std::map<std::string, double> Vectors;
};

/**
 * @struct  TransferFunctionResult
 * @brief   Small-Signal DC Transfer Function (.tf) gain, input impedance, and output impedance.
 */
struct TransferFunctionResult {
    std::string InputSource;
    int OutputPositiveNode = 0;
    int OutputNegativeNode = 0;
    double Gain = 0.0;
    std::string GainUnit;
    double InputImpedance = 0.0;
    double OutputImpedance = 0.0;
};

/**
 * @struct  TransientResult
 * @brief   Time-domain Transient (.tran) node voltage and branch current trajectories.
 */
struct TransientResult {
    std::vector<double> Times;
    std::vector<std::vector<double>> NodeVoltages; ///< Indexed by node number, then by time point.
    std::vector<ComponentTrace> Currents;          ///< Currents for each monitored component over time.
    std::vector<std::string> Warnings;             ///< Diagnostic warnings.
    bool IsComplete = true;                        ///< False if simulation was interrupted or cut short.
};

/// Discriminated union covering all supported Nodalys analysis result types.
using SimulationResult = std::variant<OperatingPointResult,
                                      TransientResult,
                                      DcSweepResult,
                                      AcSweepResult,
                                      TransferFunctionResult,
                                      NoiseResult,
                                      SParameterResult,
                                      PoleZeroResult,
                                      SensitivityResult,
                                      AcSensitivityResult,
                                      HarmonicBalanceResult,
                                      LoopStabilityResult>;

[[nodiscard]] double ComputeThd(std::span<const std::complex<double>> phasors);

} // namespace Nodalys

#endif // NODALYS_RESULTS_H
