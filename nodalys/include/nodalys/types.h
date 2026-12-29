/**
 * @file    types.h
 * @brief   Common types, device parameter structures, and tolerance options for Nodalys.
 */

#ifndef NODALYS_TYPES_H
#define NODALYS_TYPES_H

#include "nodalys/bbd_clock_types.h"
#include "nodalys/bbd_types.h"
#include "nodalys/charge_pump_types.h"
#include "nodalys/compander_types.h"
#include "nodalys/comparator_types.h"
#include "nodalys/linear_regulator_types.h"
#include "nodalys/ota_types.h"
#include "nodalys/semiconductor_types.h"
#include "nodalys/vacuum_tube_types.h"
#include "nodalys/waveform_types.h"
#include <array>
#include <complex>
#include <cstddef>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Nodalys {

/// Unique integer identifier for a circuit node. Ground is always node 0.
using NodeId = int;
inline constexpr NodeId GROUND_NODE = 0;

/**
 * @enum    BoyleInputStage
 * @brief   Input differential pair transistor topology of a Boyle op-amp macromodel.
 */
enum class BoyleInputStage {
    NPN,  ///< NPN bipolar pair hanging from V+, with tail current to V-.
    PNP,  ///< PNP bipolar pair hanging from V-, allowing inputs down to V-.
    JFET, ///< P-channel JFET pair hanging from V-, with picoampere gate bias current.
};

/**
 * @enum    DigitalLevel
 * @brief   Discrete logic states for co-simulation and digital-analog boundary.
 */
enum class DigitalLevel {
    LOW,
    HIGH,
    UNKNOWN,
    HIGH_Z,
};

/**
 * @enum    DigitalOutputMode
 * @brief   Electrical output driver topology for event-driven digital elements.
 */
enum class DigitalOutputMode {
    PUSH_PULL,  ///< Totem-pole driver actively sourcing `VHigh` and sinking `VLow`.
    OPEN_DRAIN, ///< Active pull-down to `VLow`; logic `HIGH` releases the pin into `HIGH_Z`.
    TRI_STATE   ///< Push-pull driver that releases into `HIGH_Z` when output enable is inactive.
};

/**
 * @enum    IntegrationMethod
 * @brief   Formula that turns each charge or flux derivative of a transient into a companion model.
 * @details Both are second order. Backward Euler always takes the first step and the step that leaves a source
 *          corner, whatever the method.
 */
enum class IntegrationMethod {
    TRAPEZOIDAL, ///< A-stable, keeps the amplitude of a lossless resonance, but rings on a stiff mode.
    /// Variable-step BDF-2 (SPICE `method=gear`): L-stable, so it settles stiff switching without ringing, at the
    /// cost of some numerical damping of a lightly damped resonance.
    GEAR2
};

/**
 * @enum    LiveQuantity
 * @brief   Device parameter kinds that a kept model can take without recompiling.
 */
enum class LiveQuantity {
    RESISTANCE,
    DC_VOLTAGE,
    CAPACITANCE,
    INDUCTANCE
};

/**
 * @enum    LogicGateType
 * @brief   Kinds of smooth continuous logic gates.
 */
enum class LogicGateType {
    NOT,
    BUFFER,
    AND,
    NAND,
    OR,
    NOR,
    XOR,
    XNOR,
    SCHMITT_TRIGGER,
};

/**
 * @enum    SemiconductorPolarity
 * @brief   Conduction polarity of a bipolar or MOS transistor.
 */
enum class SemiconductorPolarity {
    NPN,
    PNP,
    NMOS,
    PMOS
};

// Circuit and simulation records

/**
 * @struct  CircuitPort
 * @brief   RF scattering parameter port definition.
 */
struct CircuitPort {
    int Number = 1;
    NodeId Node = 0;
    double ReferenceOhms = 50.0;
    NodeId NegativeNode = 0; ///< Reference terminal of the port (`0` for ground).

    /**
     * @brief   Compares two port descriptors for equality.
     * @return  True when all fields match.
     */
    bool operator==(const CircuitPort &) const = default;
};

