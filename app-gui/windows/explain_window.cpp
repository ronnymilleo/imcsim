/**
 * @file    explain_window.cpp
 * @brief   The classroom window that takes a native solve apart: Newton iterations, the MNA matrix with each part's
 *          stamp, and the companion model of the capacitors at the first transient step.
 */

#include "windows/explain_window.h"

#include "backends/nodalys/compiler.h"
#include "base/theme.h"
#include "base/value_field.h"
#include "simulation/simulation_backend.h"
#include <algorithm>
#include <format>
#include <utility>

namespace GUI {

namespace {

/// Past this many unknowns the matrix grid is too wide to read; the explain view is for classroom-sized circuits.
constexpr std::size_t MAX_EXPLAINED_UNKNOWNS = 40;
constexpr float MATRIX_HEIGHT = 18.0f;

/**
 * @brief   A dense grid of the entries of one stamp or of the whole assembled matrix, for the table to read.
 */
std::vector<std::vector<double>> DenseGrid(const std::vector<Nodalys::ExplainEntry> &entries, const std::size_t size) {
    std::vector<std::vector<double>> grid(size, std::vector<double>(size, 0.0));
    for (const Nodalys::ExplainEntry &entry : entries) {
        if (entry.Row >= 0 && entry.Col >= 0 && static_cast<std::size_t>(entry.Row) < size
            && static_cast<std::size_t>(entry.Col) < size) {
            grid[static_cast<std::size_t>(entry.Row)][static_cast<std::size_t>(entry.Col)] = entry.Value;
        }
    }
    return grid;
}

} // namespace

/**
 * @brief   Creates the window for a schematic and its results.
 * @param[in] schematic  Schematic whose circuit is explained; it must outlive the window.
 * @param[in] results    Results whose last operating point supplies the Newton iterations; they must outlive the
 * window.
 * @note    It starts closed; Tools opens it.
 */
ExplainWindow::ExplainWindow(Schematic &schematic, ResultStore &results)
    : AppWindow("Explain the solve", true), m_Schematic(schematic), m_Results(results) {
    SetOpen(false);
    SetInitialSize(ImVec2(720.0f, 560.0f));
}

void ExplainWindow::Draw() {
    if (Core::GetBackend().GetName() != "Nodalys") {
        ImGui::TextDisabled("The explain view needs the Nodalys backend; pick it in Preferences");
        return;
    }
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
    ImGui::InputDouble("First step (s)", &m_StepSeconds, 0.0, 0.0, "%.6g");
    ImGui::SetItemTooltip("Length of the first transient step the capacitor companion models are computed at");
    ImGui::SameLine();
    if (ImGui::Button("Explain the current circuit")) {
        Explain();
    }
    if (!m_Error.empty()) {
        ImGui::TextColored(GetErrorTextColor(), "%s", m_Error.c_str());
    }
    DrawNewtonIterations();
    ImGui::Separator();
    DrawMatrix();
    ImGui::Separator();
    DrawCompanions();
}

/**
 * @brief   Compiles the current circuit and takes its operating point apart, keeping the matrix and the companions.
 */
void ExplainWindow::Explain() {
    m_Error.clear();
    m_Matrix.reset();
    m_Companions.clear();
    m_Stamp = -1;
    if (m_StepSeconds <= 0.0) {
        m_Error = "The first step must be positive";
        return;
    }
    std::vector<std::string> warnings;
    const std::expected<Nodalys::Circuit, std::string> compiled =
        Core::CompileCircuit(m_Schematic.GetCircuit(), &warnings);
    if (!compiled) {
        m_Error = compiled.error();
        return;
    }
    const std::expected<Nodalys::ExplainMatrix, std::string> matrix = Nodalys::ExplainOperatingPointMatrix(*compiled);
    if (!matrix) {
        m_Error = matrix.error();
        return;
    }
    m_Matrix = *matrix;
    const std::expected<std::vector<Nodalys::CapacitorCompanion>, std::string> companions =
        Nodalys::ExplainFirstStepCompanions(*compiled, m_StepSeconds);
    if (!companions) {
        m_Error = companions.error();
        return;
    }
    m_Companions = *companions;
}

/**
 * @brief   The Newton iterations of the last operating point, as a table of residual, step and limiting.
 */
void ExplainWindow::DrawNewtonIterations() {
    DrawFieldLabel("Newton iterations");
    const std::optional<Core::OperatingPoint> &point = m_Results.GetOperatingPoint();
    if (!point || point->NewtonTrace.empty()) {
        ImGui::TextDisabled("Run an operating point on Nodalys to see its Newton iterations");
        return;
    }
    if (ImGui::BeginTable("##explain_newton",
                          4,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, ImGui::GetFontSize() * 8.0f))) {
        ImGui::TableSetupColumn("Iteration");
        ImGui::TableSetupColumn("Residual");
        ImGui::TableSetupColumn("Step");
        ImGui::TableSetupColumn("Limited");
        ImGui::TableHeadersRow();
        for (const Core::NewtonIteration &iteration : point->NewtonTrace) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%d", iteration.Iteration);
            ImGui::TableNextColumn();
            ImGui::Text("%.4g", iteration.Residual);
            ImGui::TableNextColumn();
            ImGui::Text("%.4g", iteration.StepDelta);
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(iteration.IsLimited ? "yes" : "no");
        }
        ImGui::EndTable();
    }
    ImGui::SetItemTooltip("Residual and step are normalized: 1 is the tolerance the convergence test allows");
}

