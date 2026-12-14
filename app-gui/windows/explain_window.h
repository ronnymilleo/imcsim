/**
 * @file    explain_window.h
 * @brief   The classroom window that takes a native solve apart: Newton iterations, the MNA matrix with each part's
 *          stamp, and the companion model of the capacitors at the first transient step.
 */

#ifndef IMCSIM_EXPLAIN_WINDOW_H
#define IMCSIM_EXPLAIN_WINDOW_H

#include "results/result_store.h"
#include "schematic/schematic.h"
#include "windows/app_window.h"
#include <nodalys/explain.h>
#include <optional>
#include <string>
#include <vector>

namespace GUI {

/**
 * @class   ExplainWindow
 * @brief   Explains the last native solve on demand, for classrooms.
 * @details The Newton iterations come from the last operating point result; the matrix and the companion models are
 *          computed from the current circuit when Explain is pressed, since they need a compile and a solve of their
 *          own. Only the Nodalys backend reports these; ngspice keeps its internals to itself.
 */
class ExplainWindow : public AppWindow {
public:
    ExplainWindow(Schematic &schematic, ResultStore &results);
    ~ExplainWindow() override = default;

private:
    Schematic &m_Schematic;
    ResultStore &m_Results;
    std::optional<Nodalys::ExplainMatrix> m_Matrix;
    std::vector<Nodalys::CapacitorCompanion> m_Companions;
    std::string m_Error;         ///< Why the last explain failed, empty when it worked or has not run.
    double m_StepSeconds = 1e-6; ///< First transient step the companion models are computed at.
    int m_Stamp = -1;            ///< Index of the stamp the matrix shows, or -1 for the whole assembled matrix.

    void Draw() override;
    void Explain();
    void DrawNewtonIterations();
    void DrawMatrix();
    void DrawStampPicker(const Nodalys::ExplainMatrix &matrix);
    void DrawMatrixGrid(const Nodalys::ExplainMatrix &matrix,
                        const std::vector<Nodalys::ExplainEntry> &entries,
                        const std::vector<double> &rhs,
                        bool is_whole);
    void DrawCompanions();
};

} // namespace GUI

#endif // IMCSIM_EXPLAIN_WINDOW_H