/**
 * @struct  DiagnosticMessage
 * @brief   A message emitted by the simulator (e.g. convergence statistics, warnings).
 */
struct DiagnosticMessage {
    std::string Text;
    bool IsError = false;
    /// Optional 1-based circuit node ID this diagnostic points at, or none when not tied to a schematic node.
    std::optional<NodeId> Node;
    /// Optional element name this diagnostic points at (such as a branch current unknown), empty when none.
    std::string Element;
};

/**
 * @struct  NewtonIteration
 * @brief   One Newton iteration of a solve, as the convergence view reads it.
 */
struct NewtonIteration {
    int Iteration = 0;      ///< Position in the trace, counting across the passes of a homotopy fallback.
    double Residual = 0.0;  ///< Largest KCL/KVL mismatch over the tolerance its row allows; 1 converges.
    double StepDelta = 0.0; ///< Largest change from the previous iterate, over the tolerance that unknown allows.
    bool IsLimited = false; ///< A device limited the step, so the iterate is not the raw Newton candidate.

    /**
     * @brief   Compares two NewtonIteration instances for equality.
     * @return  True when every field matches.
     */
    bool operator==(const NewtonIteration &) const = default;
};

/**
 * @struct  LiveChange
 * @brief   An interactive parameter update queued for an element during a live transient run.
 */
struct LiveChange {
    std::string Element;
    LiveQuantity Quantity = LiveQuantity::RESISTANCE;
    double Value = 0.0;

    /**
     * @brief   Compares two live parameter change requests for equality.
     * @return  True when all fields match.
     */
    bool operator==(const LiveChange &) const = default;
};

// Device models

/**
 * @struct  BoyleOpAmpParameters
 * @brief   Datasheet specifications for the Boyle op-amp macromodel (IEEE JSSC 1974).
 */
struct BoyleOpAmpParameters {
    BoyleInputStage InputStage = BoyleInputStage::NPN;
    double OpenLoopGainDecibels = 106.0;
    double GainBandwidth = 1e6;
    double SlewRateVoltsPerMicrosecond = 0.5; ///< Volts per microsecond, as datasheets specify.
    double PhaseMarginDegrees = 60.0;
    double InputBiasCurrent = 80e-9;
    double CommonModeRejectionDecibels = 90.0;
    double OutputResistance = 75.0;
    double ShortCircuitCurrent = 25e-3;
    double PositiveHeadroom = 1.0;
    double NegativeHeadroom = 1.0;
    double SupplyCurrent = 1.7e-3;
    double InputOffsetVoltage = 0.0;

    /**
     * @brief   Compares two BoyleOpAmpParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const BoyleOpAmpParameters &) const = default;
};

/**
 * @struct  DigitalGateParameters
 * @brief   Switching thresholds, timing, and analog bridge impedances for event-driven digital elements.
 */
struct DigitalGateParameters {
    double VLow = 0.0;                                           ///< Low logic level voltage in Volts.
    double VHigh = 5.0;                                          ///< High logic level voltage in Volts.
    double VThresholdLow = 1.5;                                  ///< Falling input switching threshold in Volts.
    double VThresholdHigh = 3.5;                                 ///< Rising input switching threshold in Volts.
    double PropagationDelay = 1e-9;                              ///< Inertial event propagation delay in seconds.
    double RiseTime = 1e-9;                                      ///< D2A output rising edge duration in seconds.
    double FallTime = 1e-9;                                      ///< D2A output falling edge duration in seconds.
    double OutputResistance = 50.0;                              ///< Active D2A output resistance in Ohms.
    double InputResistance = 1e9;                                ///< A2D input pull-down resistance to ground in Ohms.
    double HighZResistance = 1e9;                                ///< High-impedance (`HIGH_Z`) resistance in Ohms.
    DigitalOutputMode OutputMode = DigitalOutputMode::PUSH_PULL; ///< Electrical output stage driver mode.

