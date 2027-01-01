/**
 * @file    dense_output.cpp
 * @brief   Continuous polynomial interpolation over accepted transient steps using smooth step history.
 */

#include "analyses/transient/dense_output.h"

#include "compiler/compiled_circuit.h"
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace Nodalys {

namespace {

constexpr double TRUNCATION_TOLERANCE_FACTOR = 7.0;

double TruncationErrorFactor(const IntegrationMethod method, const double step, const double previous_step) {
    const double cube = step * step * step;
    if (method == IntegrationMethod::GEAR2) {
        const double ratio = step / previous_step;
        return cube * (1.0 + ratio) * (1.0 + ratio) / (ratio * (1.0 + 2.0 * ratio));
    }
    return 0.5 * cube;
}

} // namespace

/**
 * @brief   Computes Lagrange interpolation weights at `target_time` using smooth step history up to cubic order.
 * @details Uses degree 1 when `PreviousStep <= 0`, degree 2 when `OlderStep <= 0`, and degree 3 otherwise. Because
 *          step history resets at every corner or switch, the interpolant drops to linear across discontinuities and
 *          avoids overshoot.
 * @param[in] target_time  Uniform output grid instant inside `[grid.StartTime, grid.EndTime]`.
 * @param[in] grid         Current step endpoints and prior smooth step durations.
 * @return  Basis weights multiplying `(Older, Old, Start, End)`.
 */
InterpolationWeights ComputeDenseOutputWeights(const double target_time, const DenseTimeGrid &grid) {
    const double h = grid.EndTime - grid.StartTime;
    if (h <= 0.0) {
        return {.End = 1.0, .LinearAlpha = 1.0};
    }
    const double tau = std::clamp(target_time - grid.StartTime, 0.0, h);
    const double alpha = tau / h;
    if (grid.PreviousStep <= 0.0) {
        return {.Start = 1.0 - alpha, .End = alpha, .LinearAlpha = alpha};
    }
    const double hp = grid.PreviousStep;
    if (grid.OlderStep <= 0.0) {
        const double w_old = tau * (tau - h) / (hp * (hp + h));
        const double w_start = -(tau + hp) * (tau - h) / (hp * h);
        const double w_end = tau * (tau + hp) / (h * (hp + h));
        return {.Old = w_old, .Start = w_start, .End = w_end, .LinearAlpha = alpha};
    }
    const double ho = grid.OlderStep;
    const double u0 = tau + hp + ho;
    const double u1 = tau + hp;
    const double u2 = tau;
    const double u3 = tau - h;
    return {.Older = (u1 * u2 * u3) / (-ho * (hp + ho) * (h + hp + ho)),
            .Old = (u0 * u2 * u3) / (ho * hp * (h + hp)),
            .Start = (u0 * u1 * u3) / (-hp * h * (hp + ho)),
            .End = (u0 * u1 * u2) / ((h + hp + ho) * (h + hp) * h),
            .LinearAlpha = alpha};
}

/**
 * @brief   Evaluates the dense-output interpolant for one state or current vector using precomputed weights.
 * @param[in]  weights  Lagrange basis weights at the target time.
 * @param[in]  points   Four history vectors corresponding to `(Older, Old, Start, End)`.
 * @param[out] out      Interpolated output vector resized to match `points.Start`.
 */
void EvaluateDenseOutput(const InterpolationWeights &weights, const DensePoints &points, std::vector<double> &out) {
    out.resize(points.Start.size());
    const bool has_old = weights.Old != 0.0;
    const bool has_older = weights.Older != 0.0;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double s = points.Start[i];
        const double e = points.End[i];
        double value = weights.Start * s + weights.End * e;
        if (has_old) {
            value += weights.Old * points.Old[i];
        }
        if (has_older) {
            value += weights.Older * points.Older[i];
        }
        if (has_old) {
            const double d_se = e - s;
            const double d_os = s - points.Old[i];
            const double eps = 1e-12 * std::max({std::fabs(s), std::fabs(e), 1.0});
            const bool is_flat_end = std::fabs(d_se) <= eps;
            const bool same_dir = (!is_flat_end && d_os * d_se > 0.0) || (is_flat_end && std::fabs(d_os) <= eps);
            const bool is_monotone = same_dir && (!has_older || (points.Old[i] - points.Older[i]) * d_os >= 0.0);
            const double lo = std::min(s, e);
            const double hi = std::max(s, e);
            const double linear = s + weights.LinearAlpha * d_se;
            const double overshoot = std::max(lo - value, value - hi);
            const bool wild_overshoot = overshoot > 0.05 * std::max({std::fabs(s), std::fabs(e), 1e-12});
            if (is_monotone) {
                value = std::clamp(value, lo, hi);
            } else if (wild_overshoot) {
                value = linear;
            }
        }
        out[i] = value;
    }
}

