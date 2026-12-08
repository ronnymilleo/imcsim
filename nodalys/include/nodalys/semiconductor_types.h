/**
 * @file    semiconductor_types.h
 * @brief   Semiconductor compact-model parameter structures for Nodalys.
 */

#ifndef NODALYS_SEMICONDUCTOR_TYPES_H
#define NODALYS_SEMICONDUCTOR_TYPES_H

#include <limits>
#include <optional>

namespace Nodalys {

/**
 * @struct  BjtParameters
 * @brief   Gummel-Poon BJT device parameters.
 */
struct BjtParameters {
    double SaturationCurrent = 1e-16;
    double ForwardBeta = 100.0;
    double ReverseBeta = 1.0;
    double EarlyVoltage = 0.0;
    double ForwardKneeCurrent = 0.0;
    double LeakageSaturationCurrent = 0.0;
    double LeakageEmissionCoefficient = 1.5;
    double BaseResistance = 0.0;
    double CollectorResistance = 0.0;
    double EmitterResistance = 0.0;
    double EmitterCapacitance = 0.0;
    double CollectorCapacitance = 0.0;
    double TransitTime = 0.0;
    /// Band gap `EG` in electron-volts, which sets how fast the saturation currents grow with the temperature.
    double EnergyGap = 1.11;
    /// Exponent `XTI` of the temperature ratio in the growth of the saturation currents.
    double SaturationCurrentExponent = 3.0;
    double BetaExponent = 0.0; ///< Exponent `XTB` of the temperature ratio in the forward and reverse current gains.

    /**
     * @brief   Compares two BjtParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const BjtParameters &) const = default;
};

/**
 * @struct  DiacParameters
 * @brief   Breakover figures of a DIAC, the gate-less bidirectional trigger diode, as a datasheet gives them.
 * @details A DIAC blocks either way until the magnitude of its voltage reaches the breakover voltage \f$V_{BO}\f$,
 *          then snaps back onto the on-state line \f$V = V_0 + R_T I_T\f$, mirrored about zero, and releases when the
 *          magnitude of its current falls below \f$I_H\f$. The snapback a datasheet gives as \f$\Delta V\f$ is
 *          \f$V_{BO} - V_0\f$, read at the current where the slope resistance is negligible.
 */
struct DiacParameters {
    double BreakoverVoltage = 32.0;   ///< \f$V_{BO}\f$: voltage magnitude that fires the device, in Volts.
    double OnThresholdVoltage = 27.0; ///< Threshold \f$V_0\f$ of the on-state line, in Volts.
    double OnResistance = 10.0;       ///< Slope resistance \f$R_T\f$ of the on-state line, in Ohms.
    double OffResistance = 1e9;       ///< Blocking resistance below the breakover, in Ohms.
    double HoldingCurrent = 1e-3;     ///< \f$I_H\f$: current magnitude below which the device releases, in Amperes.

    /**
     * @brief   Compares two DiacParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const DiacParameters &) const = default;
};

/**
 * @struct  DiodeParameters
 * @brief   Shockley diode and junction charge parameters matching Berkeley SPICE3.
 */
struct DiodeParameters {
    double SaturationCurrent = 1e-14;
    double EmissionCoefficient = 1.0;
    double SeriesResistance = 0.0;
    double BreakdownVoltage = 100.0;
    double BreakdownCurrent = 1e-3;
    double JunctionCapacitance = 0.0;
    double JunctionPotential = 1.0;
    double GradingCoefficient = 0.5;
    double TransitTime = 0.0;
    /// Band gap `EG` in electron-volts, which sets how fast the saturation current grows with the temperature.
    double EnergyGap = 1.11;
    /// Exponent `XTI` of the temperature ratio in the growth of the saturation current.
    double SaturationCurrentExponent = 3.0;

