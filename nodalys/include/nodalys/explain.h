/**
 * @file    explain.h
 * @brief   On-demand introspection of a native solve for the classroom: the MNA matrix with each part's stamp and the
 *          companion model of a capacitor at the first transient step.
 */

#ifndef NODALYS_EXPLAIN_H
#define NODALYS_EXPLAIN_H

#include "nodalys/types.h"
#include <expected>
#include <string>
#include <vector>

namespace Nodalys {

class Circuit;

/**
 * @struct  ExplainEntry
 * @brief   One non-zero of a matrix the explain view shows.
 */
struct ExplainEntry {
    int Row = 0;
    int Col = 0;
    double Value = 0.0;
};

/**
 * @struct  ExplainStamp
 * @brief   What one device contributes to the MNA system at the operating point.
 */
struct ExplainStamp {
    std::string Element;               ///< Netlist name of the device, or a generic label for an internal one.
    std::vector<ExplainEntry> Entries; ///< Its non-zeros, stamped alone into an empty system.
    std::vector<double> Rhs;           ///< Its right-hand side contributions.
};

/**
 * @struct  ExplainMatrix
 * @brief   The MNA system of a circuit at its operating point, taken apart for teaching.
 * @details The assembled matrix also carries the gmin stabilization conductance on the node diagonals, which no single
 *          device stamps, so the stamps sum to the matrix up to that tiny conductance.
 */
struct ExplainMatrix {
    std::vector<std::string> Unknowns; ///< Label per unknown, such as "V(2)" or "I(V1)", in index order.
    std::vector<ExplainEntry> Entries; ///< Non-zeros of the assembled matrix at the operating point.
    std::vector<double> Rhs;           ///< Right-hand side of the assembled system.
    std::vector<double> Solution;      ///< Operating point the matrix is stamped at.
    std::vector<ExplainStamp> Stamps;  ///< One per device, in circuit order.
};

/**
 * @struct  CapacitorCompanion
 * @brief   The backward-Euler companion model of a capacitor at the first transient step, from the operating point.
 * @details The first step integrates with backward Euler: i(t+h) = (C/h) v(t+h) - (C/h) v(0), a conductance C/h in
 *          parallel with a current source -C v(0)/h, which is what the transient stamps.
 */
struct CapacitorCompanion {
    std::string Element;
    double Capacitance = 0.0;       ///< Farads.
    double Voltage = 0.0;           ///< Operating-point voltage across the capacitor, in Volts.
    double Conductance = 0.0;       ///< G_eq = C/h of the first step, in Siemens.
    double EquivalentCurrent = 0.0; ///< I_eq = -C v(0)/h of the first step, in Amperes.
};

// Introspection
[[nodiscard]] std::expected<ExplainMatrix, std::string> ExplainOperatingPointMatrix(const Circuit &circuit);
[[nodiscard]] std::expected<std::vector<CapacitorCompanion>, std::string>
ExplainFirstStepCompanions(const Circuit &circuit, double step_seconds);

} // namespace Nodalys

#endif // NODALYS_EXPLAIN_H
