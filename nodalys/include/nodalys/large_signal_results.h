/**
 * @file    large_signal_results.h
 * @brief   Output data structures of the large-signal two-port analyses of harmonic balance: the power sweep and the
 *          load-pull.
 */

#ifndef NODALYS_LARGE_SIGNAL_RESULTS_H
#define NODALYS_LARGE_SIGNAL_RESULTS_H

#include <complex>
#include <optional>
#include <string>
#include <vector>

namespace Nodalys {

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
 * @struct  InterceptPoint
 * @brief   Where the extrapolated small-signal fundamental (1:1) and IM3 (3:1) asymptotes of a two-tone sweep meet.
 */
struct InterceptPoint {
    double InputPowerDbm = 0.0;  ///< IIP3: input power per tone at the intercept.
    double OutputPowerDbm = 0.0; ///< OIP3: output power per tone at the intercept.
};

/**
 * @struct  TwoTonePowerMetrics
 * @brief   Third-order intermodulation and single-point IP3 figures at one drive level of a two-tone power sweep.
 * @details Powers are delivered into the reference impedance of port 2; dBc levels are relative to the average per-tone
 *          fundamental output power. Pointwise intercept values extrapolate a 3:1 slope from that single point.
 */
struct TwoTonePowerMetrics {
    double Tone1OutputPowerDbm = 0.0;   ///< Fundamental output power at \f$f_1\f$ into port 2.
    double Tone2OutputPowerDbm = 0.0;   ///< Fundamental output power at \f$f_2\f$ into port 2.
    double Im3LowOutputPowerDbm = 0.0;  ///< Lower IM3 output power at \f$|2 f_1 - f_2|\f$ into port 2.
    double Im3HighOutputPowerDbm = 0.0; ///< Upper IM3 output power at \f$|2 f_2 - f_1|\f$ into port 2.
    double Im3LowDbc = 0.0;             ///< Lower IM3 relative to average per-tone fundamental output power.
    double Im3HighDbc = 0.0;            ///< Upper IM3 relative to average per-tone fundamental output power.
    /// Single-point IIP3 from the worst IM3 sideband, or none when IM3 is at the noise floor.
    std::optional<double> InputInterceptDbm;
    /// Single-point OIP3 from the worst IM3 sideband, or none when IM3 is at the noise floor.
    std::optional<double> OutputInterceptDbm;
};

/**
 * @struct  LoadPullPoint
 * @brief   The large-signal response of a two-port at one load of a harmonic balance load-pull.
 * @details Powers are those of the fundamental. The input power is the one the source of port 1 makes available, the
 *          output power the one the fundamental delivers into the load, \f$|V_2|^2 \operatorname{Re}(Y_L) / 2\f$ for
 *          the peak voltage \f$V_2\f$ of port 2; their ratio is the transducer gain.
 */
struct LoadPullPoint {
    int Row = 0;    ///< Row of the grid, along the imaginary part of the reflection coefficient, from the bottom.
    int Column = 0; ///< Column of the grid, along the real part of the reflection coefficient, from the left.
    std::complex<double> LoadReflection; ///< \f$\Gamma_L\f$ of the load against the reference impedance of port 2.
    std::complex<double> LoadImpedance;  ///< \f$Z_L = Z_0 (1 + \Gamma_L) / (1 - \Gamma_L)\f$, in ohms.
    double OutputPowerDbm = 0.0;
    double GainDecibels = 0.0;
    /// DC power the independent sources of the circuit deliver, \f$-\sum V_{\text{dc}} I_{\text{dc}}\f$, in watts.
    double SupplyPowerWatts = 0.0;
    /// Power-added efficiency \f$(P_{\text{out}} - P_{\text{in}}) / P_{\text{dc}}\f$ in percent, or none when the
    /// sources deliver no DC power.
    std::optional<double> PowerAddedEfficiencyPercent;
    int Iterations = 0; ///< Newton iterations the load took from the neighbour it started from.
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
    int Iterations = 0;                         ///< Newton iterations the point took from the one before it.
    std::optional<TwoTonePowerMetrics> TwoTone; ///< IM3 and pointwise IP3 when a second tone is active.
};

/**
 * @struct  LoadPullResult
 * @brief   Harmonic balance load-pull: the large-signal response at each load of a grid over the Smith chart.
 */
struct LoadPullResult {
    double FundamentalFrequency = 0.0;
    double InputPowerDbm = 0.0;       ///< Power the source of port 1 makes available.
    double InputReferenceOhms = 0.0;  ///< Reference impedance of port 1, the input.
    double OutputReferenceOhms = 0.0; ///< Reference impedance of port 2, which the reflection coefficients are against.
    std::complex<double> GridCenter;  ///< Reflection coefficient at the center of the grid.
    double GridRadius = 0.0;          ///< Largest distance of a load from the center.
    int PointsPerSide = 0;            ///< Rows and columns of the grid.
    int LoadCount = 0;                ///< Loads of the grid inside the disc, solved or not.
    std::vector<LoadPullPoint> Points; ///< The loads that converged, in the order they were solved.
    std::vector<std::string> Warnings;
    bool IsComplete = true; ///< False when the load-pull was stopped or some loads did not converge.
};

/**
 * @struct  PowerSweepResult
 * @brief   Harmonic balance power sweep: the large-signal response at each input power and the 1 dB compression point.
 * @details The small-signal gain the compression is measured from is the gain at the lowest power of the sweep.
 */
struct PowerSweepResult {
    double FundamentalFrequency = 0.0;
    /// Second tone frequency in hertz for two-tone power sweeps, or none for single-tone runs.
    std::optional<double> SecondToneFrequency;
    double InputReferenceOhms = 0.0;  ///< Reference impedance of port 1, the input.
    double OutputReferenceOhms = 0.0; ///< Reference impedance of port 2, the output.
    std::vector<PowerSweepPoint> Points;
    /// Interpolated between the two points around it, or none when the gain never falls by 1 dB.
    std::optional<CompressionPoint> OneDecibelCompression;
    /// Extrapolated from the small-signal 1:1 / 3:1 asymptotes of a two-tone sweep, or none.
    std::optional<InterceptPoint> ThirdOrderIntercept;
    std::vector<std::string> Warnings;
    bool IsComplete = true; ///< False when the sweep ended before its last power, stopped or without convergence.
};

} // namespace Nodalys

#endif // NODALYS_LARGE_SIGNAL_RESULTS_H
