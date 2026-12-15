/**
 * @file    mosfet_device.h
 * @brief   Level-1 MOSFET of Nodalys, the SPICE Shichman-Hodges model.
 */

#ifndef NODALYS_MOSFET_DEVICE_H
#define NODALYS_MOSFET_DEVICE_H

#include "devices/device.h"
#include "devices/semiconductors/diode_device.h"
#include "nodalys/types.h"

namespace Nodalys {

/**
 * @class   MosfetDevice
 * @brief   An N-channel or P-channel MOSFET using the SPICE level-1 (Shichman-Hodges) model with symmetric
 *          source/drain reversal for \f$V_{DS} < 0\f$, body-drain diode, and gate-overlap capacitances.
 * @details
 * Terminal indices: `0 = Drain`, `1 = Gate`, `2 = Source`. The body diode is a DiodeDevice the MOSFET owns, with
 * its series resistance, junction charge and temperature law, so its currents add to those of the drain and source.
 */
class MosfetDevice : public Device, public NonlinearDevice, public TransientDevice {
public:
    /// The two terminals of the body-drain diode, in the direction it conducts.
    struct BodyDiodeNodes {
        int Anode;
        int Cathode;
    };

    MosfetDevice(int drain,
                 int gate,
                 int source,
                 int internal_drain,
                 int internal_source,
                 int internal_body,
                 MosfetParameters parameters,
                 bool pmos);

    [[nodiscard]] static BodyDiodeNodes FindBodyDiodeNodes(int intrinsic_drain, int source, bool pmos);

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

    [[nodiscard]] std::unique_ptr<Device> Clone() const override;

private:
    struct Channel {
        double Current; ///< Magnitude of channel current (\f$\ge 0\f$) in the effective drain-to-source frame.
        double Gm;      ///< Transconductance \f$\partial I / \partial v_{gs,\text{eff}} \ge 0\f$.
        double Gds;     ///< Output conductance \f$\partial I / \partial v_{ds,\text{eff}} \ge 0\f$.
    };

    /// The channel in the frame where the drain sits at the higher potential, after the source and drain swap.
    struct ChannelState {
        int Drain;          ///< Node acting as the drain; the intrinsic source when the channel is reversed.
        int Source;         ///< Node acting as the source; the intrinsic drain when the channel is reversed.
        bool IsReversed;    ///< Whether the source and drain swapped roles because \f$v_{ds}\f$ has the wrong sign.
        double Polarity;    ///< \f$+1\f$ for NMOS and \f$-1\f$ for PMOS.
        Channel Conduction; ///< Current and conductances in the effective frame.
    };

    int m_Drain;
    int m_Gate;
    int m_Source;
    int m_D;                       ///< Intrinsic drain node (`internal_drain` if \f$R_D > 0\f$, else `m_Drain`).
    int m_S;                       ///< Intrinsic source node (`internal_source` if \f$R_S > 0\f$, else `m_Source`).
    DiodeDevice m_BodyDiode;       ///< From the source to the intrinsic drain of an NMOS, the other way for a PMOS.
    MosfetParameters m_Given;      ///< The parameters as the model gives them, at the nominal temperature.
    MosfetParameters m_Parameters; ///< The parameters at the temperature of the run, which every evaluation reads.
    ThermalConditions m_Thermal;
    bool m_Pmos;
    double m_Beta; ///< \f$\text{KP} \cdot (W / L)\f$.
    /// Gate-source (\f$C_{GSO} \cdot W\f$) and gate-drain (\f$C_{GDO} \cdot W\f$) linear overlap capacitances.
    double m_Cgs;
    double m_Cgd;
    ChargeHistory m_HistoryGs, m_SavedHistoryGs;
    ChargeHistory m_HistoryGd, m_SavedHistoryGd;
    double m_Gcgs = 0.0, m_Ieqgs = 0.0, m_Gcgd = 0.0, m_Ieqgd = 0.0;

    bool HasOverlapCapacitance() const;
    void ApplyTemperature(const ThermalConditions &thermal);
    void StampOverlapCapacitances(MnaSystem &sys, const std::vector<double> &x, const TimeContext &time);
    Channel Evaluate(double vgs_eff, double vds_eff) const;
    ChannelState EvaluateChannel(const std::vector<double> &x) const;
    int GetBodyDiodeDrainTerminal() const;
};

} // namespace Nodalys

#endif // NODALYS_MOSFET_DEVICE_H
