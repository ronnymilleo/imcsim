/**
 * @file    mna_ac_solve.cpp
 * @brief   The small-signal AC and complex-transpose solves of the MNA system, split from its real solves by topic.
 */

#include "mna/mna_system.h"

#include "linear/sparse_lu.h"
#include "linear/sparse_matrix.h"
#include "mna/mna_solve.h"
#include "mna/mna_system_storage.h"
#include <algorithm>
#include <complex>
#include <utility>

namespace Nodalys {

/**
 * @brief   Solves the small-signal complex AC system \f$(A_{\text{DC}} + j \omega C_{\text{AC}}) \cdot x_{\text{AC}} =
 *          b_{\text{AC}}\f$.
 * @param[in]  reactive  System whose matrix holds the reactive coefficients \f$C_{\text{AC}}\f$ and whose RHS holds
 *                       the small-signal AC source excitation \f$b_{\text{AC}}\f$.
 * @param[in]  omega     Angular frequency \f$\omega = 2\pi f\f$ in rad/s.
 * @param[out] x_ac      Complex small-signal solution vector (node phasors and branch current phasors).
 * @return  False if the complex matrix at frequency \f$\omega\f$ is singular.
 */
bool MnaSystem::SolveAc(const MnaSystem &reactive, const double omega, std::vector<std::complex<double>> &x_ac) const {
    const std::size_t n = static_cast<std::size_t>(GetSize());
    if (reactive.GetSize() != GetSize()) {
        return false;
    }
    std::vector<std::complex<double>> b_orig(n);
    for (std::size_t r = 0; r < n; ++r) {
        b_orig[r] = std::complex<double>(reactive.m_Rhs[r], 0.0);
    }
    return SolveAcFor(reactive, omega, b_orig, x_ac);
}

/**
 * @brief   Solves the small-signal complex AC system \f$(A_{\text{DC}} + j \omega C_{\text{AC}}) \cdot x_{\text{AC}} =
 *          \text{rhs}\f$ for an explicit complex right-hand side.
 * @param[in]  reactive  System holding the reactive coefficients \f$C_{\text{AC}}\f$.
 * @param[in]  omega     Angular frequency \f$\omega = 2\pi f\f$ in rad/s.
 * @param[in]  rhs       Complex right-hand side excitation vector.
 * @param[out] x_ac      Complex small-signal solution vector.
 * @return  False if the complex matrix at frequency \f$\omega\f$ is singular or sizes differ.
 */
bool MnaSystem::SolveAcFor(const MnaSystem &reactive,
                           const double omega,
                           const std::vector<std::complex<double>> &rhs,
                           std::vector<std::complex<double>> &x_ac) const {
    return EnsureAcSparseFactored(m_Storage->Ac,
                                  m_Storage->Real,
                                  reactive.m_Storage->Real,
                                  omega,
                                  reactive.m_FrequencyStamps)
        && SolveSparseEquilibrated(m_Storage->Ac.Matrix, m_Storage->Ac.Lu, m_Storage->Ac.RowScales, rhs, x_ac);
}

/**
 * @brief   Solves the small-signal complex AC system for multiple right-hand sides, reusing the LU factorization.
 * @param[in]  reactive   Reactive system holding \f$C_{\text{AC}}\f$.
 * @param[in]  omega      Angular frequency \f$\omega = 2\pi f\f$ in rad/s.
 * @param[in]  rhs_list   List of complex right-hand side excitation vectors.
 * @param[out] solutions  Output list of complex solution vectors.
 * @return  False if the complex matrix at frequency \f$\omega\f$ is singular.
 */
bool MnaSystem::SolveAcMultiple(const MnaSystem &reactive,
                                const double omega,
                                const std::vector<std::vector<std::complex<double>>> &rhs_list,
                                std::vector<std::vector<std::complex<double>>> &solutions) const {
    if (!EnsureAcSparseFactored(m_Storage->Ac,
                                m_Storage->Real,
                                reactive.m_Storage->Real,
                                omega,
                                reactive.m_FrequencyStamps)) {
        return false;
    }
    solutions.resize(rhs_list.size());
    for (std::size_t i = 0; i < rhs_list.size(); ++i) {
        if (!SolveSparseEquilibrated(m_Storage->Ac.Matrix,
                                     m_Storage->Ac.Lu,
                                     m_Storage->Ac.RowScales,
                                     rhs_list[i],
                                     solutions[i])) {
            return false;
        }
    }
    return true;
}

/**
 * @brief   Solves the transposed (adjoint) small-signal AC system \f$(A_{\text{DC}} + j \omega C_{\text{AC}})^T \cdot
 *          \lambda = e_{\text{out}}\f$ for a unit excitation at `output_unknown`, used by small-signal noise analysis
 *          (`.noise`).
 * @param[in]  reactive        Reactive system holding \f$C_{\text{AC}}\f$.
 * @param[in]  omega           Angular frequency \f$\omega = 2\pi f\f$ in rad/s.
 * @param[in]  output_unknown  Zero-based unknown index receiving unit excitation.
 * @param[out] adjoint         Complex adjoint solution vector.
 * @return  False if the matrix is singular, sizes differ, or `output_unknown` is out of range.
 */
bool MnaSystem::SolveAcTranspose(const MnaSystem &reactive,
                                 const double omega,
                                 const int output_unknown,
                                 std::vector<std::complex<double>> &adjoint) const {
    const int size = GetSize();
    if (reactive.GetSize() != size || output_unknown < 0 || output_unknown >= size) {
        return false;
    }
    std::vector<std::complex<double>> b_orig(static_cast<std::size_t>(size), std::complex<double>(0.0, 0.0));
    b_orig[static_cast<std::size_t>(output_unknown)] = std::complex<double>(1.0, 0.0);
    return SolveAcTransposeFor(reactive, omega, b_orig, adjoint);
}

/**
 * @brief   Solves the transposed small-signal system \f$Y(j\omega)^T \cdot \lambda = \text{rhs}\f$ for any complex
 *          right-hand side, which AC sensitivity uses for a differential output.
 * @param[in]  reactive  Reactive system holding \f$C_{\text{AC}}\f$.
 * @param[in]  omega     Angular frequency \f$\omega = 2\pi f\f$ in rad/s.
 * @param[in]  rhs       Complex right-hand side vector.
 * @param[out] adjoint   Complex adjoint solution vector.
 * @return  False if the matrix is singular or the sizes differ.
 */
bool MnaSystem::SolveAcTransposeFor(const MnaSystem &reactive,
                                    const double omega,
                                    const std::vector<std::complex<double>> &rhs,
                                    std::vector<std::complex<double>> &adjoint) const {
    return EnsureAcSparseFactored(m_Storage->Ac,
                                  m_Storage->Real,
                                  reactive.m_Storage->Real,
                                  omega,
                                  reactive.m_FrequencyStamps)
        && SolveSparseTransposeEquilibrated(m_Storage->Ac.Matrix,
                                            m_Storage->Ac.Lu,
                                            m_Storage->Ac.RowScales,
                                            rhs,
                                            adjoint);
}

/**
 * @brief   Solves \f$A^T \cdot x = \text{rhs}\f$ for a complex right-hand side, where \f$A\f$ is the real matrix of
 *          the system, as the DC adjoint of a small-signal quantity needs.
 * @param[in]  rhs  Complex right-hand side vector.
 * @param[out] x    Complex adjoint solution vector.
 * @return  False if the matrix is singular or the sizes differ.
 */
bool MnaSystem::SolveTransposeComplex(const std::vector<std::complex<double>> &rhs,
                                      std::vector<std::complex<double>> &x) const {
    const std::size_t n = static_cast<std::size_t>(GetSize());
    if (rhs.size() != n || !EnsureRealSparseFactored(m_Storage->Real)) {
        return false;
    }
    std::vector<double> rhs_real(n);
    std::vector<double> rhs_imag(n);
    for (std::size_t i = 0; i < n; ++i) {
        rhs_real[i] = rhs[i].real();
        rhs_imag[i] = rhs[i].imag();
    }
    std::vector<double> x_real;
    std::vector<double> x_imag;
    if (!SolveSparseTransposeEquilibrated(m_Storage->Real.Matrix,
                                          m_Storage->Real.Lu,
                                          m_Storage->Real.RowScales,
                                          rhs_real,
                                          x_real)
        || !SolveSparseTransposeEquilibrated(m_Storage->Real.Matrix,
                                             m_Storage->Real.Lu,
                                             m_Storage->Real.RowScales,
                                             rhs_imag,
                                             x_imag)) {
        return false;
    }
    x.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        x[i] = std::complex<double>(x_real[i], x_imag[i]);
    }
    return true;
}

} // namespace Nodalys
