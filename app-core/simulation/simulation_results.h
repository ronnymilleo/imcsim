/**
 * @file    simulation_results.h
 * @brief   What a simulation returns: the results of each analysis, and the outcome of a run with its messages.
 */

#ifndef IMCSIM_SIMULATION_RESULTS_H
#define IMCSIM_SIMULATION_RESULTS_H

#include "circuit/components/component.h"
#include "simulation/structural_diagnostics.h"
#include <complex>
#include <cstddef>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Core {

/**
 * @struct  SimulatorMessage
 * @brief   One line printed by the simulator while it ran.
 * @details ngspice prints warnings and errors on its error stream, such as "singular matrix" for a node with
 *          no DC path to ground, which often explains odd results even when the run succeeds.
 */
struct SimulatorMessage {
    std::string Text;
    bool FromErrorStream = false;
    /// Optional schematic node this diagnostic points at, for highlighting and click-to-focus.
    std::optional<int> Node;
    /// Optional schematic component names this diagnostic points at, for highlighting and click-to-focus.
    std::vector<std::string> ComponentNames;
};

/**
 * @struct  ComponentCurrent
 * @brief   The current through one component at the operating point.
 */
struct ComponentCurrent {
    std::string Name;
    double Current = 0.0;
};

/**
 * @struct  ComponentTrace
 * @brief   Values of one component at every point of an analysis, such as its current over time.
 */
struct ComponentTrace {
    std::string Name;
    std::vector<double> Values;
};

/**
 * @struct  OperatingPoint
 * @brief   DC operating point of a circuit: the voltage of every node and the current through every component.
 * @details Currents follow SPICE: positive when flowing through the component from its first terminal to its
 *          second. A voltage source that delivers power therefore shows a negative current.
 */
/**
 * @struct  NewtonIteration
 * @brief   One Newton iteration of a native solve, as the convergence view reads it.
 */
struct NewtonIteration {
    int Iteration = 0;      ///< Position in the trace, counting across the passes of a homotopy fallback.
    double Residual = 0.0;  ///< Largest KCL/KVL mismatch over the tolerance its row allows; 1 or less converges.
    double StepDelta = 0.0; ///< Largest change from the previous iterate over the tolerance its unknown allows.
    bool IsLimited = false; ///< A device limited the step, so the iterate is not the raw Newton candidate.

