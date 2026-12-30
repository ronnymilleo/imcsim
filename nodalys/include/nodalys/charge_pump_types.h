/**
 * @file    charge_pump_types.h
 * @brief   DC-DC switched-capacitor charge pump (LT1054 / TC1044SCPA / MAX1044) parameter types for Nodalys.
 */

#ifndef NODALYS_CHARGE_PUMP_TYPES_H
#define NODALYS_CHARGE_PUMP_TYPES_H

namespace Nodalys {

/**
 * @enum    ChargePumpTopology
 * @brief   Voltage conversion topology of a switched-capacitor charge pump.
 */
enum class ChargePumpTopology {
    DOUBLER,  ///< Voltage doubler: VOUT ≈ 2 * VDD - 2 * DiodeDrop (e.g. ~17 V from 9 V).
    INVERTER, ///< Voltage inverter: VOUT ≈ -VDD.
};

/**
 * @enum    ChargePumpSimulationMode
 * @brief   Simulation model used for a DC-DC charge pump.
 */
enum class ChargePumpSimulationMode {
    FAST_AVERAGED, ///< Averaged behavioral model (no switching overhead; ideal for multi-second audio WAV runs).
    SWITCHED,      ///< Real two-phase internal oscillator driving external flying and reservoir capacitors.
};

/**
 * @struct  ChargePumpParameters
 * @brief   Electrical and oscillator parameters for a DC-DC charge pump (LT1054 / TC1044SCPA / MAX1044).
 */
struct ChargePumpParameters {
    ChargePumpTopology Topology = ChargePumpTopology::DOUBLER;
    ChargePumpSimulationMode SimulationMode = ChargePumpSimulationMode::FAST_AVERAGED;
    double SwitchingFrequencyHz = 25.0e3; ///< Oscillator frequency in SWITCHED mode, in Hertz.
    double OutputResistance = 15.0;       ///< Effective output resistance in FAST_AVERAGED mode, in Ohms.
    double SwitchResistance = 4.0;        ///< Internal switch on-resistance in SWITCHED mode, in Ohms.
    double DiodeDrop = 0.45;              ///< Forward voltage drop per rectifier diode stage in DOUBLER mode, Volts.
    double QuiescentCurrent = 2.5e-3;     ///< Quiescent supply current from VDD to GND, in Amperes.
    double MaxOutputCurrent = 0.10;       ///< Output current limit in FAST_AVERAGED mode, in Amperes.

    /**
     * @brief   Compares two ChargePumpParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const ChargePumpParameters &) const = default;
};

/**
 * @struct  DualRailChargePumpParameters
 * @brief   Electrical and oscillator parameters for a single-converter dual-rail charge pump (generating both
 *          `VOUT_NEG ≈ -VDD` and `VOUT_POS ≈ 2 * VDD - 2 * DiodeDrop` from a shared oscillator and `CAP_P` node).
 */
struct DualRailChargePumpParameters {
    ChargePumpSimulationMode SimulationMode = ChargePumpSimulationMode::FAST_AVERAGED;
    double SwitchingFrequencyHz = 25.0e3; ///< Pump oscillator frequency in SWITCHED mode, in Hertz.
    double OutputResistance = 15.0;       ///< Per-rail self output resistance in FAST_AVERAGED mode, in Ohms.
    double SwitchResistance = 4.0;        ///< Internal switch on-resistance in SWITCHED mode, in Ohms.
    double DiodeDrop = 0.45;              ///< Forward voltage drop per positive rectifier diode stage, Volts.
    double QuiescentCurrent = 2.5e-3;     ///< Single quiescent supply current from VDD to GND, in Amperes.
    double MaxOutputCurrent = 0.10;       ///< Per-rail output current limit in FAST_AVERAGED mode, in Amperes.
    double BoostCapacitance = 10.0e-6;    ///< Internal positive multiplier flying capacitance in SWITCHED mode, Farads.
    /// Symmetric cross-rail coupling factor in `[0.0, 0.95)` giving `R_cross = CrossCouplingFactor * OutputResistance`.
    double CrossCouplingFactor = 0.5;

    /**
     * @brief   Compares two DualRailChargePumpParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const DualRailChargePumpParameters &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_CHARGE_PUMP_TYPES_H
