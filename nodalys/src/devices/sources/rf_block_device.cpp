/**
 * @file    rf_block_device.cpp
 * @brief   Behavioral unilateral two-port RF IC block with matched port impedances, noise figure, and smooth P1dB/IIP3
 *          compression.
 */

#include "devices/sources/rf_block_device.h"

#include "devices/pn_junction.h"
#include "devices/stamp_helpers.h"
#include <algorithm>
#include <cmath>
#include <numbers>

namespace Nodalys {

namespace {

/// Standard IEEE reference temperature for two-port noise figure, in Kelvin.
constexpr double RF_NOISE_REFERENCE_KELVIN = 290.0;
constexpr double MILLIWATTS_PER_WATT = 1e-3;
constexpr double DECIBELS_PER_POWER_DECADE = 10.0;
constexpr double DECIBELS_PER_AMPLITUDE_DECADE = 20.0;
/// Fast-compressing share of the two-tanh blend for devices whose IIP3 - P1dB gap is below canonical tanh.
constexpr double BLEND_ALPHA = 0.05;
constexpr int QUADRATURE_POINTS = 64;
constexpr int BISECTION_ITERATIONS = 70;
constexpr double MIN_DELTA_BETA_LOG10 = -14.0;
constexpr double MAX_LOG10_GAMMA = 10.0;

/// Fundamental amplitude compression ratio at 1 dB compression: \f$10^{-1/20}\f$.
constexpr double TARGET_P1DB_RATIO = 0.89125093813374556;
/// Normalized peak amplitude V_1dB / V_s where pure tanh(v / V_s) compresses by 1.0 dB in single-tone HB.
constexpr double PURE_TANH_U_P1DB = 0.712697128764984;

struct CurveCalibration {
    double ScaleVolts = 1.0;
    double Shape = 0.0;
};

double PureTanhSeparationDb() {
    return DECIBELS_PER_AMPLITUDE_DECADE * std::log10(2.0 / PURE_TANH_U_P1DB);
}

double DbmToPeakVoltage(const double power_dbm, const double impedance_ohms) {
    const double power_watts = MILLIWATTS_PER_WATT * std::pow(10.0, power_dbm / DECIBELS_PER_POWER_DECADE);
    return std::sqrt(2.0 * power_watts * impedance_ohms);
}

template <typename EvalFn>
double ComputeFundamentalRatio(const double u, const EvalFn &eval_odd) {
    double sum = 0.0;
    for (int k = 0; k < QUADRATURE_POINTS; ++k) {
        const double theta = std::numbers::pi * (static_cast<double>(k) + 0.5) / static_cast<double>(QUADRATURE_POINTS);
        const double cosine = std::cos(theta);
        sum += eval_odd(u * cosine) * cosine;
    }
    return (2.0 * sum / static_cast<double>(QUADRATURE_POINTS)) / u;
}

template <typename Fn>
double BisectMonotonicRoot(const Fn &fn, double lo, double hi) {
    const bool lo_positive = fn(lo) > 0.0;
    for (int iter = 0; iter < BISECTION_ITERATIONS; ++iter) {
        const double mid = 0.5 * (lo + hi);
        if ((fn(mid) > 0.0) == lo_positive) {
            lo = mid;
        } else {
            hi = mid;
        }
    }
    return 0.5 * (lo + hi);
}

double SolveUP1dBTanhCubic(const double beta) {
    return BisectMonotonicRoot(
        [beta](const double u) {
            return ComputeFundamentalRatio(u, [beta](const double x) { return std::tanh(x + beta * x * x * x); })
                 - TARGET_P1DB_RATIO;
        },
        0.1,
        2.0);
}

double SolveUP1dBBlend(const double gamma) {
    return BisectMonotonicRoot(
        [gamma](const double u) {
            return ComputeFundamentalRatio(u,
                                           [gamma](const double x) {
                                               return (1.0 - BLEND_ALPHA) * std::tanh(x)
                                                    + (BLEND_ALPHA / gamma) * std::tanh(gamma * x);
                                           })
                 - TARGET_P1DB_RATIO;
        },
        0.05,
        2.0);
}

CurveCalibration CalibrateTanhCubic(const double v_p1db, const double target_sep_db) {
    const double max_log_delta = std::log10(1.0 / 3.0);
    const double log_delta = BisectMonotonicRoot(
        [target_sep_db](const double ld) {
            const double delta = std::pow(10.0, ld);
            const double beta = (1.0 / 3.0) - delta;
            const double u_p1db = SolveUP1dBTanhCubic(beta);
            const double sep_db = DECIBELS_PER_AMPLITUDE_DECADE * std::log10(std::sqrt(4.0 / (3.0 * delta)) / u_p1db);
            return sep_db - target_sep_db;
        },
        MIN_DELTA_BETA_LOG10,
        max_log_delta);
    const double beta = (1.0 / 3.0) - std::pow(10.0, log_delta);
    return {.ScaleVolts = v_p1db / SolveUP1dBTanhCubic(beta), .Shape = beta};
}

CurveCalibration CalibrateTwoTanhBlend(const double v_p1db, const double target_sep_db) {
    const double log_gamma = BisectMonotonicRoot(
        [target_sep_db](const double lg) {
            const double gamma = std::pow(10.0, lg);
            const double u_p1db = SolveUP1dBBlend(gamma);
            const double c3 = ((1.0 - BLEND_ALPHA) + BLEND_ALPHA * gamma * gamma) / 3.0;
            const double sep_db = DECIBELS_PER_AMPLITUDE_DECADE * std::log10(std::sqrt(4.0 / (3.0 * c3)) / u_p1db);
            return sep_db - target_sep_db;
        },
        0.0,
        MAX_LOG10_GAMMA);
    const double gamma = std::pow(10.0, log_gamma);
    return {.ScaleVolts = v_p1db / SolveUP1dBBlend(gamma), .Shape = gamma};
}

} // namespace

/**
 * @brief   Constructs a unilateral two-port RF IC block and calibrates its small-signal, noise, and compression laws.
 * @param[in] in_node   Input MNA node unknown index, or `-1` for ground.
 * @param[in] out_node  Output MNA node unknown index, or `-1` for ground.
 * @param[in] ref_node  Shared reference MNA node unknown index, or `-1` for ground.
 * @param[in] params    Datasheet parameters, already validated by the compiler.
 */
RfBlockDevice::RfBlockDevice(const int in_node, const int out_node, const int ref_node, const RfBlockParameters &params)
    : m_InNode(in_node), m_OutNode(out_node), m_RefNode(ref_node), m_Params(params),
      m_InputConductance(1.0 / params.InputImpedanceOhms), m_OutputConductance(1.0 / params.OutputImpedanceOhms) {
    const double power_gain = std::pow(10.0, params.GainDecibels / DECIBELS_PER_POWER_DECADE);
    m_SmallSignalGm = 2.0 * std::sqrt(power_gain) / std::sqrt(params.InputImpedanceOhms * params.OutputImpedanceOhms);

    const double noise_factor = std::pow(10.0, params.NoiseFigureDecibels / DECIBELS_PER_POWER_DECADE);
    const double four_k_t0 = 4.0 * BOLTZMANN_CONSTANT * RF_NOISE_REFERENCE_KELVIN;
    m_OutputNoisePsd = std::max(0.0, four_k_t0 * (noise_factor - 1.0) * power_gain / params.OutputImpedanceOhms);

    CalibrateCompression(params);
}

void RfBlockDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext & /*time*/) {
    StampConductance(sys, m_InNode, m_RefNode, m_InputConductance);
    StampConductance(sys, m_OutNode, m_RefNode, m_OutputConductance);

    const double v_in = NodeVoltage(x, m_InNode) - NodeVoltage(x, m_RefNode);
    const TransconductancePoint point = EvaluateTransconductance(v_in);
    const double i_eq = point.Current - point.Derivative * v_in;

    // Output current flows ref -> out (entering out, leaving ref) for non-inverting gain
    sys.AddA(m_OutNode, m_InNode, -point.Derivative);
    sys.AddA(m_OutNode, m_RefNode, point.Derivative);
    sys.AddA(m_RefNode, m_InNode, point.Derivative);
    sys.AddA(m_RefNode, m_RefNode, -point.Derivative);
    sys.AddRhs(m_OutNode, i_eq);
    sys.AddRhs(m_RefNode, -i_eq);
}

double RfBlockDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    const double v_in = NodeVoltage(x, m_InNode) - NodeVoltage(x, m_RefNode);
    const double v_out = NodeVoltage(x, m_OutNode) - NodeVoltage(x, m_RefNode);
    const double i_in = m_InputConductance * v_in;
    const double i_out = m_OutputConductance * v_out - EvaluateTransconductance(v_in).Current;
    if (terminal == 0) {
        return i_in;
    }
    if (terminal == 1) {
        return i_out;
    }
    return -(i_in + i_out);
}

std::complex<double> RfBlockDevice::AcTerminalCurrent(const int terminal,
                                                      const std::vector<double> &x_dc,
                                                      const std::vector<std::complex<double>> &x_ac,
                                                      const double /*omega*/) const {
    const double v_in_dc = NodeVoltage(x_dc, m_InNode) - NodeVoltage(x_dc, m_RefNode);
    const double gm = EvaluateTransconductance(v_in_dc).Derivative;
    const std::complex<double> v_in = AcBranchVoltage(x_ac, m_InNode, m_RefNode);
    const std::complex<double> v_out = AcBranchVoltage(x_ac, m_OutNode, m_RefNode);
    const std::complex<double> i_in = m_InputConductance * v_in;
    const std::complex<double> i_out = m_OutputConductance * v_out - gm * v_in;
    if (terminal == 0) {
        return i_in;
    }
    if (terminal == 1) {
        return i_out;
    }
    return -(i_in + i_out);
}