    /**
     * @brief   Compares two DiodeParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const DiodeParameters &) const = default;
};

/**
 * @struct  IgbtParameters
 * @brief   Datasheet figures of an N-channel IGBT, the MOS-gated bipolar switch of power converters.
 * @details The collector current is the smaller of two limits, blended smoothly so Newton and the harmonic balance see
 * a continuous slope: the channel, which saturates at \f$K/2\,(V_{GE} - V_{GE(th)})^2\f$ with
 *          \f$K = g_{fs}^2 / (2 I_{gfs})\f$ from the transconductance at its test current, and the on-state line
 *          \f$V_{CE(sat)} = V_0 + R_{CE} I_C\f$ of the conducting bipolar part. The capacitances are those of the
 *          datasheet, constant: \f$C_{res}\f$ from gate to collector, which makes the Miller plateau,
 *          \f$C_{ies} - C_{res}\f$ from gate to emitter and \f$C_{oes} - C_{res}\f$ from collector to emitter. When the
 *          channel current falls in a transient, the charge stored in the drift region keeps a tail current flowing:
 *          a fraction of the current that fell, decaying with its time constant. The device blocks reverse voltage
 *          with its off-state leakage only, without breakdown; `AntiParallelDiode` adds the diode many IGBTs carry in
 *          the same package, from emitter to collector.
 */
struct IgbtParameters {
    double GateThresholdVoltage = 5.5;     ///< \f$V_{GE(th)}\f$: gate voltage the channel opens at, in Volts.
    double Transconductance = 10.0;        ///< \f$g_{fs}\f$ at the test current, in Siemens.
    double TransconductanceCurrent = 20.0; ///< \f$I_{gfs}\f$: collector current \f$g_{fs}\f$ is given at, in Amperes.
    double OnThresholdVoltage = 0.8;       ///< \f$V_0\f$ of the on-state line, in Volts.
    double OnResistance = 0.04;            ///< \f$R_{CE}\f$: slope resistance of the on-state line, in Ohms.
    double OffResistance = 1e9;            ///< Collector-emitter leakage resistance of the off-state, in Ohms.
    double InputCapacitance = 1.5e-9;      ///< \f$C_{ies}\f$, in Farads.
    double OutputCapacitance = 100e-12;    ///< \f$C_{oes}\f$, in Farads.
    double ReverseTransferCapacitance = 30e-12; ///< \f$C_{res}\f$, the Miller capacitance, in Farads.
    double TailFraction = 0.2;                  ///< Share of the falling current the tail starts at, from 0 to 1.
    double TailTimeConstant = 200e-9;           ///< Time constant the tail decays with, in seconds.
    /// The diode from emitter to collector of a co-packaged IGBT, or none.
    std::optional<DiodeParameters> AntiParallelDiode;

    /**
     * @brief   Compares two IgbtParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const IgbtParameters &) const = default;
};

/**
 * @struct  JfetParameters
 * @brief   SPICE Shichman-Hodges JFET parameters with gate PN junctions and depletion capacitances.
 */
struct JfetParameters {
    double ThresholdVoltage = -2.0;       ///< Pinch-off threshold voltage \f$V_{TO}\f$ in Volts.
    double Beta = 1e-4;                   ///< Transconductance parameter \f$\beta\f$ in \f$\text{A}/\text{V}^2\f$.
    double ChannelModulation = 0.0;       ///< Channel-length modulation \f$\lambda\f$ in \f$\text{V}^{-1}\f$.
    double DrainResistance = 0.0;         ///< Ohmic drain resistance \f$R_D\f$ in Ohms.
    double SourceResistance = 0.0;        ///< Ohmic source resistance \f$R_S\f$ in Ohms.
    double GateSaturationCurrent = 1e-14; ///< Gate PN junction saturation current \f$I_S\f$ in Amperes.
    double GateJunctionPotential = 1.0;   ///< Gate PN built-in potential \f$P_B\f$ in Volts.
    double GateSourceCapacitance = 0.0;   ///< Zero-bias gate-source depletion capacitance \f$C_{GS}\f$ in Farads.
    double GateDrainCapacitance = 0.0;    ///< Zero-bias gate-drain depletion capacitance \f$C_{GD}\f$ in Farads.
    double DepletionCapCoeff = 0.5;       ///< Forward-bias depletion capacitance coefficient \f$F_C\f$.
    double BetaTempCoeff = 0.0;           ///< Exponential \f$\beta\f$ temperature coefficient `BETATCE` in %/K.
    double VtoTempCoeff = 0.0;            ///< Linear \f$V_{TO}\f$ temperature coefficient `VTOTC` in V/K.
    double FlickerNoiseCoeff = 0.0;       ///< Flicker noise coefficient \f$K_F\f$.
    double FlickerNoiseExponent = 1.0;    ///< Flicker noise current exponent \f$A_F\f$.