    /**
     * @brief   Checks whether two NewtonIteration instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const NewtonIteration &) const = default;
};

struct OperatingPoint {
    std::vector<double> NodeVoltages;       ///< Indexed by node number; node 0 is ground and always 0 V.
    std::vector<ComponentCurrent> Currents; ///< One per named component, in circuit order; ground carries none.
    /// Problems in the results that ngspice does not report, such as a diode in reverse breakdown.
    std::vector<std::string> Warnings;
    /// One record per Newton iteration of the native solve; empty for ngspice, which does not report them.
    std::vector<NewtonIteration> NewtonTrace;
};

/**
 * @struct  Transient
 * @brief   Node voltages and component currents over time, with currents signed as in OperatingPoint.
 */
struct Transient {
    std::vector<double> Times;
    /// Indexed by node number, then by time point; node 0 is ground and always 0 V.
    std::vector<std::vector<double>> NodeVoltages;
    std::vector<ComponentTrace> Currents; ///< One per named component, in circuit order, with a value per time point.
    /// Problems in the results that ngspice does not report, such as a diode in reverse breakdown.
    std::vector<std::string> Warnings;
    /// False while the run still goes on and after a stop, when the points end before the stop time.
    bool IsComplete = true;
};

/**
 * @struct  ACSweep
 * @brief   Small-signal response of every node and component across frequency, relative to the AC sources.
 * @details Voltages are in dB relative to 1 V and currents in dB relative to 1 A; currents are signed as in
 *          OperatingPoint, which shows in their phase.
 */
struct ACSweep {
    std::vector<double> Frequencies;
    /// Indexed by node number, then by frequency point; node 0 is ground and stays empty.
    std::vector<std::vector<double>> NodeMagnitudesDecibels;
    std::vector<std::vector<double>> NodePhasesDegrees; ///< Indexed as NodeMagnitudesDecibels.
    /// One per named component, in circuit order, with a value per frequency point.
    std::vector<ComponentTrace> CurrentMagnitudesDecibels;
    std::vector<ComponentTrace> CurrentPhasesDegrees; ///< Indexed as CurrentMagnitudesDecibels.
    bool IsComplete = true;                           ///< False when the sweep was stopped before its last frequency.
};

/**
 * @struct  DCSweepCurve
 * @brief   Node voltages and component currents along a DC sweep, for one value of the stepped source.
 */
struct DCSweepCurve {
    double StepValue = 0.0; ///< Value of the stepped source for this curve; 0 when there is no stepped source.
    /// Indexed by node number, then by swept value; node 0 is ground and always 0 V.
    std::vector<std::vector<double>> NodeVoltages;
    std::vector<ComponentTrace> Currents; ///< One per current, as in Transient, with a value per swept value.
};

/**
 * @struct  DCSweep
 * @brief   Operating points of a circuit while one source sweeps through its values, as one curve or a family.
 * @details Currents are signed as in OperatingPoint. Units are "V" or "A", after the kind of each source.
 */
struct DCSweep {
    std::string SweptSource;
    std::string SweptUnit;
    std::vector<double> SweptValues;  ///< The X axis of every curve.
    std::string SteppedSource;        ///< Empty when no source is stepped.
    std::string SteppedUnit;          ///< Empty when no source is stepped.
    std::vector<DCSweepCurve> Curves; ///< One per value of the stepped source, or a single curve.
    bool IsComplete = true;           ///< False when the sweep was stopped early; the last curve may be partial.
};

/**
 * @struct  NoiseContribution
 * @brief   The share of one part in the noise at the output: its density at every frequency and its total.
 * @details A part written as several elements, such as an op-amp macromodel, adds up the noise of all of them.
 */
struct NoiseContribution {
    std::string Name;
    std::vector<double> OutputDensities;
    double OutputTotal = 0.0;
};

/**
 * @struct  Noise
 * @brief   The noise of a circuit at a node across frequency, and the same noise referred to its input source.
 * @details Densities are RMS per root hertz: V/sqrt(Hz) at the output, and V/sqrt(Hz) or A/sqrt(Hz) at the input,
 *          after the kind of the input source. Totals are RMS over the whole frequency range.
 */
struct Noise {
    int OutputNode = 0;
    std::string InputSource;
    std::string InputUnit;
    std::vector<double> Frequencies;
    std::vector<double> OutputDensities;
    std::vector<double> InputDensities;
    double OutputTotal = 0.0;
    double InputTotal = 0.0;
    std::vector<NoiseContribution> Contributions; ///< Every part that adds noise, the largest total first.
};

/**
 * @struct  TransferFunction
 * @brief   Small-signal DC gain from an input source to an output, with the input and output impedances.
 * @details The gain is dimensionless (V/V) for a voltage source input and a transimpedance (V/A) for a current
 *          source. Both impedances are in ohms: the input is the resistance seen by the source and the output the
 *          resistance seen looking back into the output. An open path is reported around 1e20 ohm, as ngspice does.
 */
struct TransferFunction {
    int OutputNode = 0;
    std::string InputSource;
    std::string InputUnit; ///< Unit of the input source, "V" or "A", which sets the unit of the gain.
    double Gain = 0.0;
    double InputImpedance = 0.0;
    double OutputImpedance = 0.0;
};

/**
 * @struct  PoleZeroRoot
 * @brief   One pole or zero of a transfer function, with a conjugate pair kept as one row.
 * @details Real and Imaginary are in rad/s. A complex root is stored once, with the positive imaginary part, and
 *          stands for its conjugate too; a real root has no imaginary part. Quality factor and damping ratio belong to
 *          complex roots only, and a root on the imaginary axis has an infinite quality factor, kept as no value.
 */
struct PoleZeroRoot {
    bool IsPole = true;
    double Real = 0.0;
    double Imaginary = 0.0;
    double NaturalFrequencyHertz = 0.0;
    std::optional<double> QualityFactor;
    std::optional<double> DampingRatio;
    bool IsRightHalfPlane = false; ///< A pole there makes the circuit unstable, or the solver failed to find it right.
};

/**
 * @struct  PoleZero
 * @brief   The poles and zeros from an input source to the voltage of an output node.
 * @details Poles come first, then zeros, each by growing natural frequency. A pole and a zero at the same place cancel
 *          and are left out; CancelledPairs counts them, since ngspice reports them for parts the signal never reaches.
 *          Warnings tell what makes the list doubtful, such as roots the solver gave up on.
 */
struct PoleZero {
    int OutputNode = 0;
    std::string InputSource;
    /// Unit of the input source, "V" or "A", which tells whether the transfer is a gain or a transimpedance.
    std::string InputUnit;
    std::vector<PoleZeroRoot> Roots;
    int CancelledPairs = 0;
    std::vector<std::string> Warnings;
};

/**
 * @struct  TwoPortNoise
 * @brief   The noise parameters of a two-port at one frequency, port 1 being the input and port 2 the output.
 * @details The noise figure is referred to the standard noise temperature T0 = 290 K of the source, as IEEE defines it;
 *          the parts of the circuit make their noise at the temperature of the run. The reflections are normalized to
 *          the reference impedance of port 1. A two-port with no noise source has a noise figure of 0 dB with any
 *          source, a noise resistance of 0 and, by convention, an optimum reflection of 0.
 */
struct TwoPortNoise {
    /// Noise figure with a source of the reference impedance of port 1, which reflects nothing, in decibels.
    double NoiseFigureDecibels = 0.0;
    double MinimumNoiseFigureDecibels = 0.0; ///< Fmin, the noise figure with the optimum source, in decibels.
    double NoiseResistanceOhms = 0.0;        ///< Rn, how fast the noise figure grows away from the optimum source.
    std::complex<double> OptimumReflection;  ///< Gamma opt, the source reflection that gives Fmin.
};

/**
 * @struct  SParameters
 * @brief   The scattering matrix of the ports of a circuit at every frequency of a sweep.
 * @details The matrix is square, one row and one column per port, numbered from 1 as the ports are. Values holds the
 *          matrices one after the other, frequency by frequency and row by row, so S(i, j) at a frequency is the wave
 *          leaving port i for a wave entering port j. The waves are power waves, normalized to the reference impedance
 *          of each port.
 *
 *          A backend that works out the impedance and admittance matrices of the ports gives them too, one per
 *          frequency in the same row by row layout; a frequency whose circuit has no finite matrix, such as the
 *          impedance of two ports joined by a series element and nothing else, has none there. They are empty when the
 *          backend does not give them, as ngspice, whose Z matrix is unusable when the circuit has no finite one.
 *
 *          A backend that works out the noise of a two-port gives its noise parameters too, one entry per frequency.
 *          ngspice does not: its noise analysis reads one output for one input source, not the correlation of the
 *          noise of the two ports.
 */
struct SParameters {
    std::vector<double> Frequencies;
    std::vector<double> ReferenceOhms; ///< One reference impedance in ohms per port, in the order of the port numbers.
    std::vector<std::complex<double>> Values;
    /// Impedance matrix Z in ohms at each frequency, or none where the circuit has no finite one; empty for a backend
    /// that does not give it.
    std::vector<std::optional<std::vector<std::complex<double>>>> ImpedanceMatrices;
    /// Admittance matrix Y in siemens at each frequency, or none where the circuit has no finite one; empty for a
    /// backend that does not give it.
    std::vector<std::optional<std::vector<std::complex<double>>>> AdmittanceMatrices;
    /// Noise parameters of a two-port at each frequency, or none where they do not exist; empty for a backend that
    /// does not give them, and for any other number of ports.
    std::vector<std::optional<TwoPortNoise>> NoiseParameters;
    std::vector<std::string> Warnings;