/**
 * @brief   The MNA matrix at the operating point, whole or one part's stamp, with the right-hand side and the solution.
 */
void ExplainWindow::DrawMatrix() {
    DrawFieldLabel("MNA matrix at the operating point");
    if (!m_Matrix) {
        ImGui::TextDisabled("Press Explain to take the current circuit apart");
        return;
    }
    const Nodalys::ExplainMatrix &matrix = *m_Matrix;
    const std::size_t size = matrix.Unknowns.size();
    if (size > MAX_EXPLAINED_UNKNOWNS) {
        ImGui::TextDisabled("The circuit has %zu unknowns; the explain grid shows up to %zu",
                            size,
                            MAX_EXPLAINED_UNKNOWNS);
        return;
    }
    DrawStampPicker(matrix);
    const bool is_whole = m_Stamp < 0;
    const std::vector<Nodalys::ExplainEntry> &entries =
        is_whole ? matrix.Entries : matrix.Stamps[static_cast<std::size_t>(m_Stamp)].Entries;
    const std::vector<double> &rhs = is_whole ? matrix.Rhs : matrix.Stamps[static_cast<std::size_t>(m_Stamp)].Rhs;
    DrawMatrixGrid(matrix, entries, rhs, is_whole);
}

/**
 * @brief   The picker between the whole assembled matrix and one part's stamp.
 */