    /**
     * @brief   Compares two DigitalGateParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const DigitalGateParameters &) const = default;
};

/**
 * @struct  DigitalShiftRegister8Pins
 * @brief   Terminal node assignments for an 8-bit latched serial-in parallel-out shift register (74HC595 / TPIC6B595).
 */
struct DigitalShiftRegister8Pins {
    NodeId Ser = 0;            ///< Serial data input `SER`.
    NodeId SrClk = 0;          ///< Rising-edge shift-register clock `SRCLK`.
    NodeId RClk = 0;           ///< Rising-edge storage latch clock `RCLK`.
    NodeId SrClr = 0;          ///< Asynchronous shift-register clear `SRCLR`.
    NodeId Oe = 0;             ///< Output enable `OE` (or `G` on open-drain power variants).
    std::array<NodeId, 8> Q{}; ///< Parallel latched outputs `Q0`..`Q7` (or `DRAIN0`..`DRAIN7`).
    NodeId QhPrime = 0;        ///< Unlatched cascade serial output `QH'`, always driven push-pull.

    /**
     * @brief   Compares two DigitalShiftRegister8Pins values for equality.
     * @return  True when all node assignments match.
     */
    bool operator==(const DigitalShiftRegister8Pins &) const = default;
};

/**
 * @struct  DigitalShiftRegisterParameters
 * @brief   Timing, polarity, and output-driver configuration for an 8-bit latched shift register.
 */
struct DigitalShiftRegisterParameters {
    /// Shared logic thresholds, propagation delay, edge times, and parallel output stage mode.
    DigitalGateParameters Gate{
        .VLow = 0.0,
        .VHigh = 5.0,
        .VThresholdLow = 1.5,
        .VThresholdHigh = 3.5,
        .PropagationDelay = 12e-9,
        .RiseTime = 1e-9,
        .FallTime = 1e-9,
        .OutputResistance = 50.0,
        .InputResistance = 1e9,
        .HighZResistance = 1e9,
        .OutputMode = DigitalOutputMode::TRI_STATE,
    };
    bool ActiveLowClear = true;            ///< True for active-low `/SRCLR`; false for active-high `SRCLR`.
    bool ActiveLowEnable = true;           ///< True for active-low `/OE` (or `/G`); false for active-high enable.
    bool InvertParallelOutputs = false;    ///< True for open-drain sink parts (`TPIC6B595`: latched 1 sinks low).
    double CascadeOutputResistance = 50.0; ///< Push-pull output resistance of the `QH'` cascade pin in Ohms.

    /**
     * @brief   Compares two DigitalShiftRegisterParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const DigitalShiftRegisterParameters &) const = default;
};

/**
 * @struct  FuseParameters
 * @brief   Datasheet figures of a fuse that blows by I squared t.
 * @details The element heats with the current squared and cools with the time constant I2t / Ih^2, so it never
 *          blows at or below the rated current, and blows a short overload once the current squared times its
 *          duration reaches the melting I2t.
 */
struct FuseParameters {
    double RatedCurrent = 1.0; ///< Largest current the fuse carries for ever, in amperes.
    double MeltingI2t = 1.045; ///< Current squared times time that melts the element in a short overload, in A^2 s.
    double ColdResistance = 0.0964;
    double BlownResistance = 1e9;

    /**
     * @brief   Compares two FuseParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const FuseParameters &) const = default;
};

/**
 * @struct  LaplaceSourceParameters
 * @brief   Rational transfer function coefficients \f$H(s) = \frac{\sum_{k=0}^{m} b_k s^k}{\sum_{k=0}^{n} a_k s^k}\f$
 *          in ascending powers of \f$s\f$ (\f$b_0 + b_1 s + \dots + b_m s^m\f$).
 */
struct LaplaceSourceParameters {
    std::vector<double> Numerator;   ///< Ascending coefficients \f$(b_0, b_1, \dots, b_m)\f$.
    std::vector<double> Denominator; ///< Ascending coefficients \f$(a_0, a_1, \dots, a_n)\f$, \f$m \le n\f$.