    /**
     * @brief   Compares two JfetParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const JfetParameters &) const = default;
};

/**
 * @struct  MesfetParameters
 * @brief   Curtice-quadratic MESFET parameters for GaAs/SiC RF and switching devices.
 */
struct MesfetParameters {
    double ThresholdVoltage = -2.0;       ///< Pinch-off threshold voltage \f$V_{TO}\f$ in Volts.
    double Beta = 2.5e-3;                 ///< Transconductance parameter \f$\beta\f$ in \f$\text{A}/\text{V}^2\f$.
    double Alpha = 2.0;                   ///< Hyperbolic saturation knee parameter \f$\alpha\f$ in \f$\text{V}^{-1}\f$.
    double ChannelModulation = 0.0;       ///< Channel-length modulation \f$\lambda\f$ in \f$\text{V}^{-1}\f$.
    double DrainResistance = 0.0;         ///< Ohmic drain resistance \f$R_D\f$ in Ohms.
    double SourceResistance = 0.0;        ///< Ohmic source resistance \f$R_S\f$ in Ohms.
    double GateSaturationCurrent = 1e-14; ///< Schottky gate saturation current \f$I_S\f$ in Amperes.
    double GateJunctionPotential = 1.0;   ///< Gate Schottky built-in potential \f$P_B\f$ in Volts.
    double GateSourceCapacitance = 0.0;   ///< Zero-bias gate-source depletion capacitance \f$C_{GS}\f$ in Farads.
    double GateDrainCapacitance = 0.0;    ///< Zero-bias gate-drain depletion capacitance \f$C_{GD}\f$ in Farads.
    double DepletionCapCoeff = 0.5;       ///< Forward-bias depletion capacitance coefficient \f$F_C\f$.
    double FlickerNoiseCoeff = 0.0;       ///< Flicker noise coefficient \f$K_F\f$.
    double FlickerNoiseExponent = 1.0;    ///< Flicker noise current exponent \f$A_F\f$.

    /**
     * @brief   Compares two MesfetParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const MesfetParameters &) const = default;
};

/**
 * @struct  MosfetParameters
 * @brief   Level-1 Shichman-Hodges MOSFET parameters, with the diode from the body, tied to the source, to the drain.
 */
struct MosfetParameters {
    double ThresholdVoltage = 0.0;
    double Transconductance = 2e-5;
    double ChannelModulation = 0.0;
    double DrainResistance = 0.0;
    double SourceResistance = 0.0;
    double GateSourceOverlap = 0.0;
    double GateDrainOverlap = 0.0;
    double Width = 100e-6;
    double Length = 100e-6;
    /// Surface potential `PHI` in volts, which the threshold voltage follows with the temperature.
    double SurfacePotential = 0.6;
    /// The body diode: the drain junction of level 1 with its ngspice defaults (`IS` of 10 fA, `PB` of 0.8 V), and
    /// no breakdown, as ngspice has none when `BV` is not given.
    DiodeParameters BodyDiode{.BreakdownVoltage = std::numeric_limits<double>::infinity(), .JunctionPotential = 0.8};