    int GetPortCount() const;
    std::complex<double> Get(std::size_t frequency, int row, int column) const;
    bool HasPortMatrices() const;
    bool HasNoiseParameters() const;
    std::optional<std::complex<double>> GetImpedance(std::size_t frequency, int row, int column) const;
    std::optional<std::complex<double>> GetAdmittance(std::size_t frequency, int row, int column) const;
};

/**
 * @struct  PartSensitivity
 * @brief   How much the output node voltage changes with the value of one part.
 * @details Absolute is in volts per unit of the part (V/Ohm, V/F, V/V...). Normalized is the change in volts for a
 *          100 % change of the value, which compares parts of different kinds; its sign is the sign of the change of
 *          the output when the value grows. A block reports its most influential element inside, named by Element,
 *          and a potentiometer the two halves together, as its total resistance.
 */
struct PartSensitivity {
    std::string Name;
    ComponentType Type = ComponentType::RESISTOR; ///< Kind of the part, which tells how the schematic labels it.
    /// The element inside the block that has the largest normalized sensitivity, such as "R1"; empty for other parts.
    std::string Element;
    std::string Unit;            ///< Unit of the part's value, from Component::GetUnit(); empty for a gain.
    std::optional<double> Value; ///< None for an element inside a block, whose value the results do not carry.
    double Absolute = 0.0;
    double Normalized = 0.0;
    /// Tolerance of the part in percent when the circuit sets one that varies, or none.
    std::optional<double> TolerancePercent;
};

/**
 * @struct  Sensitivity
 * @brief   The DC sensitivity of the voltage of a node to every part with a value, around the operating point.
 * @details Parts are listed from the largest absolute normalized sensitivity to the smallest. Diodes, transistors,
 *          op-amps, switches and other parts without a value of their own are not listed.
 */
struct Sensitivity {
    int OutputNode = 0;
    std::vector<PartSensitivity> Parts;
};

/**
 * @struct  ACPartSensitivity
 * @brief   How the response at the output changes with the value of one part, at every frequency of the sweep.
 * @details The figures are for a 1 % higher value of the part, which compares parts of different kinds. A block
 *          reports its most influential element inside, named by Element, and a potentiometer the two halves
 *          together, as its total resistance.
 */
struct ACPartSensitivity {
    std::string Name;
    ComponentType Type = ComponentType::RESISTOR; ///< Kind of the part, which tells how the schematic labels it.
    /// The element inside the block that has the largest effect, such as "R1"; empty for other parts.
    std::string Element;
    std::string Unit; ///< Unit of the value of the part, as Component::GetUnit() gives it; empty for a gain.
    double Value = 0.0;
    /// Decibels the magnitude of the response changes by, at each frequency; none where the output is too small for a
    /// relative change to mean anything.
    std::vector<std::optional<double>> MagnitudeDecibelsPerPercent;
    /// Degrees the phase of the response changes by, at each frequency; none where the output is too small.
    std::vector<std::optional<double>> PhaseDegreesPerPercent;
    /// Tolerance of the part in percent when the circuit sets one that varies, or none.
    std::optional<double> TolerancePercent;
};

/**
 * @struct  ACSensitivity
 * @brief   The AC sensitivity of the voltage of a node to every part with a value, across frequency.
 * @details Parts are listed in circuit order; the view ranks them at the frequency it shows. Diodes, transistors,
 *          op-amps, switches and other parts without a value of their own are not listed.
 */
struct ACSensitivity {
    int OutputNode = 0;
    std::string InputSource;
    std::vector<double> Frequencies;
    /// The phasor of the output at each frequency, for the AC magnitude of the input source.
    std::vector<std::complex<double>> Output;
    std::vector<ACPartSensitivity> Parts;
    /// What the user should know about the run, such as the frequencies where the output was too small to measure.
    std::vector<std::string> Warnings;
};

/**
 * @struct  TruthTableRow
 * @brief   One combination of the inputs and the voltages it gives at the output nodes.
 * @details The voltages are empty when ngspice found no operating point for the combination, as a latch whose
 *          outputs depend on its history has none.
 */
struct TruthTableRow {
    std::vector<bool> InputsHigh;       ///< Whether each input is high, in the order of TruthTable::InputNames.
    std::vector<double> OutputVoltages; ///< One voltage per output node, in the order of TruthTable::OutputNodes.