    /**
     * @brief   Compares two LaplaceSourceParameters values for equality.
     * @return  True when both numerator and denominator coefficients match.
     */
    bool operator==(const LaplaceSourceParameters &) const = default;
};

/**
 * @struct  SmoothLogicParameters
 * @brief   Physical and analog parameters for C^inf smooth continuous logic gates.
 */
struct SmoothLogicParameters {
    double VLow = 0.0;              ///< Low logic level voltage in Volts.
    double VHigh = 5.0;             ///< High logic level voltage in Volts.
    double VThreshold = 2.5;        ///< Input switching threshold in Volts.
    double TransitionWidth = 0.1;   ///< Delta transition width in Volts for smooth tanh saturation.
    double PropagationDelay = 1e-9; ///< Inertial dynamic propagation delay in seconds.
    double OutputResistance = 50.0; ///< Thevenin output stage resistance in Ohms.
    double InputResistance = 1e9;   ///< High-impedance input leakage resistance in Ohms.
    double Hysteresis = 0.5;        ///< Hysteresis voltage span for Schmitt triggers in Volts.

    /**
     * @brief   Compares two SmoothLogicParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const SmoothLogicParameters &) const = default;
};

/**
 * @struct  SwitchParameters
 * @brief   Voltage-controlled hysteretic switch parameters.
 */
struct SwitchParameters {
    double Threshold = 2.5;
    double Hysteresis = 0.1;
    double OnResistance = 0.01;
    double OffResistance = 1e9;

    /**
     * @brief   Compares two SwitchParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const SwitchParameters &) const = default;
};

/**
 * @struct  TransmissionLineParameters
 * @brief   Electrical parameters of a uniform two-port TEM transmission line (lossless or dispersive lossy).
 * @details The lossless backbone is set by `ImpedanceOhms` (\f$Z_0 > 0\f$) and `DelaySeconds` (\f$T_d > 0\f$), giving
 *          total inductance \f$L = Z_0 T_d\f$ and total capacitance \f$C = T_d / Z_0\f$. Optional conductor and
 *          dielectric losses add frequency-dependent series resistance
 *          \f$R(f) = R_{\text{DC}} + R_{\text{skin}} \sqrt{f / f_{\text{ref}}}\f$ and shunt conductance
 *          \f$G(f) = G_{\text{DC}} + 2\pi f C \tan\delta\f$ in frequency-domain and Harmonic Balance analyses; a line
 *          with any non-zero loss parameter is frequency-domain only and is refused in time-domain transient runs.
 */
struct TransmissionLineParameters {
    double ImpedanceOhms = 50.0;       ///< Lossless characteristic impedance \f$Z_0\f$ in Ohms.
    double DelaySeconds = 1e-9;        ///< One-way propagation delay \f$T_d\f$ in seconds.
    double DcResistanceOhms = 0.0;     ///< Total end-to-end DC series conductor resistance \f$R_{\text{DC}}\f$ in Ohms.
    double SkinResistanceOhms = 0.0;   ///< Skin-effect AC resistance \f$R_{\text{skin}}\f$ at `ReferenceFrequencyHz`.
    double DcConductanceSiemens = 0.0; ///< Total end-to-end DC shunt conductance \f$G_{\text{DC}}\f$ in Siemens.
    double LossTangent = 0.0;          ///< Dielectric loss tangent \f$\tan\delta\f$.
    double ReferenceFrequencyHz = 1e9; ///< Reference frequency \f$f_{\text{ref}}\f$ in Hertz for `SkinResistanceOhms`.

    /**
     * @brief   Reports whether any conductor or dielectric loss parameter is active.
     * @return  True when any of DC resistance, skin resistance, DC conductance, or loss tangent is positive.
     */
    [[nodiscard]] bool IsLossy() const {
        return DcResistanceOhms > 0.0 || SkinResistanceOhms > 0.0 || DcConductanceSiemens > 0.0 || LossTangent > 0.0;
    }