void ExplainWindow::DrawStampPicker(const Nodalys::ExplainMatrix &matrix) {
    m_Stamp = std::clamp(m_Stamp, -1, static_cast<int>(matrix.Stamps.size()) - 1);
    const std::string shown = m_Stamp < 0 ? "All parts" : matrix.Stamps[static_cast<std::size_t>(m_Stamp)].Element;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12.0f);
    if (ImGui::BeginCombo("##explain_stamp", shown.c_str())) {
        if (ImGui::Selectable("All parts", m_Stamp < 0)) {
            m_Stamp = -1;
        }
        for (std::size_t index = 0; index < matrix.Stamps.size(); ++index) {
            const Nodalys::ExplainStamp &stamp = matrix.Stamps[index];
            if (ImGui::Selectable(stamp.Element.c_str(), static_cast<int>(index) == m_Stamp)) {
                m_Stamp = static_cast<int>(index);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip(
        "One part's stamp shows what it alone contributes; the assembled matrix also carries the tiny "
        "gmin conductance on the node diagonals");
}

/**
 * @brief   The matrix grid: one row per equation, one column per unknown, the right-hand side, and the solution row
 *          when the whole assembled matrix is shown.
 * @param[in] entries   Non-zeros of the assembled matrix or of the selected stamp.
 * @param[in] rhs       Right-hand side of the same system.
 * @param[in] is_whole  Whether the whole assembled matrix is shown, which adds the solution row.
 */
void ExplainWindow::DrawMatrixGrid(const Nodalys::ExplainMatrix &matrix,
                                   const std::vector<Nodalys::ExplainEntry> &entries,
                                   const std::vector<double> &rhs,
                                   const bool is_whole) {
    const std::size_t size = matrix.Unknowns.size();
    const std::vector<std::vector<double>> grid = DenseGrid(entries, size);
    if (!ImGui::BeginTable("##explain_matrix",
                           static_cast<int>(size) + 2,
                           ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX
                               | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit,
                           ImVec2(0.0f, ImGui::GetFontSize() * MATRIX_HEIGHT))) {
        return;
    }
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed);
    for (const std::string &unknown : matrix.Unknowns) {
        ImGui::TableSetupColumn(unknown.c_str());
    }
    ImGui::TableSetupColumn("RHS");
    ImGui::TableHeadersRow();
    ImGui::PushFont(GetMonospaceFont(), 0.0f);
    for (std::size_t row = 0; row < size; ++row) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(matrix.Unknowns[row].c_str());
        for (std::size_t col = 0; col < size; ++col) {
            ImGui::TableNextColumn();
            if (grid[row][col] != 0.0) {
                ImGui::Text("%.3g", grid[row][col]);
            }
        }
        ImGui::TableNextColumn();
        if (row < rhs.size() && rhs[row] != 0.0) {
            ImGui::Text("%.3g", rhs[row]);
        }
    }
    if (is_whole) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted("Solution");
        for (std::size_t col = 0; col < size && col < matrix.Solution.size(); ++col) {
            ImGui::TableNextColumn();
            ImGui::Text("%.3g", matrix.Solution[col]);
        }
    }
    ImGui::PopFont();
    ImGui::EndTable();
}

/**
 * @brief   The backward-Euler companion model of each capacitor at the first transient step.
 */
void ExplainWindow::DrawCompanions() {
    DrawFieldLabel("Capacitor companion at the first step (backward Euler)");
    if (m_Companions.empty()) {
        ImGui::TextDisabled("No capacitor in the explained circuit");
        return;
    }
    if (ImGui::BeginTable("##explain_companions",
                          5,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY,
                          ImVec2(0.0f, ImGui::GetFontSize() * 8.0f))) {
        ImGui::TableSetupColumn("Element");
        ImGui::TableSetupColumn("C (F)");
        ImGui::TableSetupColumn("v0 (V)");
        ImGui::TableSetupColumn("G_eq = C/h (S)");
        ImGui::TableSetupColumn("I_eq = -C v0/h (A)");
        ImGui::TableHeadersRow();
        ImGui::PushFont(GetMonospaceFont(), 0.0f);
        for (const Nodalys::CapacitorCompanion &companion : m_Companions) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(companion.Element.c_str());
            ImGui::TableNextColumn();
            ImGui::Text("%.4g", companion.Capacitance);
            ImGui::TableNextColumn();
            ImGui::Text("%.4g", companion.Voltage);
            ImGui::TableNextColumn();
            ImGui::Text("%.4g", companion.Conductance);
            ImGui::TableNextColumn();
            ImGui::Text("%.4g", companion.EquivalentCurrent);
        }
        ImGui::PopFont();
        ImGui::EndTable();
    }
    ImGui::SetItemTooltip(
        "The first transient step stamps a conductance C/h in parallel with a current source -C v0/h, "
        "where v0 is the operating-point voltage across the capacitor");
}

} // namespace GUI
