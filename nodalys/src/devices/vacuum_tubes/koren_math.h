/**
 * @file    koren_math.h
 * @brief   Overflow-safe smooth math and grid conduction helpers shared by Norman Koren vacuum tube models.
 */

#ifndef NODALYS_DEVICES_VACUUM_TUBES_KOREN_MATH_H
#define NODALYS_DEVICES_VACUUM_TUBES_KOREN_MATH_H

#include <algorithm>
#include <cmath>

namespace Nodalys {

/// Minimum shunt conductance keeping disconnected or cut-off tube terminals well-conditioned, in Siemens.
inline constexpr double TUBE_GMIN = 1e-12;
/// Thermal smoothing width of the grid-cathode conduction knee, in Volts.
inline constexpr double TUBE_GRID_VT = 0.05;

/**
 * @struct  GridConduction
 * @brief   Smooth grid-to-cathode conduction current and its differential conductance.
 */
struct GridConduction {
    double Current = 0.0;     ///< Current entering the grid and leaving the cathode, in Amperes.
    double Conductance = 0.0; ///< Differential conductance \f$\partial I_g / \partial V_{gk}\f$, in Siemens.
};

/**
 * @brief   Computes \f$\ln(1 + e^u)\f$ without overflow for large positive or negative arguments.
 * @param[in] argument  Input value \f$u\f$.
 * @return  Strictly positive softplus value.
 */
inline double KorenSoftplus(const double argument) {
    return std::max(argument, 0.0) + std::log1p(std::exp(-std::abs(argument)));
}

/**
 * @brief   Computes the logistic sigmoid \f$1 / (1 + e^{-u})\f$, the derivative of KorenSoftplus().
 * @param[in] argument  Input value \f$u\f$.
 * @return  Value in \f$[0, 1]\f$ without overflow.
 */
inline double KorenSigmoid(const double argument) {
    return argument >= 0.0 ? 1.0 / (1.0 + std::exp(-argument)) : std::exp(argument) / (1.0 + std::exp(argument));
}

/**
 * @brief   Evaluates smooth \f$C^\infty\f$ positive-grid conduction between grid and cathode.
 * @param[in] vgk  Grid-cathode voltage \f$V_{gk}\f$, in Volts.
 * @param[in] rgi  Forward grid-cathode resistance \f$R_{gi}\f$, in Ohms; non-positive values fall back to TUBE_GMIN.
 * @return  Current and differential conductance.
 */
inline GridConduction EvaluateGridConduction(const double vgk, const double rgi) {
    if (!std::isfinite(rgi) || rgi <= 0.0) {
        return {.Current = TUBE_GMIN * vgk, .Conductance = TUBE_GMIN};
    }
    const double scaled = vgk / TUBE_GRID_VT;
    const double current = (TUBE_GRID_VT * KorenSoftplus(scaled)) / rgi + TUBE_GMIN * vgk;
    const double conductance = KorenSigmoid(scaled) / rgi + TUBE_GMIN;
    return {.Current = current, .Conductance = conductance};
}

} // namespace Nodalys

#endif // NODALYS_DEVICES_VACUUM_TUBES_KOREN_MATH_H
