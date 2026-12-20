/**
 * @file    vacuum_tube_types.h
 * @brief   Vacuum tube compact-model parameter structures for Nodalys.
 */

#ifndef NODALYS_VACUUM_TUBE_TYPES_H
#define NODALYS_VACUUM_TUBE_TYPES_H

namespace Nodalys {

/**
 * @struct  TriodeParameters
 * @brief   Norman Koren triode model parameters with grid conduction and inter-electrode capacitances.
 * @details Plate current follows the smooth Koren equation \f$I_p = 2 E_1^{E_x} / K_{g1}\f$ for \f$V_{pk} > 0\f$ with
 *          \f$E_1 = (V_{pk} / K_p)\,\operatorname{softplus}(K_p (1/\mu + V_{gk} / \sqrt{K_{vb} + V_{pk}^2}))\f$.
 *          Grid-cathode conduction turns on smoothly above \f$V_{gk} = 0\f$ with series resistance `GridResistance`.
 */
struct TriodeParameters {
    double Mu = 100.0;                         ///< Amplification factor \f$\mu\f$.
    double Exponent = 1.4;                     ///< Space-charge exponent \f$E_x\f$.
    double Kg1 = 1060.0;                       ///< Plate current scaling constant \f$K_{g1}\f$.
    double Kp = 600.0;                         ///< Low-current shaping constant \f$K_p\f$.
    double Kvb = 300.0;                        ///< Knee voltage parameter \f$K_{vb}\f$.
    double GridResistance = 2000.0;            ///< Forward grid conduction resistance \f$R_{gi}\f$, in Ohms.
    double GridPlateCapacitance = 1.7e-12;     ///< Grid-plate (Miller) capacitance \f$C_{gp}\f$, in Farads.
    double GridCathodeCapacitance = 1.6e-12;   ///< Grid-cathode capacitance \f$C_{gk}\f$, in Farads.
    double PlateCathodeCapacitance = 0.46e-12; ///< Plate-cathode capacitance \f$C_{pk}\f$, in Farads.

    /**
     * @brief   Compares two TriodeParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const TriodeParameters &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_VACUUM_TUBE_TYPES_H
