/**
 * @file    passive_devices.h
 * @brief   Linear passive MNA devices: resistors, capacitors, and inductors.
 */

#ifndef NODALYS_PASSIVE_DEVICES_H
#define NODALYS_PASSIVE_DEVICES_H

#include "devices/device.h"
#include "devices/sensitivity.h"
#include <map>

namespace Nodalys {

/**
 * @class   CapacitorDevice
 * @brief   A capacitor between two nodes with a companion model of the chosen integration method in a transient.
 * @details With the trapezoidal rule, as in Vlach & Singhal, chapter on numerical integration of differential
 *          equations: i(t+h) = (2C/h)(v(t+h) − v(t)) − i(t); see `integration.h` for the other formulas. At the
 *          operating point the capacitor is an open circuit. With an initial condition and uic, the first point starts
 *          from it.
 */
class CapacitorDevice : public Device, public SensitiveDevice, public TransientDevice, public LiveEditableDevice {
public:
    CapacitorDevice(int node_a, int node_b, double capacitance, double initial_voltage, bool has_initial);

    /**
     * @brief   Returns the first terminal MNA node index.
     * @return  Node unknown index, or `-1` for ground.
     */
    int GetNodeA() const { return m_NodeA; }

    /**
     * @brief   Returns the second terminal MNA node index.
     * @return  Node unknown index, or `-1` for ground.
     */
    int GetNodeB() const { return m_NodeB; }

    /**
     * @brief   Returns the capacitance in Farads.
     * @return  Capacitance in Farads.
     */
    double GetCapacitance() const { return m_Capacitance; }

    void SetCapacitance(double capacitance);

    void TakeInitialVoltageFrom(const std::map<int, double> &node_voltages);

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    void StampAc(MnaSystem &reactive, const std::vector<double> &x_dc) const override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;
    void ResetTransientState() override;
    void AcceptStep(const std::vector<double> &x) override;
    void RejectStep() override;

    [[nodiscard]] DeviceRoles GetRoles() override {
        return {.Sensitive = this, .Transient = this, .LiveEditable = this, .Capacitor = this};
    }

    [[nodiscard]] std::optional<double> GetLiveValue(LiveQuantity quantity) const override;
    bool ApplyLiveChange(LiveQuantity quantity, double value) override;
    [[nodiscard]] std::optional<SensitivityDescriptor> DescribeSensitivity() const override;
    [[nodiscard]] double DcSensitivityDerivative(const DcAdjointView &point) const override;
    [[nodiscard]] std::complex<double> AcSensitivityDerivative(const AcAdjointView &point) const override;
    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    int m_NodeA;
    int m_NodeB;
    double m_Capacitance;
    ChargeHistory m_History; ///< Charge C v and its current at the last accepted points.
    ChargeHistory m_SavedHistory;
    double m_InitialVoltage;
    bool m_HasInitial;
    /// Companion model of the last stamp: conductance and current source, for the results.
    double m_LastConductance = 0.0;
    double m_EquivalentCurrent = 0.0;
};

/**
 * @class   InductorDevice
 * @brief   An inductor as a branch between two nodes with a companion model of the chosen integration method.
 * @details The branch unknown carries the inductor current, so at the operating point the inductor is an exact
 *          short (v = 0). In a transient with the trapezoidal rule, v(t+h) = (2L/h)(i(t+h) − i(t)) − v(t) stamps a
 *          resistance 2L/h on the branch row.
 */
class InductorDevice : public Device,
                       public SensitiveDevice,
                       public TransientDevice,
                       public BranchDevice,
                       public LiveEditableDevice {
public:
    InductorDevice(int node_a, int node_b, int branch, double inductance, double initial_current, bool has_initial);

    /**
     * @brief   Returns the first terminal MNA node index.
     * @return  Node unknown index, or `-1` for ground.
     */
    int GetNodeA() const { return m_NodeA; }

    /**
     * @brief   Returns the second terminal MNA node index.
     * @return  Node unknown index, or `-1` for ground.
     */
    int GetNodeB() const { return m_NodeB; }

    /**
     * @brief   Returns the inductor branch-current unknown index.
     * @return  Branch unknown index.
     */
    [[nodiscard]] int GetBranch() const override { return m_Branch; }

    /**
     * @brief   Returns the inductance in Henries.
     * @return  Inductance in Henries.
     */
    double GetInductance() const { return m_Inductance; }

    void SetInductance(double inductance);

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    void StampAc(MnaSystem &reactive, const std::vector<double> &x_dc) const override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;
    void ResetTransientState() override;
    void AcceptStep(const std::vector<double> &x) override;
    void RejectStep() override;

    [[nodiscard]] DeviceRoles GetRoles() override {
        return {.Sensitive = this, .Transient = this, .LiveEditable = this, .Branch = this};
    }

    [[nodiscard]] std::optional<double> GetLiveValue(LiveQuantity quantity) const override;
    bool ApplyLiveChange(LiveQuantity quantity, double value) override;
    [[nodiscard]] std::optional<SensitivityDescriptor> DescribeSensitivity() const override;
    [[nodiscard]] double DcSensitivityDerivative(const DcAdjointView &point) const override;
    [[nodiscard]] std::complex<double> AcSensitivityDerivative(const AcAdjointView &point) const override;
    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    int m_NodeA;
    int m_NodeB;
    int m_Branch;
    double m_Inductance;
    ChargeHistory m_History; ///< Flux L i and its derivative, the voltage, at the last accepted points.
    ChargeHistory m_SavedHistory;
    double m_InitialCurrent;
    bool m_HasInitial;
};

/**
 * @class   ResistorDevice
 * @brief   A resistor between two nodes; also the model of a closed or open contact.
 */
class ResistorDevice : public Device, public SensitiveDevice, public LiveEditableDevice {
public:
    ResistorDevice(int node_a, int node_b, double resistance, bool noisy = true);

    double GetResistance() const;
    void SetResistance(double resistance);

    /**
     * @brief   Returns the first terminal MNA node index.
     * @return  Node unknown index, or `-1` for ground.
     */
    int GetNodeA() const { return m_NodeA; }

    /**
     * @brief   Returns the second terminal MNA node index.
     * @return  Node unknown index, or `-1` for ground.
     */
    int GetNodeB() const { return m_NodeB; }

    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;
    double OutputNoiseVariance(const std::vector<double> &x_dc,
                               const std::vector<std::complex<double>> &adjoint,
                               double frequency_hz) const override;
    void SetTemperature(const ThermalConditions &thermal) override;

    [[nodiscard]] DeviceRoles GetRoles() override { return {.Sensitive = this, .LiveEditable = this}; }

    [[nodiscard]] std::optional<double> GetLiveValue(LiveQuantity quantity) const override;
    bool ApplyLiveChange(LiveQuantity quantity, double value) override;
    [[nodiscard]] std::optional<SensitivityDescriptor> DescribeSensitivity() const override;
    [[nodiscard]] double DcSensitivityDerivative(const DcAdjointView &point) const override;
    [[nodiscard]] std::complex<double> AcSensitivityDerivative(const AcAdjointView &point) const override;
    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    int m_NodeA;
    int m_NodeB;
    double m_Resistance;
    double m_Conductance;
    bool m_Noisy;
    /// \f$4kT\f$ of the thermal noise; a resistor keeps its value at any temperature, as no temperature coefficient is
    /// set.
    double m_FourKt = FOUR_KT_NOMINAL;
};

} // namespace Nodalys

#endif // NODALYS_PASSIVE_DEVICES_H
