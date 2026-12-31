/**
 * @file    component.h
 * @brief   Circuit component model shared by the simulator core and the GUI.
 */

#ifndef IMCSIM_COMPONENT_H
#define IMCSIM_COMPONENT_H

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Core {

/**
 * @enum    ComponentType
 * @brief   Kinds of circuit components the simulator supports.
 */
enum class ComponentType {
    RESISTOR,
    CAPACITOR,
    INDUCTOR,
    GROUND,
    VCC,
    VOLTAGE_SOURCE,
    CURRENT_SOURCE,
    DIODE,
    ZENER_DIODE,
    LED,
    NPN,
    PNP,
    NMOS,
    PMOS,
    VCVS,
    VCCS,
    CCCS,
    CCVS,
    BEHAVIORAL_VOLTAGE,
    BEHAVIORAL_CURRENT,
    OP_AMP,
    SUBCIRCUIT,
    NET_LABEL,
    BUS_TAP,
    INITIAL_VOLTAGE,
    NODESET,
    PIN,
    POTENTIOMETER,
    SWITCH,
    PUSH_BUTTON,
    V_SWITCH,
    RELAY,
    FUSE,
    TRANSFORMER,
    TRANSMISSION_LINE,
    TOUCHSTONE_ONE_PORT,
    TOUCHSTONE_TWO_PORT,
    LAPLACE_BLOCK,
    Z_DOMAIN_BLOCK,
    RF_BLOCK,
    AND,
    OR,
    NOT,
    NAND,
    NOR,
    XOR,
    XNOR,
    BUFFER,
    TRI_STATE_BUFFER,
    D_FLIP_FLOP,
    JK_FLIP_FLOP,
    T_FLIP_FLOP,
    SR_FLIP_FLOP,
    CLOCK,
    LOGIC_INPUT,
    LOGIC_OUTPUT,
    SEVEN_SEGMENT,
    THYRISTOR,
    TRIAC,
    DIAC,
    GTO,
    IGBT,
    LOOP_PROBE,
    NJF,
    PJF,
    SPDT,
    DPDT,
    TRIODE,
    PENTODE,
    BBD,
    BBD_CLOCK_DRIVER,
    COMPANDER,
    LINEAR_REGULATOR,
    CHARGE_PUMP,
    TPDT,
    DUAL_POTENTIOMETER,
    OTA,
    COMPARATOR,
    DUAL_RAIL_CHARGE_PUMP,
    OTA_BUFFER,
};

/// Last enumerator of ComponentType, which the table of traits in component.cpp is checked against: a new type goes
/// before it, or this moves to the new type.
constexpr ComponentType LAST_COMPONENT_TYPE = ComponentType::OTA_BUFFER;

/**
 * @enum    ComponentFamily
 * @brief   Groups the kinds of component that the compiler and the netlist writer handle the same way.
 */
enum class ComponentFamily {
    MARKER, ///< Ground, net labels, initial voltages, nodesets and pins: they mark a node and add no device.
    /// Resistors, capacitors, inductors, potentiometers and switches: two or three terminals and a plain value.
    PASSIVE,
    /// Supply rails, voltage and current sources, clocks and logic inputs: they drive their node from a setting.
    SOURCE,
    /// VCVS, VCCS, CCCS and CCVS: a source that follows a voltage or a current elsewhere in the circuit.
    CONTROLLED_SOURCE,
    BEHAVIORAL_SOURCE, ///< Behavioral voltage and current sources: a source that follows an expression.
    SEMICONDUCTOR,     ///< Diodes, transistors and the like: parts that run on a device model.
    SWITCHING,         ///< Voltage-controlled switches, relays and fuses: parts that open and close by themselves.
    TRANSFORMER,       ///< The transformer, which couples two windings.
    TRANSMISSION_LINE, ///< The two-port TEM transmission line.
    NETWORK_DATA,      ///< Touchstone blocks: linear one-ports and two-ports given by measured S-parameters.
    TRANSFER_FUNCTION, ///< Continuous-time Laplace H(s) and discrete-time Z-domain H(z) transfer-function blocks.
    RF_BLOCK,          ///< Behavioral RF IC blocks: gain, noise figure, P1dB, IIP3 and port impedances.
    AMPLIFIER,         ///< The op-amp.
    BLOCK,             ///< Subcircuit instances: a block with a circuit of its own inside.
    LOGIC_GATE,        ///< Logic gates and the buffer.
    FLIP_FLOP,         ///< D, JK, T and SR flip-flops.
    LOGIC_DISPLAY,     ///< Logic outputs and 7-segment displays, which only show the logic levels of their nodes.
};

/**
 * @enum    ComponentFidelity
 * @brief   Simulation detail level of a component that supports idealized vs real device behavior.
 */
enum class ComponentFidelity {
    IDEAL,
    REAL,
};

/// Largest tolerance a part may have, in percent: far beyond any real part, and well short of the 100 % that could take
/// a value to zero.
constexpr double MAX_TOLERANCE_PERCENT = 50.0;

/**
 * @class   Component
 * @brief   A circuit component in the simulation model.
 * @details Polymorphic base: store derived components through pointers to avoid slicing. Names follow SPICE,
 *          where the first letter tells the element kind (R1, C1, L1, V1, I1, D1, Q1, M1, E1, G1, F1, H1); op-amps
 *          are named U1, U2... and subcircuit instances X1, X2... Ground has no name and no value, diodes and
 *          transistors have a model instead of a value, subcircuit instances have a definition and parameters instead,
 *          and controlled sources have a gain as their value. A potentiometer is RV1, RV2..., its value the
 *          resistance between its ends; a switch is SW1 and a push button PB1, with no value;
 *          a voltage-controlled switch is S1, a relay K1 and a fuse FU1, with no value either;
 *          a transformer is T1, its value the inductance of its primary;
 *          a Touchstone block is SNP1, with no value, since its S-parameters come from a file;
 *          logic gates and flip-flops are U1, U2... like op-amps, with no value;
 *          a clock and a logic input are voltage sources named V1, V2... to ground, with no value either;
 *          an initial voltage has no name, its value is the voltage its node starts a transient at.
 */
class Component {
public:
    Component(ComponentType type, double value);
    virtual ~Component() = default;

    // Copying
    /**
     * @brief   Copies the component with its name, value and settings.
     * @return  An independent component of the same kind, which shares nothing with this one, so a simulation copy
     *          can run on another thread while the editor changes the original.
     */
    virtual std::unique_ptr<Component> Clone() const = 0;

    // Kind of component
    ComponentType GetType() const;
    const char *GetTypeName() const;
    const char *GetNamePrefix() const;
    const char *GetUnit() const;
    bool HasValue() const;
    bool IsValidValue(double value) const;
    bool CanFollowParameter() const;

    // Instance data
    const std::string &GetName() const;
    void SetName(std::string name);
    double GetValue() const;
    void SetValue(double value);
    const std::optional<std::string> &GetValueExpression() const;
    void SetValueExpression(std::string expression);
    void ClearValueExpression();

    // Library model, for diodes and transistors
    bool TakesLibraryModel() const;
    bool HasLibraryModel() const;
    const std::string &GetLibraryModel() const;
    void SetLibraryModel(std::string name);
    void ClearLibraryModel();

    // Initial condition
    bool SupportsInitialCondition() const;
    bool HasInitialCondition() const;
    std::optional<double> GetInitialCondition() const;
    void SetInitialCondition(double value);
    void ClearInitialCondition();

    // Tolerance
    bool SupportsTolerance() const;
    bool HasTolerance() const;
    std::optional<double> GetTolerance() const;
    void SetTolerance(double percent);
    void ClearTolerance();

    // Match group
    const std::string &GetMatchGroup() const;
    void SetMatchGroup(const std::string &group);

    // Fidelity
    bool SupportsFidelity() const;
    virtual ComponentFidelity GetFidelity() const;
    virtual void SetFidelity(ComponentFidelity fidelity);

protected:
    ComponentType m_Type{};
    std::string m_Name;
    double m_Value = 0.0;
    /// A parameter reference such as {RESISTANCE}; only meaningful inside a subcircuit definition.
    std::optional<std::string> m_ValueExpression;
    /// Name of the library model a diode or a transistor uses instead of a ready or custom one; empty for none.
    std::string m_LibraryModel;
    /// Voltage a capacitor starts charged to or current an inductor starts carrying; only these kinds carry one.
    std::optional<double> m_InitialCondition;
    /// Percent the value may be off, for a Monte Carlo run; empty when the part keeps its value in every run.
    std::optional<double> m_Tolerance;
    /// Parts sharing a non-empty group take the same Monte Carlo draw, each within its own tolerance; empty draws
    /// alone.
    std::string m_MatchGroup;
    /// Simulation detail level for parts that support idealized vs real models; ignored by all other parts.
    ComponentFidelity m_Fidelity = ComponentFidelity::REAL;
};

// Type names
ComponentFamily GetFamily(ComponentType type);
bool IsSubcircuitPin(ComponentType type);
bool IsLogicDisplay(ComponentType type);
const char *GetTypeName(ComponentType type);
std::optional<ComponentType> ParseComponentType(std::string_view text);

// Instance names
bool IsValidName(std::string_view name, std::string_view prefix);
std::string NextComponentName(std::string_view prefix, const std::vector<std::string> &existing_names);

// Fidelity
const char *GetFidelityName(ComponentFidelity fidelity);
[[nodiscard]] std::optional<ComponentFidelity> ParseComponentFidelity(std::string_view text);

} // namespace Core

#endif // IMCSIM_COMPONENT_H