    /**
     * @brief   Compares two TransmissionLineParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const TransmissionLineParameters &) const = default;
};

/**
 * @struct  RfBlockParameters
 * @brief   Behavioral datasheet specifications for a unilateral two-port RF IC block.
 * @details Models matched input and output impedances (\f$Z_{\text{in}}\f$, \f$Z_{\text{out}}\f$), power gain,
 *          two-port noise figure at \f$T_0 = 290\f$ K, and smooth odd-symmetric compression calibrated to optional
 *          input \f$P_{1\text{dB}}\f$ and \f$\text{IIP}_3\f$. Local oscillator phase noise and supply current are
 *          validated datasheet fields carried for system-level chain analysis.
 */
struct RfBlockParameters {
    double GainDecibels = 15.0;                 ///< Small-signal matched power gain in dB.
    double NoiseFigureDecibels = 3.0;           ///< Two-port noise figure in dB (\f$\ge 0\f$).
    std::optional<double> InputP1dBDbm = -10.0; ///< Optional input 1 dB compression point in dBm.
    std::optional<double> InputIip3Dbm = 0.0;   ///< Optional input third-order intercept point in dBm.
    double InputImpedanceOhms = 50.0;           ///< Matched input port impedance in Ohms (\f$> 0\f$).
    double OutputImpedanceOhms = 50.0;          ///< Matched output port impedance in Ohms (\f$> 0\f$).
    std::optional<double> LoPhaseNoiseDbcHz;    ///< Optional LO phase noise density in dBc/Hz.
    double LoPhaseNoiseOffsetHz = 1e6;          ///< Offset frequency for LO phase noise in Hertz (\f$> 0\f$).
    double SupplyCurrentAmps = 0.02;            ///< Quiescent DC supply current in Amperes (\f$\ge 0\f$).

    /**
     * @brief   Compares two RfBlockParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const RfBlockParameters &) const = default;
};

/**
 * @struct  SParameterPoint
 * @brief   The scattering matrix of a linear N-port at one frequency, as a network analyzer measures it.
 */
struct SParameterPoint {
    double FrequencyHz = 0.0;
    /// The \f$N \times N\f$ matrix row by row: entry \f$S_{ij}\f$ sits at index \f$(i - 1) N + (j - 1)\f$.
    std::vector<std::complex<double>> Matrix;

    /**
     * @brief   Compares two SParameterPoint values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const SParameterPoint &) const = default;
};

/**
 * @struct  SParameterBlockParameters
 * @brief   A linear N-port given by a table of scattering matrices, such as one read from a Touchstone file.
 * @details Every port is referred to the same real reference impedance. Between the points of the table each entry is
 *          interpolated linearly in magnitude and in unwrapped phase over frequency; below the first point and above
 *          the last one the edge matrix holds. The DC operating point takes the real part of the first matrix, which is
 *          the measured DC when the table starts at 0 Hz. The block has no time-domain model, so a transient refuses
 *          it.
 */
struct SParameterBlockParameters {
    double ReferenceOhms = 50.0;         ///< Reference impedance \f$Z_0\f$ of every port, in Ohms.
    std::vector<SParameterPoint> Points; ///< At strictly increasing frequencies, at least one.

    /**
     * @brief   Compares two SParameterBlockParameters values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const SParameterBlockParameters &) const = default;
};

/**
 * @struct  ZDomainSourceParameters
 * @brief   Discrete-time rational transfer function
 *          \f$H(z) = \frac{\sum_{k=0}^{m} b_k z^{-k}}{\sum_{k=0}^{n} a_k z^{-k}}\f$ evaluated with zero-order hold at
 *          `SampleRateHz`.
 */
struct ZDomainSourceParameters {
    std::vector<double> Numerator; ///< Ascending \f$z^{-1}\f$ coefficients \f$(b_0, b_1, \dots, b_m)\f$.
    /// Ascending \f$z^{-1}\f$ coefficients \f$(a_0, a_1, \dots, a_n)\f$, \f$a_0 \ne 0\f$.
    std::vector<double> Denominator;
    double SampleRateHz = 1e3; ///< Uniform sampling frequency \f$f_s\f$ in Hertz.

    /**
     * @brief   Compares two ZDomainSourceParameters values for equality.
     * @return  True when all coefficients and the sample rate match.
     */
    bool operator==(const ZDomainSourceParameters &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_TYPES_H
