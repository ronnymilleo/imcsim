/**
 * @file    pentode_device.cpp
 * @brief   Four-terminal Norman Koren vacuum tube pentode and beam-tetrode device for Nodalys.
 */

#include "devices/vacuum_tubes/pentode_device.h"

#include "devices/stamp_helpers.h"
#include "devices/vacuum_tubes/koren_math.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace Nodalys {

namespace {

/// Maximum Newton step allowed on the control-grid-to-cathode voltage, in Volts.
constexpr double MAX_VG1K_STEP_VOLTS = 20.0;
/// Maximum Newton step allowed on the screen-grid-to-cathode voltage, in Volts.
constexpr double MAX_VG2K_STEP_VOLTS = 100.0;
/// Maximum Newton step allowed on the plate-to-cathode voltage, in Volts.
constexpr double MAX_VPK_STEP_VOLTS = 100.0;
/// Van der Ziel equivalent plate noise factor relative to \f$4 k_B T g_m\f$ for a space-charge-limited tube.
constexpr double PLATE_NOISE_FACTOR = 2.5;
/// Upper bound on \f$E_1\f$ before `std::pow` to prevent overflow during extreme Newton iterates.
constexpr double MAX_E1_VOLTS = 1e12;

/**
 * @struct  PlateAndScreen
 * @brief   Evaluated Koren plate and screen currents with all analytic partial derivatives.
 */
struct PlateAndScreen {
    double PlateCurrent = 0.0;
    double PlateConductance = 0.0;
    double Transconductance = 0.0;
    double PlateScreenTransconductance = 0.0;
    double ScreenCurrent = 0.0;
    double ScreenConductance = 0.0;
    double ScreenGridTransconductance = 0.0;
};

PlateAndScreen MakeLeakage(const double vpk, const double vg2k) {
    return {
        .PlateCurrent = TUBE_GMIN * vpk,
        .PlateConductance = TUBE_GMIN,
        .Transconductance = 0.0,
        .PlateScreenTransconductance = 0.0,
        .ScreenCurrent = TUBE_GMIN * vg2k,
        .ScreenConductance = TUBE_GMIN,
        .ScreenGridTransconductance = 0.0,
    };
}

bool HasValidKorenParameters(const PentodeParameters &params) {
    return params.Mu > 0.0 && params.Kp > 0.0 && params.Kg1 > 0.0 && params.Kg2 > 0.0 && params.Exponent > 1.0;
}

void EvaluatePlateFromE1(const PentodeParameters &params,
                         const double vpk,
                         const double e1_pow,
                         const double d_e1_pow,
                         const double d_e1_d_vg1k,
                         const double d_e1_d_vg2k,
                         PlateAndScreen &result) {
    if (vpk <= 0.0) {
        return;
    }
    const double kvb = std::max(params.Kvb, 0.0);
    const double knee = kvb > 0.0 ? std::atan(vpk / kvb) : (std::numbers::pi * 0.5);
    const double d_knee_d_vpk = kvb > 0.0 ? kvb / (kvb * kvb + vpk * vpk) : 0.0;

    const double plate_base = (2.0 / params.Kg1) * e1_pow;
    const double d_ip_base_d_e1 = (2.0 / params.Kg1) * d_e1_pow;
    const double plate_core = plate_base * knee;
    const double gp = std::max(TUBE_GMIN, plate_base * d_knee_d_vpk + TUBE_GMIN);
    const double gm = std::max(0.0, d_ip_base_d_e1 * knee * d_e1_d_vg1k);
    const double gg2 = std::max(0.0, d_ip_base_d_e1 * knee * d_e1_d_vg2k);
    if (!std::isfinite(plate_core) || !std::isfinite(gp) || !std::isfinite(gm) || !std::isfinite(gg2)) {
        return;
    }

    result.PlateCurrent = plate_core + TUBE_GMIN * vpk;
    result.PlateConductance = gp;
    result.Transconductance = gm;
    result.PlateScreenTransconductance = gg2;
}

PlateAndScreen
EvaluatePlateAndScreen(const PentodeParameters &params, const double vpk, const double vg1k, const double vg2k) {
    const PlateAndScreen leakage = MakeLeakage(vpk, vg2k);
    if (vg2k <= 0.0 || !HasValidKorenParameters(params)) {
        return leakage;
    }

    const double u = params.Kp * (1.0 / params.Mu + vg1k / vg2k);
    const double sp = KorenSoftplus(u);
    const double sig = KorenSigmoid(u);
    const double e1 = std::min((vg2k / params.Kp) * sp, MAX_E1_VOLTS);
    if (e1 <= 0.0 || !std::isfinite(e1)) {
        return leakage;
    }

    const double e1_pow = std::pow(e1, params.Exponent);
    const double d_e1_pow = params.Exponent * std::pow(e1, params.Exponent - 1.0);
    if (!std::isfinite(e1_pow) || !std::isfinite(d_e1_pow)) {
        return leakage;
    }

    // Algebraic rewrite of sp/Kp - (vg1k/vg2k)*sig that avoids catastrophic cancellation at large positive u
    const double d_e1_d_vg2k = (1.0 / params.Mu) * sig + (sp - u * sig) / params.Kp;
    const double screen_core = (2.0 / params.Kg2) * e1_pow;
    const double d_ig2_d_e1 = (2.0 / params.Kg2) * d_e1_pow;
    const double g2_g1 = std::max(0.0, d_ig2_d_e1 * sig);
    const double g2_g2 = std::max(TUBE_GMIN, d_ig2_d_e1 * d_e1_d_vg2k + TUBE_GMIN);
    if (!std::isfinite(screen_core) || !std::isfinite(g2_g1) || !std::isfinite(g2_g2)) {
        return leakage;
    }

    PlateAndScreen result = leakage;
    result.ScreenCurrent = screen_core + TUBE_GMIN * vg2k;
    result.ScreenConductance = g2_g2;
    result.ScreenGridTransconductance = g2_g1;
    EvaluatePlateFromE1(params, vpk, e1_pow, d_e1_pow, sig, d_e1_d_vg2k, result);
    return result;
}

void StampTransconductance(MnaSystem &sys,
                           const int out_pos,
                           const int out_neg,
                           const int ctrl_pos,
                           const int ctrl_neg,
                           const double gm) {
    sys.AddA(out_pos, ctrl_pos, gm);
    sys.AddA(out_pos, ctrl_neg, -gm);
    sys.AddA(out_neg, ctrl_pos, -gm);
    sys.AddA(out_neg, ctrl_neg, gm);
}

bool ClampVoltageStep(std::vector<double> &x_new,
                      const std::vector<double> &x_old,
                      const int positive,
                      const int negative,
                      const double max_step) {
    const double delta = BranchVoltage(x_new, positive, negative) - BranchVoltage(x_old, positive, negative);
    if (std::abs(delta) <= max_step) {
        return false;
    }
    const double clamped = std::clamp(delta, -max_step, max_step);
    const double adjustment = clamped - delta;
    if (positive >= 0) {
        x_new[static_cast<std::size_t>(positive)] += adjustment;
    } else if (negative >= 0) {
        x_new[static_cast<std::size_t>(negative)] -= adjustment;
    }
    return true;
}

} // namespace