/**
 * @brief   Limits the first steps until there is enough history to estimate winding current error.
 * @param[in] quantities  Tolerance scale of each unknown.
 * @param[in] initial     Initial solution in MNA order.
 * @param[in] options     Relative and absolute error tolerances.
 * @return  Fraction of the initial step, or one for circuits without windings.
 */
double WindingStartupFraction(const std::vector<DynamicQuantity> &quantities,
                              const std::vector<double> &initial,
                              const ConvergenceOptions &options) {
    double peak_current = 0.0;
    bool has_winding = false;
    for (std::size_t i = 0; i < quantities.size(); ++i) {
        if (quantities[i] == DynamicQuantity::CURRENT) {
            has_winding = true;
            peak_current = std::max(peak_current, std::abs(initial[i]));
        }
    }
    if (!has_winding) {
        return 1.0;
    }
    // An unenergized winding has no scale yet, so use one ampere to normalize the absolute tolerance
    constexpr double REFERENCE_CURRENT = 1.0;
    const double scale = peak_current > 0.0 ? peak_current : REFERENCE_CURRENT;
    // Backward Euler starts with quadratic local error. A zero relative tolerance still allows absolute error
    return std::min(1.0, std::sqrt(std::max(options.RelTol, options.CurrentAbsTol / scale)));
}

/**
 * @brief   Estimates the local truncation error of a step as a share of what the tolerances allow.
 * @param[in] quantities    Tolerance scale of each dynamic unknown.
 * @param[in] grid          Step time span and lengths of the prior two smooth steps.
 * @param[in] x_points      Four solution vectors `(Older, Old, Start, End)`.
 * @param[in] method        Integration method used on the step.
 * @param[in] options       Relative, voltage and current tolerances.
 * @return  Largest error-to-tolerance ratio across dynamic unknowns, or `0.0` before three smooth steps exist.
 */
double EstimateTruncationRatio(const std::vector<DynamicQuantity> &quantities,
                               const DenseTimeGrid &grid,
                               const DensePoints &x_points,
                               const IntegrationMethod method,
                               const ConvergenceOptions &options) {
    if (grid.PreviousStep <= 0.0 || grid.OlderStep <= 0.0) {
        return 0.0;
    }
    const double step = grid.EndTime - grid.StartTime;
    const double factor = TruncationErrorFactor(method, step, grid.PreviousStep);
    double ratio = 0.0;
    for (std::size_t i = 0; i < quantities.size(); ++i) {
        if (quantities[i] == DynamicQuantity::NONE) {
            continue;
        }
        const double d1 = (x_points.End[i] - x_points.Start[i]) / step;
        const double d2 = (x_points.Start[i] - x_points.Old[i]) / grid.PreviousStep;
        const double d3 = (x_points.Old[i] - x_points.Older[i]) / grid.OlderStep;
        const double d12 = (d1 - d2) / (step + grid.PreviousStep);
        const double d23 = (d2 - d3) / (grid.PreviousStep + grid.OlderStep);
        const double d123 = (d12 - d23) / (step + grid.PreviousStep + grid.OlderStep);
        const double error = factor * std::fabs(d123);
        const double scale =
            std::max({std::fabs(x_points.End[i]), std::fabs(x_points.Start[i]), std::fabs(x_points.Old[i])});
        const double abs_tol =
            quantities[i] == DynamicQuantity::CURRENT ? options.CurrentAbsTol : options.VoltageAbsTol;
        const double tolerance = TRUNCATION_TOLERANCE_FACTOR * (options.RelTol * scale + abs_tol);
        ratio = std::max(ratio, error / tolerance);
    }
    return ratio;
}

} // namespace Nodalys
