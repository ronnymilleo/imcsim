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
    double Mu = 104.3;                         ///< Amplification factor \f$\mu\f$.
    double Exponent = 1.138;                   ///< Space-charge exponent \f$E_x\f$.
    double Kg1 = 937.9;                        ///< Plate current scaling constant \f$K_{g1}\f$.
    double Kp = 665.5;                         ///< Low-current shaping constant \f$K_p\f$.
    double Kvb = 9332.2;                       ///< Knee voltage parameter \f$K_{vb}\f$.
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

/**
 * @struct  PentodeParameters
 * @brief   Norman Koren pentode / beam-tetrode model parameters with grid conduction and inter-electrode capacitances.
 * @details Screen current follows \f$I_{g2} = 2 E_1^{E_x} / K_{g2}\f$ and plate current follows
 *          \f$I_p = (2 E_1^{E_x} / K_{g1}) \arctan(V_{pk} / K_{vb})\f$ for \f$V_{g2k} > 0\f$ and \f$V_{pk} > 0\f$,
 *          with \f$E_1 = (V_{g2k} / K_p)\,\operatorname{softplus}(K_p (1/\mu + V_{g1k} / V_{g2k}))\f$.
 *          Control-grid conduction turns on smoothly above \f$V_{g1k} = 0\f$ with series resistance `GridResistance`.
 */
struct PentodeParameters {
    double Mu = 11.0;                             ///< Screen-to-control-grid amplification factor \f$\mu\f$.
    double Exponent = 1.35;                       ///< Space-charge exponent \f$E_x\f$.
    double Kg1 = 650.0;                           ///< Plate current scaling constant \f$K_{g1}\f$.
    double Kg2 = 2800.0;                          ///< Screen current scaling constant \f$K_{g2}\f$.
    double Kp = 60.0;                             ///< Low-current cutoff sharpness constant \f$K_p\f$.
    double Kvb = 24.0;                            ///< Plate knee voltage parameter \f$K_{vb}\f$, in Volts.
    double GridResistance = 2000.0;               ///< Forward control-grid conduction resistance \f$R_{gi}\f$, in Ohms.
    double ControlGridPlateCapacitance = 1.0e-12; ///< Control-grid-to-plate capacitance \f$C_{g1p}\f$, in Farads.
    double ControlGridCathodeCapacitance = 15.0e-12; ///< Control-grid-to-cathode capacitance \f$C_{g1k}\f$, in Farads.
    double PlateCathodeCapacitance = 8.0e-12;        ///< Plate-to-cathode capacitance \f$C_{pk}\f$, in Farads.
    double ScreenGridCathodeCapacitance = 1.0e-12;   ///< Screen-grid-to-cathode capacitance \f$C_{g2k}\f$, in Farads.

    /**
     * @brief   Compares two PentodeParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const PentodeParameters &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_VACUUM_TUBE_TYPES_H