/**
 * @brief   Constructs a Norman Koren pentode between its plate, control grid, screen grid and cathode nodes.
 * @param[in] plate         Plate MNA unknown index, or negative for ground.
 * @param[in] control_grid  Control grid MNA unknown index, or negative for ground.
 * @param[in] screen_grid   Screen grid MNA unknown index, or negative for ground.
 * @param[in] cathode       Cathode MNA unknown index, or negative for ground.
 * @param[in] parameters    Koren pentode model parameters.
 */
PentodeDevice::PentodeDevice(const int plate,
                             const int control_grid,
                             const int screen_grid,
                             const int cathode,
                             PentodeParameters parameters)
    : m_Plate(plate), m_ControlGrid(control_grid), m_ScreenGrid(screen_grid), m_Cathode(cathode),
      m_Parameters(std::move(parameters)) {
}

/**
 * @brief   Stamps the linearized Koren plate, screen and control-grid currents into the MNA system.
 * @param[in,out] sys   MNA system receiving conductance and equivalent current stamps.
 * @param[in]     x     Current Newton iterate vector.
 * @param[in]     time  Analysis time context (unused by the static core).
 */
void PentodeDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, [[maybe_unused]] const TimeContext &time) {
    const double vpk = BranchVoltage(x, m_Plate, m_Cathode);
    const double vg1k = BranchVoltage(x, m_ControlGrid, m_Cathode);
    const double vg2k = BranchVoltage(x, m_ScreenGrid, m_Cathode);
    const OperatingPoint op = Evaluate(vpk, vg1k, vg2k);

    const double ip_eq = op.PlateCurrent - op.PlateConductance * vpk - op.Transconductance * vg1k
                       - op.PlateScreenTransconductance * vg2k;
    StampConductance(sys, m_Plate, m_Cathode, op.PlateConductance);
    StampTransconductance(sys, m_Plate, m_Cathode, m_ControlGrid, m_Cathode, op.Transconductance);
    StampTransconductance(sys, m_Plate, m_Cathode, m_ScreenGrid, m_Cathode, op.PlateScreenTransconductance);
    StampCurrentSource(sys, m_Plate, m_Cathode, ip_eq);

    const double ig2_eq = op.ScreenCurrent - op.ScreenConductance * vg2k - op.ScreenGridTransconductance * vg1k;
    StampConductance(sys, m_ScreenGrid, m_Cathode, op.ScreenConductance);
    StampTransconductance(sys, m_ScreenGrid, m_Cathode, m_ControlGrid, m_Cathode, op.ScreenGridTransconductance);
    StampCurrentSource(sys, m_ScreenGrid, m_Cathode, ig2_eq);

    const double ig1_eq = op.ControlGridCurrent - op.ControlGridConductance * vg1k;
    StampConductance(sys, m_ControlGrid, m_Cathode, op.ControlGridConductance);
    StampCurrentSource(sys, m_ControlGrid, m_Cathode, ig1_eq);
}