double RfBlockDevice::OutputNoiseVariance(const std::vector<double> & /*x_dc*/,
                                          const std::vector<std::complex<double>> &adjoint,
                                          const double /*frequency_hz*/) const {
    if (m_OutputNoisePsd <= 0.0) {
        return 0.0;
    }
    const std::complex<double> transfer = AcBranchVoltage(adjoint, m_OutNode, m_RefNode);
    return m_OutputNoisePsd * std::norm(transfer);
}

std::unique_ptr<Device> RfBlockDevice::Clone() const {
    return std::make_unique<RfBlockDevice>(*this);
}

bool RfBlockDevice::SupportsHarmonicBalance() const {
    return true;
}

void RfBlockDevice::CalibrateCompression(const RfBlockParameters &params) {
    if (!params.InputP1dBDbm && !params.InputIip3Dbm) {
        m_Mode = CompressionMode::LINEAR;
        return;
    }
    if (params.InputP1dBDbm && !params.InputIip3Dbm) {
        m_Mode = CompressionMode::TANH_CUBIC;
        m_CurveShape = 0.0;
        m_ScaleVolts = DbmToPeakVoltage(*params.InputP1dBDbm, params.InputImpedanceOhms) / PURE_TANH_U_P1DB;
        return;
    }
    if (!params.InputP1dBDbm && params.InputIip3Dbm) {
        m_Mode = CompressionMode::TANH_CUBIC;
        m_CurveShape = 0.0;
        m_ScaleVolts = 0.5 * DbmToPeakVoltage(*params.InputIip3Dbm, params.InputImpedanceOhms);
        return;
    }

    const double v_p1db = DbmToPeakVoltage(*params.InputP1dBDbm, params.InputImpedanceOhms);
    const double sep_db = *params.InputIip3Dbm - *params.InputP1dBDbm;
    const double pure_tanh_sep_db = PureTanhSeparationDb();
    if (std::abs(sep_db - pure_tanh_sep_db) <= 1e-9) {
        m_Mode = CompressionMode::TANH_CUBIC;
        m_CurveShape = 0.0;
        m_ScaleVolts = v_p1db / PURE_TANH_U_P1DB;
    } else if (sep_db > pure_tanh_sep_db) {
        const CurveCalibration cal = CalibrateTanhCubic(v_p1db, sep_db);
        m_Mode = CompressionMode::TANH_CUBIC;
        m_ScaleVolts = cal.ScaleVolts;
        m_CurveShape = cal.Shape;
    } else {
        const CurveCalibration cal = CalibrateTwoTanhBlend(v_p1db, sep_db);
        m_Mode = CompressionMode::TWO_TANH_BLEND;
        m_ScaleVolts = cal.ScaleVolts;
        m_CurveShape = cal.Shape;
    }
}

RfBlockDevice::TransconductancePoint RfBlockDevice::EvaluateTransconductance(const double v_in) const {
    if (m_Mode == CompressionMode::LINEAR) {
        return {.Current = m_SmallSignalGm * v_in, .Derivative = m_SmallSignalGm};
    }
    const double x = v_in / m_ScaleVolts;
    if (m_Mode == CompressionMode::TANH_CUBIC) {
        const double arg = x + m_CurveShape * x * x * x;
        const double t = std::tanh(arg);
        const double sech2 = 1.0 - t * t;
        const double slope =
            (sech2 > 0.0 && std::isfinite(x)) ? m_SmallSignalGm * sech2 * (1.0 + 3.0 * m_CurveShape * x * x) : 0.0;
        return {.Current = m_SmallSignalGm * m_ScaleVolts * t, .Derivative = slope};
    }
    const double t1 = std::tanh(x);
    const double t2 = std::tanh(m_CurveShape * x);
    const double current =
        m_SmallSignalGm * m_ScaleVolts * ((1.0 - BLEND_ALPHA) * t1 + (BLEND_ALPHA / m_CurveShape) * t2);
    const double slope = m_SmallSignalGm * ((1.0 - BLEND_ALPHA) * (1.0 - t1 * t1) + BLEND_ALPHA * (1.0 - t2 * t2));
    return {.Current = current, .Derivative = slope};
}

} // namespace Nodalys