    bool HasOperatingPoint() const;
};

/**
 * @struct  TruthTable
 * @brief   Every combination of the chosen logic inputs, in binary counting order, with the outputs it gives.
 */
struct TruthTable {
    std::vector<std::string> InputNames;
    /// High voltage of each input, so a view can tell what level the signals swing to.
    std::vector<double> InputLevels;
    std::vector<int> OutputNodes;
    std::vector<TruthTableRow> Rows;
    std::vector<std::string> Warnings;
};

/**
 * @struct  ComponentPhasors
 * @brief   Complex peak harmonic phasors for one component current, indexed from DC (0) to the highest spectral bin.
 */
struct ComponentPhasors {
    std::string Name;
    std::vector<std::complex<double>> Phasors;
};

/**
 * @struct  MixingProduct
 * @brief   Integer tone multipliers \f$(m_1, m_2)\f$ of one spectral bin in a two-tone harmonic balance.
 */
struct MixingProduct {
    int Tone1Order = 0; ///< Multiplier \f$m_1\f$ of the first tone \f$f_1\f$.
    int Tone2Order = 0; ///< Multiplier \f$m_2\f$ of the second tone \f$f_2\f$.

    /**
     * @brief   Compares two MixingProduct values for equality.
     * @return  True when both tone orders match.
     */
    bool operator==(const MixingProduct &) const = default;
};

/**
 * @struct  HarmonicBalance
 * @brief   Periodic or two-tone quasi-periodic steady-state spectra and waveforms solved in the frequency domain.
 * @details Phasors store peak complex amplitudes indexed from DC (0) across Frequencies, matching the real signal
 *          \f$x(t) = X_0 + \sum_{k=1}^{K} \mathrm{Re}(X_k e^{j 2\pi f_k t})\f$. Products is empty for a one-tone run
 *          and aligns one-to-one with Frequencies when SecondToneFrequency is set.
 */
struct HarmonicBalance {
    double FundamentalFrequency = 0.0;
    std::optional<double> SecondToneFrequency; ///< Frequency of the second tone in hertz, or none for a one-tone run.
    std::vector<double> Frequencies;
    /// Tone orders \f$(m_1, m_2)\f$ aligned with Frequencies for a two-tone run; empty for a one-tone run.
    std::vector<MixingProduct> Products;
    /// Indexed by node number, then by spectral index; node 0 is ground and stays zero.
    std::vector<std::vector<std::complex<double>>> NodePhasors;
    std::vector<ComponentPhasors> CurrentPhasors; ///< One per named component, in circuit order.
    std::vector<double> Times;                    ///< Sample instants across one fundamental or beat period.
    /// Reconstructed voltage waveforms indexed by node number, then by time sample.
    std::vector<std::vector<double>> NodeWaveforms;
    std::vector<ComponentTrace> CurrentWaveforms; ///< Reconstructed current waveforms per component.
    std::vector<std::string> Warnings;
    int Iterations = 0;
    /// Solver strategy that converged: "linear", "direct", "source stepping", or "gmin stepping".
    std::string Strategy;
};

/**
 * @struct  TwoTonePowerMetrics
 * @brief   Third-order intermodulation and single-point IP3 figures at one drive level of a two-tone power sweep.
 */
struct TwoTonePowerMetrics {
    double Tone1OutputPowerDbm = 0.0;
    double Tone2OutputPowerDbm = 0.0;
    double Im3LowOutputPowerDbm = 0.0;
    double Im3HighOutputPowerDbm = 0.0;
    double Im3LowDbc = 0.0;
    double Im3HighDbc = 0.0;
    std::optional<double> InputInterceptDbm;
    std::optional<double> OutputInterceptDbm;
};

/**
 * @struct  PowerSweepPoint
 * @brief   The large-signal response of a two-port at one input power of a harmonic balance power sweep.
 * @details Powers are those of the fundamental (per tone when a second tone is active), with peak power waves
 *          \f$a = (V + Z_0 I) / (2\sqrt{Z_0})\f$ and \f$b = (V - Z_0 I) / (2\sqrt{Z_0})\f$. The input power is what
 *          the source of port 1 makes available, \f$|a_1|^2 / 2\f$; the output power is what is delivered into the
 *          reference impedance of port 2, \f$|b_2|^2 / 2\f$; the gain is their ratio.
 */
struct PowerSweepPoint {
    double InputPowerDbm = 0.0;
    double OutputPowerDbm = 0.0;
    double GainDecibels = 0.0;
    std::complex<double> TransmissionS21; ///< Large-signal \f$b_2 / a_1\f$ at the fundamental.
    double PhaseDegrees = 0.0;            ///< Phase of TransmissionS21, unwrapped along the sweep.
    double SupplyPowerWatts = 0.0;        ///< DC power the independent sources deliver.
    /// Power-added efficiency (Pout - Pin) / Pdc in percent, or none when the sources deliver no DC power.
    std::optional<double> PowerAddedEfficiencyPercent;
    std::optional<TwoTonePowerMetrics> TwoTone; ///< IM3 and pointwise IP3 when a second tone is active.
};

/**
 * @struct  CompressionPoint
 * @brief   Where the gain of a power sweep has fallen by 1 dB from the gain at its lowest power.
 */
struct CompressionPoint {
    double InputPowerDbm = 0.0;
    double OutputPowerDbm = 0.0;
};

/**
 * @struct  InterceptPoint
 * @brief   Where the extrapolated small-signal fundamental (1:1) and IM3 (3:1) asymptotes of a two-tone sweep meet.
 */
struct InterceptPoint {
    double InputPowerDbm = 0.0;  ///< IIP3 per tone.
    double OutputPowerDbm = 0.0; ///< OIP3 per tone.
};

/**
 * @struct  PowerSweep
 * @brief   Harmonic balance power sweep of a two-port: the response at each input power, compression and two-tone IP3.
 */
struct PowerSweep {
    double FundamentalFrequency = 0.0;
    std::optional<double> SecondToneFrequency;
    double InputReferenceOhms = 0.0;  ///< Reference impedance of port 1, which the input powers are taken in.
    double OutputReferenceOhms = 0.0; ///< Reference impedance of port 2, the load.
    std::vector<PowerSweepPoint> Points;
    std::optional<CompressionPoint> OneDecibelCompression; ///< None when the gain never fell by 1 dB.
    std::optional<InterceptPoint> ThirdOrderIntercept;     ///< Extrapolated from a two-tone sweep, or none.
    std::vector<std::string> Warnings;
    bool IsComplete = true; ///< False when the sweep ended before its stop power.
};

/**
 * @struct  LoadPullPoint
 * @brief   The large-signal response of a two-port at one load of a harmonic balance load-pull.
 * @details Powers are those of the fundamental. The input power is what the source of port 1 makes available; the
 *          output power is what the fundamental delivers into the load; the gain is their ratio, the transducer gain.
 */
struct LoadPullPoint {
    int Row = 0;    ///< Row of the grid, along the imaginary part of the reflection coefficient, from the bottom.
    int Column = 0; ///< Column of the grid, along the real part of the reflection coefficient, from the left.
    std::complex<double> LoadReflection; ///< Of the load, against the reference impedance of port 2.
    std::complex<double> LoadImpedance;  ///< Of the load, in ohms.
    double OutputPowerDbm = 0.0;
    double GainDecibels = 0.0;
    double SupplyPowerWatts = 0.0; ///< DC power the independent sources deliver.
    /// Power-added efficiency (Pout - Pin) / Pdc in percent, or none when the sources deliver no DC power.
    std::optional<double> PowerAddedEfficiencyPercent;
};

/**
 * @struct  LoadPull
 * @brief   Harmonic balance load-pull of a two-port: the response at each load of a grid over the Smith chart, at one
 *          input power.
 */
struct LoadPull {
    double FundamentalFrequency = 0.0;
    double InputPowerDbm = 0.0;       ///< Power the source of port 1 makes available.
    double InputReferenceOhms = 0.0;  ///< Reference impedance of port 1.
    double OutputReferenceOhms = 0.0; ///< Reference impedance of port 2, which the reflection coefficients are against.
    std::complex<double> GridCenter;  ///< Reflection coefficient at the center of the grid.
    double GridRadius = 0.0;          ///< Largest distance of a load from the center.
    int PointsPerSide = 0;            ///< Rows and columns of the grid.
    int LoadCount = 0;                ///< Loads of the grid inside its disc, solved or not.
    std::vector<LoadPullPoint> Points; ///< The loads that converged, in the order they were solved.
    std::vector<std::string> Warnings;
    bool IsComplete = true; ///< False when the load-pull was stopped or some loads did not converge.
};

/**
 * @struct  LoopStability
 * @brief   Bilateral small-signal loop gain \f$T(j\omega)\f$, unwrapped phase, and stability margins across frequency.
 */
struct LoopStability {
    std::string Probe;
    std::vector<double> Frequencies;
    std::vector<std::complex<double>> LoopGain;
    std::vector<double> MagnitudesDecibels;
    std::vector<double> PhasesDegrees;
    std::optional<double> UnityGainFrequency;
    std::optional<double> PhaseMarginDegrees;
    std::optional<double> PhaseCrossoverFrequency;
    std::optional<double> GainMarginDecibels;
    std::vector<std::string> Warnings;
};

[[nodiscard]] double ComputeHarmonicBalanceThd(std::span<const std::complex<double>> phasors);

/**
 * @struct  SimulationRun
 * @brief   Outcome of a simulation, with everything the simulator printed.
 */
template <typename Data>
struct SimulationRun {
    std::expected<Data, std::string> Result;
    std::vector<SimulatorMessage> Messages;
    /// Pre-solve structural diagnostics pointing at floating nodes, missing DC paths, or voltage-source loops.
    std::vector<StructuralDiagnostic> Diagnostics;
};

/// Outcome of a DC operating-point run.
using OperatingPointRun = SimulationRun<OperatingPoint>;
/// Outcome of a time-domain transient run.
using TransientRun = SimulationRun<Transient>;
/// Outcome of a small-signal AC frequency sweep run.
using ACSweepRun = SimulationRun<ACSweep>;
/// Outcome of a DC source sweep run.
using DCSweepRun = SimulationRun<DCSweep>;
/// Outcome of a small-signal noise analysis run.
using NoiseRun = SimulationRun<Noise>;
/// Outcome of a DC operating-point sensitivity run.
using SensitivityRun = SimulationRun<Sensitivity>;
/// Outcome of a small-signal AC sensitivity sweep run.
using ACSensitivityRun = SimulationRun<ACSensitivity>;
/// Outcome of a small-signal pole-zero analysis run.
using PoleZeroRun = SimulationRun<PoleZero>;
/// Outcome of an S-parameter sweep run.
using SParametersRun = SimulationRun<SParameters>;
/// Outcome of a small-signal DC transfer-function run.
using TransferFunctionRun = SimulationRun<TransferFunction>;
/// Outcome of a digital truth-table run.
using TruthTableRun = SimulationRun<TruthTable>;
/// Outcome of a periodic steady-state Harmonic Balance run.
using HarmonicBalanceRun = SimulationRun<HarmonicBalance>;
/// Outcome of a harmonic balance power sweep.
using PowerSweepRun = SimulationRun<PowerSweep>;
/// Outcome of a harmonic balance load-pull.
using LoadPullRun = SimulationRun<LoadPull>;
/// Outcome of a bilateral small-signal loop stability run.
using LoopStabilityRun = SimulationRun<LoopStability>;

} // namespace Core

#endif // IMCSIM_SIMULATION_RESULTS_H