    /**
     * @brief   Compares two MosfetParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const MosfetParameters &) const = default;
};

/**
 * @struct  ThyristorParameters
 * @brief   Latching switch parameters of a thyristor (SCR) or a TRIAC, as a datasheet gives them.
 * @details The on-state is the datasheet line \f$V_{TM} = V_0 + R_T I_T\f$; the gate fires the device when its current
 *          reaches \f$I_{GT}\f$, and the latch releases when the main current falls below \f$I_H\f$ with the gate
 *          removed. The latching current \f$I_L\f$ is not modeled separately: the gate sustains conduction until the
 *          main current reaches the holding current. The second-order figures are optional: `CriticalDvDt` fires a
 *          blocking device on a faster rise of the main-terminal voltage, as the displacement current through the
 *          junction capacitance does, and `TurnOffTime` keeps it re-firable on a re-applied forward voltage for that
 *          long after a release. `HoldingCurrentTemperatureCoefficient` lets \f$I_H\f$ follow the temperature of the
 *          run. With `IsBidirectional` the device is a TRIAC: it conducts and blocks both ways, the gate fires it in
 *          all four quadrants, and the holding, breakover, dv/dt and recovery figures apply to the magnitude of the
 *          main current and voltage. A positive `GateTurnOffCurrent` makes it a GTO, a one-way device whose gate
 *          junction conducts both ways: a negative gate current of at least \f$I_{GQ}\f$ releases the latch while the
 *          main current still flows.
 */
struct ThyristorParameters {
    double OnResistance = 0.01;       ///< Slope resistance \f$R_T\f$ of the on-state line, in Ohms.
    double OnThresholdVoltage = 0.9;  ///< Threshold \f$V_0\f$ of the on-state line, in Volts.
    double OffResistance = 1e9;       ///< Blocking resistance of the off-state, in Ohms.
    double HoldingCurrent = 5e-3;     ///< \f$I_H\f$: main current below which the latch releases, in Amperes.
    double GateTriggerCurrent = 1e-3; ///< \f$I_{GT}\f$: gate current that fires the device, in Amperes.
    double GateTriggerVoltage = 0.7;  ///< \f$V_{GT}\f$: gate junction threshold, in Volts.
    double GateResistance = 100.0;    ///< \f$R_G\f$: series gate resistance, in Ohms.
    double BreakoverVoltage = 0.0;    ///< \f$V_{BO}\f$: breakover voltage; zero disables it, in Volts.
    /// Critical \f$dv/dt\f$: a faster rise of the main-terminal voltage fires a blocking device; zero disables it,
    /// in Volts per second.
    double CriticalDvDt = 0.0;
    /// \f$t_q\f$: recovery time after a release, during which a re-applied forward voltage re-fires the device;
    /// zero disables it, in seconds.
    double TurnOffTime = 0.0;
    /// Exponential temperature coefficient \f$k\f$ of the holding current, \f$I_H(T) = I_H\, e^{k (T - T_{nom})}\f$,
    /// where \f$I_H\f$ is given at the nominal temperature; a negative value makes it fall as the device heats, as
    /// datasheets show, and zero keeps it constant, in 1 per kelvin.
    double HoldingCurrentTemperatureCoefficient = 0.0;
    /// \f$I_{GQ}\f$: magnitude of the negative gate current that releases a conducting GTO whatever its main
    /// current; zero leaves the device an SCR or a TRIAC, which only the holding current releases, in Amperes.
    double GateTurnOffCurrent = 0.0;
    /// True for a TRIAC, which conducts both ways and fires in all four gate quadrants; false for a one-way SCR.
    bool IsBidirectional = false;

    /**
     * @brief   Compares two ThyristorParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const ThyristorParameters &) const = default;
};

/**
 * @struct  VdmosParameters
 * @brief   Power vertical DMOS transistor parameters with internal gate resistance, nonlinear Miller capacitance,
 *          and intrinsic source-to-drain body diode.
 */
struct VdmosParameters {
    double ThresholdVoltage = 2.0;        ///< Gate threshold voltage \f$V_{TO}\f$ in Volts.
    double Transconductance = 1.0;        ///< Transconductance gain factor \f$K_P\f$ in \f$\text{A}/\text{V}^2\f$.
    double ChannelModulation = 0.0;       ///< Channel-length modulation \f$\lambda\f$ in \f$\text{V}^{-1}\f$.
    double DrainResistance = 0.0;         ///< Series drain resistance \f$R_D\f$ in Ohms.
    double SourceResistance = 0.0;        ///< Series source resistance \f$R_S\f$ in Ohms.
    double GateResistance = 0.0;          ///< Series gate resistance \f$R_G\f$ in Ohms.
    double GateSourceCapacitance = 0.0;   ///< Linear gate-source capacitance \f$C_{GS}\f$ in Farads.
    double GateDrainMinCapacitance = 0.0; ///< Minimum high-voltage Miller capacitance \f$C_{GD,\min}\f$ in Farads.
    double GateDrainMaxCapacitance = 0.0; ///< Zero/forward-bias Miller capacitance \f$C_{GD,\max}\f$ in Farads.
    double MillerShapeA = 1.0;            ///< Arctangent Miller transition slope factor \f$a\f$ in \f$\text{V}^{-1}\f$.
    double SurfacePotential = 0.6;        ///< Surface potential \f$\phi\f$ for threshold temperature tracking.
    double FlickerNoiseCoeff = 0.0;       ///< Flicker noise coefficient \f$K_F\f$.
    double FlickerNoiseExponent = 1.0;    ///< Flicker noise current exponent \f$A_F\f$.
    /// Intrinsic body-drain diode parameters.
    DiodeParameters BodyDiode{.BreakdownVoltage = std::numeric_limits<double>::infinity(), .JunctionPotential = 0.8};

    /**
     * @brief   Compares two VdmosParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const VdmosParameters &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_SEMICONDUCTOR_TYPES_H
