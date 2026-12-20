/**
 * @file    triode_device.cpp
 * @brief   Three-terminal Norman Koren vacuum tube triode device for Nodalys.
 */

#include "devices/vacuum_tubes/triode_device.h"

#include "devices/stamp_helpers.h"
#include "devices/vacuum_tubes/koren_math.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace Nodalys {

namespace {

/// Maximum Newton step allowed on the grid-cathode voltage, in Volts.
constexpr double MAX_VGK_STEP_VOLTS = 20.0;
/// Maximum Newton step allowed on the plate-cathode voltage, in Volts.
constexpr double MAX_VPK_STEP_VOLTS = 100.0;
/// Van der Ziel equivalent plate noise factor relative to \f$4 k_B T g_m\f$ for a space-charge-limited triode.
constexpr double PLATE_NOISE_FACTOR = 2.5;
/// Upper bound on \f$E_1\f$ before `std::pow` to prevent overflow during extreme Newton iterates.
constexpr double MAX_E1_VOLTS = 1e12;

/**
 * @struct  PlateConduction
 * @brief   Evaluated Koren plate current and differential slopes.
 */
struct PlateConduction {
    double Current = 0.0;
    double Conductance = 0.0;
    double Transconductance = 0.0;
};

PlateConduction EvaluatePlate(const TriodeParameters &params, const double vpk, const double vgk) {
    const PlateConduction leakage{.Current = TUBE_GMIN * vpk, .Conductance = TUBE_GMIN, .Transconductance = 0.0};
    if (vpk <= 0.0 || params.Mu <= 0.0 || params.Kp <= 0.0 || params.Kg1 <= 0.0 || params.Exponent <= 1.0) {
        return leakage;
    }

    const double kvb = std::max(params.Kvb, 0.0);
    const double r = std::sqrt(kvb + vpk * vpk);
    const double u = params.Kp * (1.0 / params.Mu + vgk / r);
    const double sp = KorenSoftplus(u);
    const double sig = KorenSigmoid(u);
    const double e1 = std::min((vpk / params.Kp) * sp, MAX_E1_VOLTS);
    if (e1 <= 0.0 || !std::isfinite(e1)) {
        return leakage;
    }

    // Matches SPICE (PWR(E1, EX) + PWRS(E1, EX)) / KG1 = 2 * E1^EX / KG1 for E1 > 0
    const double ip_core = (2.0 / params.Kg1) * std::pow(e1, params.Exponent);
    const double d_ip_d_e1 = (2.0 * params.Exponent / params.Kg1) * std::pow(e1, params.Exponent - 1.0);
    if (!std::isfinite(ip_core) || !std::isfinite(d_ip_d_e1)) {
        return leakage;
    }

    const double d_e1_d_vgk = (vpk / r) * sig;
    const double d_e1_d_vpk = sp / params.Kp - (vpk * vpk / (r * r * r)) * vgk * sig;
    const double gm = std::max(0.0, d_ip_d_e1 * d_e1_d_vgk);
    const double gp = std::max(TUBE_GMIN, d_ip_d_e1 * d_e1_d_vpk + TUBE_GMIN);
    if (!std::isfinite(gm) || !std::isfinite(gp)) {
        return leakage;
    }

    return {.Current = ip_core + TUBE_GMIN * vpk, .Conductance = gp, .Transconductance = gm};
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
 * @brief   Constructs a Norman Koren triode between its plate, grid and cathode nodes.
 * @param[in] plate       Plate MNA unknown index, or negative for ground.
 * @param[in] grid        Grid MNA unknown index, or negative for ground.
 * @param[in] cathode     Cathode MNA unknown index, or negative for ground.
 * @param[in] parameters  Koren model parameters.
 */
TriodeDevice::TriodeDevice(const int plate, const int grid, const int cathode, TriodeParameters parameters)
    : m_Plate(plate), m_Grid(grid), m_Cathode(cathode), m_Parameters(std::move(parameters)) {
}

/**
 * @brief   Stamps the linearized Koren plate current and positive-grid conduction into the MNA system.
 * @param[in,out] sys   MNA system receiving conductance and equivalent current stamps.
 * @param[in]     x     Current Newton iterate vector.
 * @param[in]     time  Analysis time context (unused by the static core).
 */
void TriodeDevice::Stamp(MnaSystem &sys, const std::vector<double> &x, [[maybe_unused]] const TimeContext &time) {
    const double vpk = BranchVoltage(x, m_Plate, m_Cathode);
    const double vgk = BranchVoltage(x, m_Grid, m_Cathode);
    const OperatingPoint op = Evaluate(vpk, vgk);

    const double ip_eq = op.PlateCurrent - op.PlateConductance * vpk - op.Transconductance * vgk;
    StampConductance(sys, m_Plate, m_Cathode, op.PlateConductance);
    sys.AddA(m_Plate, m_Grid, op.Transconductance);
    sys.AddA(m_Plate, m_Cathode, -op.Transconductance);
    sys.AddA(m_Cathode, m_Grid, -op.Transconductance);
    sys.AddA(m_Cathode, m_Cathode, op.Transconductance);
    StampCurrentSource(sys, m_Plate, m_Cathode, ip_eq);

    const double ig_eq = op.GridCurrent - op.GridConductance * vgk;
    StampConductance(sys, m_Grid, m_Cathode, op.GridConductance);
    StampCurrentSource(sys, m_Grid, m_Cathode, ig_eq);
}

/**
 * @brief   Computes the DC or transient current entering one terminal of the triode core.
 * @param[in] terminal  Terminal index (`0 = Plate`, `1 = Grid`, `2 = Cathode`).
 * @param[in] x         MNA solution vector.
 * @return  Current entering the terminal, in Amperes.
 */
double TriodeDevice::TerminalCurrent(const int terminal, const std::vector<double> &x) const {
    const OperatingPoint op = Evaluate(BranchVoltage(x, m_Plate, m_Cathode), BranchVoltage(x, m_Grid, m_Cathode));
    switch (terminal) {
    case 0:
        return op.PlateCurrent;
    case 1:
        return op.GridCurrent;
    case 2:
    default:
        return -op.PlateCurrent - op.GridCurrent;
    }
}

/**
 * @brief   Computes the small-signal complex current entering one terminal of the triode core.
 * @param[in] terminal  Terminal index (`0 = Plate`, `1 = Grid`, `2 = Cathode`).
 * @param[in] x_dc      Converged DC operating-point solution vector.
 * @param[in] x_ac      Small-signal complex AC solution phasor vector.
 * @param[in] omega     Angular frequency in rad/s (unused; capacitances are external).
 * @return  Complex small-signal current phasor entering the terminal, in Amperes.
 */
std::complex<double> TriodeDevice::AcTerminalCurrent(const int terminal,
                                                     const std::vector<double> &x_dc,
                                                     const std::vector<std::complex<double>> &x_ac,
                                                     [[maybe_unused]] const double omega) const {
    const OperatingPoint op = Evaluate(BranchVoltage(x_dc, m_Plate, m_Cathode), BranchVoltage(x_dc, m_Grid, m_Cathode));
    const std::complex<double> vpk = AcBranchVoltage(x_ac, m_Plate, m_Cathode);
    const std::complex<double> vgk = AcBranchVoltage(x_ac, m_Grid, m_Cathode);
    const std::complex<double> ip = op.PlateConductance * vpk + op.Transconductance * vgk;
    const std::complex<double> ig = op.GridConductance * vgk;
    switch (terminal) {
    case 0:
        return ip;
    case 1:
        return ig;
    case 2:
    default:
        return -ip - ig;
    }
}

/**
 * @brief   Computes the output noise variance density contributed by plate shot noise and grid conduction noise.
 * @param[in] x_dc          Converged DC operating-point vector.
 * @param[in] adjoint       Adjoint transfer vector solving \f$Y(j\omega)^T \lambda = e_{\text{out}}\f$.
 * @param[in] frequency_hz  Evaluation frequency in Hertz (unused; white noise only).
 * @return  Output voltage noise power spectral density, in \f$\text{V}^2/\text{Hz}\f$.
 */
double TriodeDevice::OutputNoiseVariance(const std::vector<double> &x_dc,
                                         const std::vector<std::complex<double>> &adjoint,
                                         [[maybe_unused]] const double frequency_hz) const {
    const OperatingPoint op = Evaluate(BranchVoltage(x_dc, m_Plate, m_Cathode), BranchVoltage(x_dc, m_Grid, m_Cathode));
    const double four_kt = GetFourKt(m_Thermal);
    const std::complex<double> plate_tf = AcBranchVoltage(adjoint, m_Plate, m_Cathode);
    const std::complex<double> grid_tf = AcBranchVoltage(adjoint, m_Grid, m_Cathode);
    const double plate_noise = four_kt * PLATE_NOISE_FACTOR * op.Transconductance * std::norm(plate_tf);
    const double grid_noise = four_kt * op.GridConductance * std::norm(grid_tf);
    return plate_noise + grid_noise;
}

/**
 * @brief   Updates the thermal conditions used for plate and grid noise calculations.
 * @param[in] thermal  Simulation and nominal temperatures in kelvin.
 */
void TriodeDevice::SetTemperature(const ThermalConditions &thermal) {
    m_Thermal = thermal;
}

/**
 * @brief   Clamps large per-iteration Newton jumps on \f$V_{pk}\f$ and \f$V_{gk}\f$.
 * @param[in,out] x_new  Candidate solution of the current Newton iteration.
 * @param[in]     x_old  Solution of the previous Newton iteration.
 * @return  True when any voltage component was clamped.
 */
bool TriodeDevice::Limit(std::vector<double> &x_new, const std::vector<double> &x_old) const {
    const bool limited_plate = ClampVoltageStep(x_new, x_old, m_Plate, m_Cathode, MAX_VPK_STEP_VOLTS);
    const bool limited_grid = ClampVoltageStep(x_new, x_old, m_Grid, m_Cathode, MAX_VGK_STEP_VOLTS);
    return limited_plate || limited_grid;
}

std::unique_ptr<Device> TriodeDevice::Clone() const {
    return std::make_unique<TriodeDevice>(*this);
}

/**
 * @brief   Evaluates Koren plate current and positive-grid conduction with exact analytic partial derivatives.
 * @param[in] vpk  Plate-cathode voltage \f$V_{pk}\f$, in Volts.
 * @param[in] vgk  Grid-cathode voltage \f$V_{gk}\f$, in Volts.
 * @return  Currents and differential conductances at `(vpk, vgk)`.
 */
TriodeDevice::OperatingPoint TriodeDevice::Evaluate(const double vpk, const double vgk) const {
    const GridConduction grid = EvaluateGridConduction(vgk, m_Parameters.GridResistance);
    const PlateConduction plate = EvaluatePlate(m_Parameters, vpk, vgk);
    return {
        .PlateCurrent = plate.Current,
        .PlateConductance = plate.Conductance,
        .Transconductance = plate.Transconductance,
        .GridCurrent = grid.Current,
        .GridConductance = grid.Conductance,
    };
}

} // namespace Nodalys
