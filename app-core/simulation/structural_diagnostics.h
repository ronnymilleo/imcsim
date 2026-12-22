/**
 * @file    structural_diagnostics.h
 * @brief   Pure pre-solve structural checks that point at offending schematic nodes and components.
 */

#ifndef IMCSIM_STRUCTURAL_DIAGNOSTICS_H
#define IMCSIM_STRUCTURAL_DIAGNOSTICS_H

#include "circuit/circuit.h"
#include <optional>
#include <string>
#include <vector>

namespace Core {

/**
 * @enum    StructuralDiagnosticKind
 * @brief   Category of structural issue found before solving a circuit.
 */
enum class StructuralDiagnosticKind {
    FLOATING_NODE,
    NO_DC_PATH_TO_GROUND,
    VOLTAGE_SOURCE_LOOP,
};

/**
 * @struct  StructuralDiagnostic
 * @brief   One structural issue detected before simulation, linked to its schematic node and/or components.
 */
struct StructuralDiagnostic {
    StructuralDiagnosticKind Kind = StructuralDiagnosticKind::FLOATING_NODE;
    std::string Message;
    std::optional<int> Node;                 ///< Offending non-ground node when known.
    std::vector<std::string> ComponentNames; ///< Schematic component names involved in the diagnostic.

    /**
     * @brief   Compares two structural diagnostics for equality.
     * @return  True when every field matches.
     */
    bool operator==(const StructuralDiagnostic &) const = default;
};

// Pre-solve analysis
std::vector<StructuralDiagnostic> DiagnoseCircuitStructure(const Circuit &circuit);

} // namespace Core

#endif // IMCSIM_STRUCTURAL_DIAGNOSTICS_H
