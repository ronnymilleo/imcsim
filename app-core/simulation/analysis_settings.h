/**
 * @file    analysis_settings.h
 * @brief   What each analysis is asked to do: time spans, frequency ranges, sweeps, inputs and outputs.
 */

#ifndef IMCSIM_ANALYSIS_SETTINGS_H
#define IMCSIM_ANALYSIS_SETTINGS_H

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace Core {

/**
 * @struct  TransientSettings
 * @brief   Time span and resolution of a transient simulation.
 */
struct TransientSettings {
    double StopTime = 10e-3;
    /// Largest step between output points; ngspice may take smaller ones where the signals change fast.
    double TimeStep = 10e-6;
    /// Seed of the random numbers of the Random sources and the telegraph part of the Noise sources, so a run repeats;
    /// 0 draws new ones each run. The white and 1/f noise of a Noise source change each run whatever the seed, since
    /// ngspice does not seed them.
    unsigned int Seed = 0;

    /**
     * @brief   Compares two TransientSettings values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const TransientSettings &) const = default;
};

/**
 * @struct  ACSweepSettings
 * @brief   Frequency range and resolution of an AC sweep, with points spaced logarithmically.
 */
struct ACSweepSettings {
    double StartFrequency = 1.0;
    double StopFrequency = 1e6;
    int PointsPerDecade = 20;

    /**
     * @brief   Compares two ACSweepSettings values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const ACSweepSettings &) const = default;
};

/**
 * @struct  SweepRange
 * @brief   A source and the values a DC sweep takes it through, in the unit of the source (volts or amperes).
 * @details Source is the name of a voltage source, a current source or a VCC rail. The values go from Start to
 *          Stop in steps of Step, which may be negative to sweep downward.
 */
struct SweepRange {
    std::string Source;
    double Start = 0.0;
    double Stop = 5.0;
    double Step = 0.1;

    /**
     * @brief   Compares two SweepRange values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const SweepRange &) const = default;
};

/**
 * @struct  DCSweepSettings
 * @brief   The source a DC sweep runs through its values and, optionally, a second source stepped once per curve.
 * @details With a second source, the whole sweep repeats for each of its values, which draws a family of curves,
 *          such as the collector characteristics of a transistor for several base currents.
 */
struct DCSweepSettings {
    SweepRange Swept;
    std::optional<SweepRange> Stepped;
};

/**
 * @struct  ParameterValue
 * @brief   The value a stepped analysis gives its parameter for one run: the value of a part, or the temperature.
 * @details Part names a resistor, a capacitor or an inductor, whose value becomes Value for the run; empty, Value is
 *          the temperature of the run in degrees Celsius instead of the 27 C ngspice simulates at.
 */
struct ParameterValue {
    std::string Part;
    double Value = 27.0;
};

/**
 * @struct  NoiseSettings
 * @brief   Where a noise analysis measures, what it refers the noise to, and its frequency range.
 * @details The input source must be an independent source set to AC; ngspice only uses it to find the gain from it
 *          to the output, whatever its AC magnitude. Points are spaced logarithmically, as in an AC sweep.
 */
struct NoiseSettings {
    int OutputNode = 0;
    std::string InputSource;
    double StartFrequency = 10.0;
    double StopFrequency = 100e3;
    int PointsPerDecade = 20;

    /**
     * @brief   Compares two NoiseSettings values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const NoiseSettings &) const = default;
};

/**
 * @struct  TransferFunctionSettings
 * @brief   Where a transfer function analysis measures its output, and which source drives the circuit.
 * @details The input must be an independent source: a voltage or current source, supply rail, clock or logic input;
 *          ngspice uses it only to find the gain from it to the output, whatever its value or waveform.
 */
struct TransferFunctionSettings {
    int OutputNode = 0;
    std::string InputSource;

    /**
     * @brief   Compares two TransferFunctionSettings values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const TransferFunctionSettings &) const = default;
};

/**
 * @struct  PoleZeroSettings
 * @brief   Where a pole-zero analysis measures its output, and which source drives the circuit.
 * @details The input must be an independent source: a voltage or current source, supply rail, clock or logic input.
 *          Its terminals are the input port, and the kind of source tells ngspice whether the input is a voltage or a
 *          current, since poles and zeros depend on what the port is held to.
 */
struct PoleZeroSettings {
    int OutputNode = 0;
    std::string InputSource;

    /**
     * @brief   Compares two PoleZeroSettings values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const PoleZeroSettings &) const = default;
};

/// Default range of the S-parameter analysis, where the parts of a radio-frequency circuit work.
constexpr double DEFAULT_S_START_FREQUENCY = 1e6;
constexpr double DEFAULT_S_STOP_FREQUENCY = 1e9;

/**
 * @struct  SParameterSettings
 * @brief   Frequency range and resolution of an S-parameter analysis.
 * @details The ports are the pin markers of the schematic that are set as ports, so there is nothing else to pick. A
 *          logarithmic sweep takes PointsPerDecade points per decade; a linear one takes LinearPoints points in all,
 *          both ends included, and at least 3, since ngspice gives one point for two.
 */
struct SParameterSettings {
    double StartFrequency = DEFAULT_S_START_FREQUENCY;
    double StopFrequency = DEFAULT_S_STOP_FREQUENCY;
    bool IsLogarithmic = true;
    int PointsPerDecade = 100;
    int LinearPoints = 101;

    /**
     * @brief   Compares two SParameterSettings values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const SParameterSettings &) const = default;
};

/**
 * @struct  SensitivitySettings
 * @brief   The node whose DC voltage a sensitivity analysis measures.
 * @details Every part with a value is varied one at a time around the DC operating point; there is nothing else to set.
 */
struct SensitivitySettings {
    int OutputNode = 0;

    /**
     * @brief   Compares two SensitivitySettings values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const SensitivitySettings &) const = default;
};

/**
 * @struct  ACSensitivitySettings
 * @brief   Where an AC sensitivity analysis measures, which source drives the circuit and its frequency range.
 * @details The input must be an independent source set to AC, whose response is the one measured; every part with a
 *          value is varied one at a time around the operating point. Points are spaced logarithmically, as in an AC
 *          sweep.
 */
struct ACSensitivitySettings {
    int OutputNode = 0;
    std::string InputSource;
    double StartFrequency = 10.0;
    double StopFrequency = 100e3;
    int PointsPerDecade = 20;

    /**
     * @brief   Compares two ACSensitivitySettings values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const ACSensitivitySettings &) const = default;
};

/**
 * @struct  TruthTableSettings
 * @brief   Which logic inputs a truth table varies and which nodes it reads.
 * @details Inputs are named logic inputs, the first being the most significant bit of the row number.
 */
struct TruthTableSettings {
    std::vector<std::string> Inputs;
    std::vector<int> OutputNodes;

    /**
     * @brief   Compares two TruthTableSettings values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const TruthTableSettings &) const = default;
};

/**
 * @enum    MixingTruncation
 * @brief   How a two-tone harmonic balance bounds the mixing products \f$m_1 f_1 + m_2 f_2\f$ it keeps.
 */
enum class MixingTruncation {
    DIAMOND, ///< Keeps products with \f$|m_1| + |m_2| \le N\f$, where \f$N\f$ is HarmonicBalanceSettings::Harmonics.
    BOX, ///< Keeps products with \f$|m_1| \le N_1\f$ and \f$|m_2| \le N_2\f$, such as a strong LO with a weak RF tone.
};

/**
 * @struct  HarmonicBalanceTone
 * @brief   Whether a harmonic balance adds a second tone, its frequency, its truncation shape, and its box order.
 * @details In diamond truncation both tones share HarmonicBalanceSettings::Harmonics as the total order \f$N\f$. In box
 *          truncation the first tone uses HarmonicBalanceSettings::Harmonics and the second tone uses Harmonics.
 */
struct HarmonicBalanceTone {
    bool IsEnabled = false;
    double Frequency = 1.1e3;
    int Harmonics = 3; ///< Highest harmonic order of the second tone in box truncation.
    MixingTruncation Truncation = MixingTruncation::DIAMOND;

    /**
     * @brief   Compares two HarmonicBalanceTone values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const HarmonicBalanceTone &) const = default;
};

/**
 * @struct  PowerSweepRange
 * @brief   Whether a harmonic balance sweeps the input power of a two-port, and the powers it steps through.
 * @details Port 1 of the circuit is the input, driven at the fundamental by a source behind its reference impedance;
 *          port 2 is the output, loaded by its own. The powers are those the source makes available, from
 *          StartPowerDbm up to StopPowerDbm in steps of StepPowerDbm.
 */
struct PowerSweepRange {
    bool IsEnabled = false;
    double StartPowerDbm = -30.0;
    double StopPowerDbm = 10.0;
    double StepPowerDbm = 1.0;

    /**
     * @brief   Compares two PowerSweepRange values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const PowerSweepRange &) const = default;
};

/**
 * @struct  LoadPullGrid
 * @brief   Whether a harmonic balance pulls the load of a two-port over the Smith chart, the input power it drives with
 *          and the grid of loads it steps through.
 * @details Port 1 of the circuit is the input, driven at the fundamental by a source behind its reference impedance at
 *          InputPowerDbm; port 2 is the output. At the fundamental, port 2 sees loads whose reflection coefficient,
 *          against its reference impedance, steps over a square grid of PointsPerSide by PointsPerSide points across
 *          the disc of radius GridRadius around the center; at DC and at the harmonics it sees its reference impedance.
 */
struct LoadPullGrid {
    bool IsEnabled = false;
    double InputPowerDbm = 0.0;
    double CenterReal = 0.0;      ///< Real part of the reflection coefficient at the center of the grid.
    double CenterImaginary = 0.0; ///< Imaginary part of the reflection coefficient at the center of the grid.
    double GridRadius = 0.9;      ///< Largest distance of a load from the center, in reflection coefficient.
    int PointsPerSide = 15;       ///< Points across the diameter of the disc, along each axis.

    /**
     * @brief   Compares two LoadPullGrid values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const LoadPullGrid &) const = default;
};

/**
 * @struct  HarmonicBalanceSettings
 * @brief   Fundamental frequency, harmonic count, time-grid sampling, and optional second tone, power sweep, or
 *          load-pull of a harmonic balance run.
 * @details At most one of the second tone, the power sweep, and the load-pull is on at a time; with none of the sweeps
 *          on, the run solves the circuit once for one or two tones.
 */
struct HarmonicBalanceSettings {
    double FundamentalFrequency = 1e3;
    int Harmonics = 8;
    int Samples = 0; ///< Samples per fundamental period for AFT; 0 chooses an automatic power of two from Harmonics.
    HarmonicBalanceTone SecondTone; ///< Optional second fundamental tone for intermodulation and mixer balances.
    PowerSweepRange PowerSweep; ///< When on, the run sweeps the power into port 1 instead of solving the circuit once.
    LoadPullGrid LoadPull;      ///< When on, the run pulls the load of port 2 instead of solving the circuit once.

    /**
     * @brief   Compares two HarmonicBalanceSettings values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const HarmonicBalanceSettings &) const = default;
};

/**
 * @struct  LoopStabilitySettings
 * @brief   Which loop probe breaks the feedback loop in small signal and the frequency range of a loop stability run.
 */
struct LoopStabilitySettings {
    std::string Probe;
    double StartFrequency = 1.0;
    double StopFrequency = 10e6;
    int PointsPerDecade = 20;

    /**
     * @brief   Compares two LoopStabilitySettings values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const LoopStabilitySettings &) const = default;
};

/// Most inputs a truth table varies; each one doubles the number of runs.
inline constexpr std::size_t MAX_TRUTH_TABLE_INPUTS = 10;
/// Most harmonics asked from a Harmonic Balance run; larger counts grow the harmonic Jacobian quadratically.
inline constexpr int MAX_HARMONIC_BALANCE_HARMONICS = 64;
/// Most positive mixing products a two-tone harmonic balance may keep inside the dense harmonic Jacobian.
inline constexpr int MAX_HARMONIC_BALANCE_PRODUCTS = 1999;
/// Most time samples per fundamental period a harmonic balance may ask for.
inline constexpr int MAX_HARMONIC_BALANCE_SAMPLES = 65'536;
/// Most input powers a harmonic balance power sweep may step through; each one is a whole harmonic balance.
inline constexpr int MAX_POWER_SWEEP_POINTS = 1001;
/// Fewest and most points across the diameter of a load-pull grid; 41 by 41 is about 1300 loads, each a whole
/// harmonic balance.
inline constexpr int MIN_LOAD_PULL_POINTS_PER_SIDE = 3;
inline constexpr int MAX_LOAD_PULL_POINTS_PER_SIDE = 41;
/// Largest magnitude a load reflection coefficient of a load-pull may reach, off the edge of the Smith chart, where the
/// impedance or the admittance of the load would grow without bound.
inline constexpr double MAX_LOAD_PULL_REFLECTION = 0.99;
/// Relative distance from a multiple of the fundamental within which a source frequency still counts as a harmonic.
inline constexpr double HARMONIC_RATIO_TOLERANCE = 1e-6;

} // namespace Core

#endif // IMCSIM_ANALYSIS_SETTINGS_H
