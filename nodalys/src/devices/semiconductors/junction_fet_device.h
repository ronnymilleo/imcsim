/**
 * @file    junction_fet_device.h
 * @brief   Shared junction- and Schottky-gate FET device base (series resistances, gate diodes, depletion
 *          capacitances, and noise).
 */

#ifndef NODALYS_JUNCTION_FET_DEVICE_H
#define NODALYS_JUNCTION_FET_DEVICE_H

#include "devices/device.h"
#include "devices/semiconductors/fet_gate_helpers.h"

namespace Nodalys {

/**
 * @struct  JunctionFetGateParameters
 * @brief   Extrinsic terminal resistances, gate-junction diode, depletion capacitance, and flicker-noise parameters
 *          shared by junction-gate and Schottky-gate FET models.
 */
struct JunctionFetGateParameters {
    double DrainResistance = 0.0;
    double SourceResistance = 0.0;
    double GateSaturationCurrent = 1e-14;
    double GateJunctionPotential = 1.0;
    double GateSourceCapacitance = 0.0;
    double GateDrainCapacitance = 0.0;
    double DepletionCapCoeff = 0.5;
    double FlickerNoiseCoeff = 0.0;
    double FlickerNoiseExponent = 1.0;
};

/**
 * @class   JunctionFetDevice
 * @brief   Base device for symmetric three-terminal junction-gate and Schottky-gate FETs (`JfetDevice`,
 *          `MesfetDevice`).
 * @details Terminal indices: `0 = Drain`, `1 = Gate`, `2 = Source`. Subclasses supply only their channel conduction law
 *          (`EvaluateChannel`) and any channel-specific temperature scaling.
 */
class JunctionFetDevice : public Device, public NonlinearDevice, public TransientDevice {
public:
    void Stamp(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time) override;
    void StampAc(MnaSystem &reactive, const std::vector<double> &x_dc) const override;
    void StampCharge(MnaSystem &sys, const std::vector<double> &x) const override;
    bool Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const override;
    double TerminalCurrent(int terminal, const std::vector<double> &x) const override;
    double TerminalCharge(int terminal, const std::vector<double> &x) const override;
    std::complex<double> AcTerminalCurrent(int terminal,
                                           const std::vector<double> &x_dc,
                                           const std::vector<std::complex<double>> &x_ac,
                                           double omega) const override;
    double OutputNoiseVariance(const std::vector<double> &x_dc,
                               const std::vector<std::complex<double>> &adjoint,
                               double frequency_hz) const override;
    void ResetTransientState() override;
    void AcceptStep(const std::vector<double> &x) override;
    void RejectStep() override;
    void SetTemperature(const ThermalConditions &thermal) override;

    [[nodiscard]] DeviceRoles GetRoles() override { return {.Nonlinear = this, .Transient = this}; }

protected:
    JunctionFetDevice(int drain,
                      int gate,
                      int source,
                      int internal_drain,
                      int internal_source,
                      const JunctionFetGateParameters &gate_parameters,
                      bool is_p_channel);

    void SeedSaturationDrain(std::vector<double> &x, double threshold_voltage) const;

    /**
     * @brief   Evaluates drain-to-source channel current and small-signal derivatives in the forward effective frame
     *          (\f$v_{ds,\text{eff}} \ge 0\f$).
     * @param[in] vgs_eff  Effective gate-to-source voltage in Volts.
     * @param[in] vds_eff  Effective drain-to-source voltage (\f$\ge 0\f$) in Volts.
     * @return  Channel current and linearized conductances `Gm` and `Gds`.
     */
    [[nodiscard]] virtual FetChannel EvaluateChannel(double vgs_eff, double vds_eff) const = 0;

private:
    int m_Drain;
    int m_Gate;
    int m_Source;
    int m_D;
    int m_S;
    JunctionFetGateParameters m_GivenGate;
    JunctionFetGateParameters m_GateParameters;
    ThermalConditions m_Thermal;
    bool m_IsPChannel;
    double m_Vt = THERMAL_VOLTAGE;
    double m_Critical = 0.0;
    ChargeHistory m_HistoryGs, m_SavedHistoryGs;
    ChargeHistory m_HistoryGd, m_SavedHistoryGd;
    double m_Gcgs = 0.0, m_Ieqgs = 0.0, m_Gcgd = 0.0, m_Ieqgd = 0.0;

    [[nodiscard]] bool HasCapacitance() const;
    void ApplyGateTemperature(const ThermalConditions &thermal);
    [[nodiscard]] DepletionCharge EvaluateGateDepletion(double v_gate_other, double cj0) const;
    void StampDepletionCaps(MnaSystem &sys, double vgs, double vgd, const TimeContext &time);
};

/**
 * @brief   Copies the common gate-junction, series-resistance, and flicker-noise fields from a JFET or MESFET parameter
 *          struct.
 * @param[in] parameters  Model parameter struct (`JfetParameters` or `MesfetParameters`).
 * @return  Populated `JunctionFetGateParameters`.
 */
template <typename Parameters>
[[nodiscard]] JunctionFetGateParameters ExtractJunctionFetGateParameters(const Parameters &parameters) {
    return {.DrainResistance = parameters.DrainResistance,
            .SourceResistance = parameters.SourceResistance,
            .GateSaturationCurrent = parameters.GateSaturationCurrent,
            .GateJunctionPotential = parameters.GateJunctionPotential,
            .GateSourceCapacitance = parameters.GateSourceCapacitance,
            .GateDrainCapacitance = parameters.GateDrainCapacitance,
            .DepletionCapCoeff = parameters.DepletionCapCoeff,
            .FlickerNoiseCoeff = parameters.FlickerNoiseCoeff,
            .FlickerNoiseExponent = parameters.FlickerNoiseExponent};
}

} // namespace Nodalys

#endif // NODALYS_JUNCTION_FET_DEVICE_H
