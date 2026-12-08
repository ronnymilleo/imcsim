/**
 * @file    two_port_noise.cpp
 * @brief   The noise parameters of a two-port, worked out from the correlation of the noise voltages on its terminated
 *          ports.
 * @details The correlation matrices and their transformations are those of Hillbrand and Russer, "An Efficient Method
 *          for Computer Aided Noise Analysis of Linear Amplifier Networks", IEEE Transactions on Circuits and Systems,
 *          1976: the admittance form \f$C_Y\f$ (short-circuit noise currents) goes to the chain form \f$C_A\f$ (a
 *          noise voltage and a noise current at the input of a noiseless two-port) by \f$C_A = T C_Y T^H\f$.
 */

#include "analyses/sp/two_port_noise.h"

#include "devices/pn_junction.h"
#include <algorithm>
#include <cmath>
#include <complex>

namespace Nodalys {

namespace {

/// A noise resistance below this share of the reference impedance, or a noise conductance below this share of its
/// inverse, is no noise at all: the optimum source is then at the edge of the chart, or anywhere for a noiseless
/// two-port, and the formulas that divide by it give way to those limits.
constexpr double NOISELESS_SHARE = 1e-12;

using Complex = std::complex<double>;

/**
 * @struct  Matrix2
 * @brief   A complex 2 by 2 matrix.
 */
struct Matrix2 {
    Complex A11;
    Complex A12;
    Complex A21;
    Complex A22;
};

/**
 * @struct  ChainNoise
 * @brief   The chain correlation matrix \f$C_A\f$ divided by \f$4 k T_0\f$, which turns its entries into a resistance,
 *          a conductance and a dimensionless correlation.
 * @details The two-port is a noise voltage \f$v_n\f$ in series and a noise current \f$i_n\f$ across its input, ahead
 *          of a noiseless copy of it.
 */
struct ChainNoise {
    double ResistanceOhms = 0.0;     ///< \f$\langle |v_n|^2 \rangle / 4 k T_0\f$, the noise resistance \f$R_n\f$.
    double ConductanceSiemens = 0.0; ///< \f$\langle |i_n|^2 \rangle / 4 k T_0\f$.
    Complex Correlation;             ///< \f$\langle v_n i_n^* \rangle / 4 k T_0\f$.
};

Matrix2 ToMatrix2(const PortMatrix &matrix) {
    return {.A11 = matrix[0], .A12 = matrix[1], .A21 = matrix[2], .A22 = matrix[3]};
}

/**
 * @brief   Transforms a correlation matrix: \f$T C T^H\f$.
 */
Matrix2 TransformCorrelation(const Matrix2 &transform, const Matrix2 &correlation) {
    const Matrix2 &t = transform;
    const Matrix2 &c = correlation;
    // T C first, then the product with the conjugate transpose of T
    const Matrix2 tc{.A11 = t.A11 * c.A11 + t.A12 * c.A21,
                     .A12 = t.A11 * c.A12 + t.A12 * c.A22,
                     .A21 = t.A21 * c.A11 + t.A22 * c.A21,
                     .A22 = t.A21 * c.A12 + t.A22 * c.A22};
    return {.A11 = tc.A11 * std::conj(t.A11) + tc.A12 * std::conj(t.A12),
            .A12 = tc.A11 * std::conj(t.A21) + tc.A12 * std::conj(t.A22),
            .A21 = tc.A21 * std::conj(t.A11) + tc.A22 * std::conj(t.A12),
            .A22 = tc.A21 * std::conj(t.A21) + tc.A22 * std::conj(t.A22)};
}

/**
 * @brief   Works out the chain correlation matrix from the noise voltages on the ports terminated by their reference
 *          impedances.
 * @details With the ports terminated, \f$I = -G_0 V\f$ and \f$I = Y V + i\f$ give the short-circuit noise currents
 *          \f$i = -(Y + G_0) V\f$, so \f$C_Y = (Y + G_0) C_V (Y + G_0)^H\f$. The chain form follows with
 *          \f$T = \begin{bmatrix} 0 & -1/Y_{21} \\ 1 & -Y_{11}/Y_{21} \end{bmatrix}\f$.
 * @return  The chain matrix over \f$4 k T_0\f$; none when \f$Y_{21}\f$ is 0, as nothing reaches port 2 from port 1.
 */
std::optional<ChainNoise>
ToChainNoise(const Matrix2 &voltage_correlation, const Matrix2 &admittance, const std::vector<double> &reference_ohms) {
    if (std::abs(admittance.A21) <= 0.0) {
        return std::nullopt;
    }
    const Matrix2 loaded{.A11 = admittance.A11 + 1.0 / reference_ohms[0],
                         .A12 = admittance.A12,
                         .A21 = admittance.A21,
                         .A22 = admittance.A22 + 1.0 / reference_ohms[1]};
    const Matrix2 short_circuit = TransformCorrelation(loaded, voltage_correlation);
    const Matrix2 to_chain{.A11 = 0.0,
                           .A12 = -1.0 / admittance.A21,
                           .A21 = 1.0,
                           .A22 = -admittance.A11 / admittance.A21};
    const Matrix2 chain = TransformCorrelation(to_chain, short_circuit);
    const double scale = 1.0 / (4.0 * BOLTZMANN_CONSTANT * NOISE_REFERENCE_KELVIN);
    return ChainNoise{.ResistanceOhms = chain.A11.real() * scale,
                      .ConductanceSiemens = chain.A22.real() * scale,
                      .Correlation = chain.A12 * scale};
}

/**
 * @brief   The noise factor with a source of admittance \f$Y_s\f$, straight from the chain matrix.
 * @details The source makes a noise current of \f$4 k T_0 G_s\f$ and the two-port adds \f$i_n + Y_s v_n\f$ to it, so
 *          \f$F = 1 + (R_n |Y_s|^2 + 2 \operatorname{Re}(Y_s \rho) + G_n) / G_s\f$. Unlike the four noise parameters,
 *          this holds when \f$R_n\f$ is 0 too.
 * @return  The noise factor, a power ratio; at least 1, which rounding could otherwise take a hair below.
 */
double ComputeNoiseFactor(const ChainNoise &noise, const Complex source_admittance) {
    const double added = noise.ResistanceOhms * std::norm(source_admittance)
                       + 2.0 * (source_admittance * noise.Correlation).real() + noise.ConductanceSiemens;
    return std::max(1.0, 1.0 + added / source_admittance.real());
}

/**
 * @brief   The minimum noise factor and the source reflection that gives it.
 * @details Minimizing the noise factor over the source admittance gives
 *          \f$B_{\text{opt}} = \operatorname{Im} \rho / R_n\f$,
 *          \f$G_{\text{opt}} = \sqrt{G_n / R_n - B_{\text{opt}}^2}\f$ and
 *          \f$F_{\min} = 1 + 2 (R_n G_{\text{opt}} + \operatorname{Re} \rho)\f$.
 * @param[in] noise           Chain matrix over \f$4 k T_0\f$.
 * @param[in] reference_ohms  Reference impedance of port 1, which the reflection is normalized to.
 * @return  The parameters with the noise figure left at 0 dB; for a noiseless two-port, \f$F_{\min} = 1\f$ with the
 *          reflection 0.
 */
TwoPortNoise FindOptimumSource(const ChainNoise &noise, const double reference_ohms) {
    const double resistance = noise.ResistanceOhms;
    const bool has_voltage_noise = resistance > NOISELESS_SHARE * reference_ohms;
    const bool has_current_noise = noise.ConductanceSiemens * reference_ohms > NOISELESS_SHARE;
    TwoPortNoise parameters{.NoiseResistanceOhms = has_voltage_noise ? resistance : 0.0};
    if (!has_voltage_noise && !has_current_noise) {
        return parameters;
    }
    if (!has_voltage_noise) {
        // Current noise alone is shorted out by a source of zero impedance
        parameters.OptimumReflection = -1.0;
        parameters.MinimumNoiseFigureDecibels = 10.0 * std::log10(std::max(1.0, 1.0 + 2.0 * noise.Correlation.real()));
        return parameters;
    }
    const double susceptance = noise.Correlation.imag() / resistance;
    // The square of the conductance is never negative in theory; a fully correlated pair can round it a hair below 0
    const double conductance =
        std::sqrt(std::max(0.0, noise.ConductanceSiemens / resistance - susceptance * susceptance));
    const Complex admittance(conductance, susceptance);
    parameters.OptimumReflection = (1.0 - admittance * reference_ohms) / (1.0 + admittance * reference_ohms);
    const double minimum_factor = 1.0 + 2.0 * (resistance * conductance + noise.Correlation.real());
    parameters.MinimumNoiseFigureDecibels = 10.0 * std::log10(std::max(1.0, minimum_factor));
    return parameters;
}

bool IsFinite(const TwoPortNoise &parameters) {
    return std::isfinite(parameters.NoiseFigureDecibels) && std::isfinite(parameters.MinimumNoiseFigureDecibels)
        && std::isfinite(parameters.NoiseResistanceOhms) && std::isfinite(parameters.OptimumReflection.real())
        && std::isfinite(parameters.OptimumReflection.imag());
}

} // namespace

/**
 * @brief   Works out the noise parameters of a two-port at one frequency.
 * @param[in] voltage_correlation  \f$C_V = \langle V V^H \rangle\f$ of the noise voltages of the devices on the two
 *                                 ports, each terminated by its noiseless reference impedance, in V^2/Hz, row by row.
 * @param[in] admittance           Admittance matrix Y of the ports in siemens, row by row.
 * @param[in] reference_ohms       Reference impedance of each port; port 1 is the input.
 * @return  The noise figure with a source of the reference impedance of port 1, the minimum noise figure, the noise
 *          resistance and the optimum source reflection, all at \f$T_0 = 290\f$ K; none when nothing reaches port 2
 *          from port 1 or a figure is not finite.
 */
std::optional<TwoPortNoise> ComputeTwoPortNoise(const PortMatrix &voltage_correlation,
                                                const PortMatrix &admittance,
                                                const std::vector<double> &reference_ohms) {
    const std::optional<ChainNoise> chain =
        ToChainNoise(ToMatrix2(voltage_correlation), ToMatrix2(admittance), reference_ohms);
    if (!chain) {
        return std::nullopt;
    }
    TwoPortNoise parameters = FindOptimumSource(*chain, reference_ohms[0]);
    parameters.NoiseFigureDecibels = 10.0 * std::log10(ComputeNoiseFactor(*chain, 1.0 / reference_ohms[0]));
    if (!IsFinite(parameters)) {
        return std::nullopt;
    }
    return parameters;
}

} // namespace Nodalys
