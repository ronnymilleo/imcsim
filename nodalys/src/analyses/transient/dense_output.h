/**
 * @file    dense_output.h
 * @brief   Continuous polynomial interpolation over accepted transient steps using smooth step history.
 */

#ifndef NODALYS_DENSE_OUTPUT_H
#define NODALYS_DENSE_OUTPUT_H

#include "nodalys/analyses.h"
#include "nodalys/types.h"
#include <vector>

namespace Nodalys {

enum class DynamicQuantity : unsigned char;

/**
 * @struct  DenseTimeGrid
 * @brief   Time span of the current step and lengths of up to two prior smooth steps.
 */
struct DenseTimeGrid {
    double StartTime = 0.0;
    double EndTime = 0.0;
    double PreviousStep = 0.0;
    double OlderStep = 0.0;
};

/**
 * @struct  DensePoints
 * @brief   References to the four history vectors used for degree-1 to degree-3 dense output.
 */
struct DensePoints {
    const std::vector<double> &Older;
    const std::vector<double> &Old;
    const std::vector<double> &Start;
    const std::vector<double> &End;
};

/**
 * @struct  DenseSegment
 * @brief   Full state and current history over one accepted transient step for uniform grid sampling.
 */
struct DenseSegment {
    DenseTimeGrid Grid;
    DensePoints X;
    DensePoints Currents;
};

/**
 * @struct  InterpolationWeights
 * @brief   Lagrange basis weights at a single target instant over `[Older, Old, Start, End]`.
 */
struct InterpolationWeights {
    double Older = 0.0;
    double Old = 0.0;
    double Start = 0.0;
    double End = 0.0;
    double LinearAlpha = 1.0;
};

// Polynomial interpolation & truncation error
[[nodiscard]] InterpolationWeights ComputeDenseOutputWeights(double target_time, const DenseTimeGrid &grid);
void EvaluateDenseOutput(const InterpolationWeights &weights, const DensePoints &points, std::vector<double> &out);
[[nodiscard]] double WindingStartupFraction(const std::vector<DynamicQuantity> &quantities,
                                            const std::vector<double> &initial,
                                            const ConvergenceOptions &options);
[[nodiscard]] double EstimateTruncationRatio(const std::vector<DynamicQuantity> &quantities,
                                             const DenseTimeGrid &grid,
                                             const DensePoints &x_points,
                                             IntegrationMethod method,
                                             const ConvergenceOptions &options);

} // namespace Nodalys

#endif // NODALYS_DENSE_OUTPUT_H