/**
 * @brief   Computes the DC or transient current entering one terminal of the pentode core.
 * @param[in] terminal  Terminal index (`0 = Plate`, `1 = Control Grid`, `2 = Screen Grid`, `3 = Cathode`).
 * @param[in] x         MNA solution vector.
 * @return  Current entering the terminal, in Amperes.
 */
double PentodeDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    const OperatingPoint op = Evaluate(BranchVoltage(x, m_Plate, m_Cathode),
                                       BranchVoltage(x, m_ControlGrid, m_Cathode),
                                       BranchVoltage(x, m_ScreenGrid, m_Cathode));
    switch (terminal) {
    case 0:
        return op.PlateCurrent;
    case 1:
        return op.ControlGridCurrent;
    case 2:
        return op.ScreenCurrent;
    case 3:
    default:
        return -op.PlateCurrent - op.ControlGridCurrent - op.ScreenCurrent;
    }
}

/**
 * @brief   Computes the small-signal complex current entering one terminal of the pentode core.
 * @param[in] terminal  Terminal index (`0 = Plate`, `1 = Control Grid`, `2 = Screen Grid`, `3 = Cathode`).
 * @param[in] x_dc      Converged DC operating-point solution vector.
 * @param[in] x_ac      Small-signal complex AC solution phasor vector.
 * @param[in] omega     Angular frequency in rad/s (unused; capacitances are external).
 * @return  Complex small-signal current phasor entering the terminal, in Amperes.
 */
std::complex<double> PentodeDevice::AcTerminalCurrent(const int terminal,
                                                      const std::vector<double> &x_dc,
                                                      const std::vector<std::complex<double>> &x_ac,
                                                      [[maybe_unused]] const double omega) const {
    const OperatingPoint op = Evaluate(BranchVoltage(x_dc, m_Plate, m_Cathode),
                                       BranchVoltage(x_dc, m_ControlGrid, m_Cathode),
                                       BranchVoltage(x_dc, m_ScreenGrid, m_Cathode));
    const std::complex<double> vpk = AcBranchVoltage(x_ac, m_Plate, m_Cathode);
    const std::complex<double> vg1k = AcBranchVoltage(x_ac, m_ControlGrid, m_Cathode);
    const std::complex<double> vg2k = AcBranchVoltage(x_ac, m_ScreenGrid, m_Cathode);
    const std::complex<double> ip =
        op.PlateConductance * vpk + op.Transconductance * vg1k + op.PlateScreenTransconductance * vg2k;
    const std::complex<double> ig2 = op.ScreenConductance * vg2k + op.ScreenGridTransconductance * vg1k;
    const std::complex<double> ig1 = op.ControlGridConductance * vg1k;
    switch (terminal) {
    case 0:
        return ip;
    case 1:
        return ig1;
    case 2:
        return ig2;
    case 3:
    default:
        return -ip - ig1 - ig2;
    }
}

/**
 * @brief   Computes the output noise variance density contributed by plate, screen and control-grid noise.
 * @param[in] x_dc          Converged DC operating-point vector.
 * @param[in] adjoint       Adjoint transfer vector solving \f$Y(j\omega)^T \lambda = e_{\text{out}}\f$.
 * @param[in] frequency_hz  Evaluation frequency in Hertz (unused; white noise only).
 * @return  Output voltage noise power spectral density, in \f$\text{V}^2/\text{Hz}\f$.
 */
double PentodeDevice::OutputNoiseVariance(const std::vector<double> &x_dc,
                                          const std::vector<std::complex<double>> &adjoint,
                                          [[maybe_unused]] const double frequency_hz) const {
    const OperatingPoint op = Evaluate(BranchVoltage(x_dc, m_Plate, m_Cathode),
                                       BranchVoltage(x_dc, m_ControlGrid, m_Cathode),
                                       BranchVoltage(x_dc, m_ScreenGrid, m_Cathode));
    const double four_kt = GetFourKt(m_Thermal);
    const std::complex<double> plate_tf = AcBranchVoltage(adjoint, m_Plate, m_Cathode);
    const std::complex<double> screen_tf = AcBranchVoltage(adjoint, m_ScreenGrid, m_Cathode);
    const std::complex<double> grid_tf = AcBranchVoltage(adjoint, m_ControlGrid, m_Cathode);
    const double plate_noise = four_kt * PLATE_NOISE_FACTOR * op.Transconductance * std::norm(plate_tf);
    const double screen_noise = four_kt * op.ScreenConductance * std::norm(screen_tf);
    const double grid_noise = four_kt * op.ControlGridConductance * std::norm(grid_tf);
    return plate_noise + screen_noise + grid_noise;
}

/**
 * @brief   Updates the thermal conditions used for plate, screen and grid noise calculations.
 * @param[in] thermal  Simulation and nominal temperatures in kelvin.
 */
void PentodeDevice::SetTemperature(const ThermalConditions &thermal) {
    m_Thermal = thermal;
}

/**
 * @brief   Clamps large per-iteration Newton jumps on \f$V_{g1k}\f$, \f$V_{g2k}\f$ and \f$V_{pk}\f$.
 * @param[in,out] x_new  Candidate solution of the current Newton iteration.
 * @param[in]     x_old  Solution of the previous Newton iteration.
 * @return  True when any voltage component was clamped.
 */
bool PentodeDevice::Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const {
    const bool limited_grid = ClampVoltageStep(x_new, x_old, m_ControlGrid, m_Cathode, MAX_VG1K_STEP_VOLTS);
    const bool limited_screen = ClampVoltageStep(x_new, x_old, m_ScreenGrid, m_Cathode, MAX_VG2K_STEP_VOLTS);
    const bool limited_plate = ClampVoltageStep(x_new, x_old, m_Plate, m_Cathode, MAX_VPK_STEP_VOLTS);
    return limited_grid || limited_screen || limited_plate;
}

std::unique_ptr<Device> PentodeDevice::Clone() const {
    return std::make_unique<PentodeDevice>(*this);
}

/**
 * @brief   Evaluates Koren plate, screen and control-grid currents with exact analytic partial derivatives.
 * @param[in] vpk   Plate-to-cathode voltage \f$V_{pk}\f$, in Volts.
 * @param[in] vg1k  Control-grid-to-cathode voltage \f$V_{g1k}\f$, in Volts.
 * @param[in] vg2k  Screen-grid-to-cathode voltage \f$V_{g2k}\f$, in Volts.
 * @return  Currents and differential conductances at `(vpk, vg1k, vg2k)`.
 */
PentodeDevice::OperatingPoint PentodeDevice::Evaluate(const double vpk, const double vg1k, const double vg2k) const {
    const GridConduction grid = EvaluateGridConduction(vg1k, m_Parameters.GridResistance);
    const PlateAndScreen main = EvaluatePlateAndScreen(m_Parameters, vpk, vg1k, vg2k);
    return {
        .PlateCurrent = main.PlateCurrent,
        .PlateConductance = main.PlateConductance,
        .Transconductance = main.Transconductance,
        .PlateScreenTransconductance = main.PlateScreenTransconductance,
        .ScreenCurrent = main.ScreenCurrent,
        .ScreenConductance = main.ScreenConductance,
        .ScreenGridTransconductance = main.ScreenGridTransconductance,
        .ControlGridCurrent = grid.Current,
        .ControlGridConductance = grid.Conductance,
    };
}

} // namespace Nodalys
