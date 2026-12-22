/**
 * @file    mna_system.cpp
 * @brief   The Modified Nodal Analysis (MNA) linear system assembled and solved at each Newton-Raphson iteration.
 */

#include "mna/mna_system.h"

#include "mna/mna_system_storage.h"

#include "linear/dense_matrix.h"
#include "linear/sparse_lu.h"
#include "linear/sparse_matrix.h"
#include "linear/sparse_ordering.h"
#include "mna/mna_solve.h"
#include <algorithm>
#include <utility>

namespace Nodalys {

/**
 * @brief   Constructs an MNA system where all node unknowns precede all branch unknowns.
 * @param[in] node_count    Number of non-ground node-voltage unknowns.
 * @param[in] branch_count  Number of branch-current unknowns.
 */
MnaSystem::MnaSystem(const int node_count, const int branch_count)
    : m_Storage(std::make_unique<Storage>(node_count + branch_count)),
      m_Rhs(static_cast<std::size_t>(node_count + branch_count), 0.0),
      m_IsNodeUnknown(static_cast<std::size_t>(node_count + branch_count), false), m_NodeUnknowns(node_count) {
    std::fill_n(m_IsNodeUnknown.begin(), node_count, true);
}

/**
 * @brief   Constructs an MNA system with an arbitrary ordering of node and branch unknowns.
 * @param[in] is_node_unknown  Flags indicating which unknown indices represent node voltages (`true`) vs. branch
 *                             currents (`false`).
 */
MnaSystem::MnaSystem(std::vector<bool> is_node_unknown)
    : m_Storage(std::make_unique<Storage>(static_cast<int>(is_node_unknown.size()))),
      m_Rhs(is_node_unknown.size(), 0.0), m_IsNodeUnknown(std::move(is_node_unknown)),
      m_NodeUnknowns(static_cast<int>(std::ranges::count(m_IsNodeUnknown, true))) {
}

/**
 * @brief   Deep-copies an MNA system, including its matrix storage and right-hand side.
 * @param[in] other  System to copy.
 */
MnaSystem::MnaSystem(const MnaSystem &other)
    : m_Storage(other.m_Storage ? std::make_unique<Storage>(*other.m_Storage) : nullptr), m_Rhs(other.m_Rhs),
      m_IsNodeUnknown(other.m_IsNodeUnknown), m_FrequencyStamps(other.m_FrequencyStamps),
      m_NodeUnknowns(other.m_NodeUnknowns) {
}

/**
 * @brief   Deep-copies another MNA system into this instance.
 * @param[in] other  System to copy.
 * @return  Reference to this system.
 */
MnaSystem &MnaSystem::operator=(const MnaSystem &other) {
    if (this == &other) {
        return *this;
    }
    m_Storage = other.m_Storage ? std::make_unique<Storage>(*other.m_Storage) : nullptr;
    m_Rhs = other.m_Rhs;
    m_IsNodeUnknown = other.m_IsNodeUnknown;
    m_FrequencyStamps = other.m_FrequencyStamps;
    m_NodeUnknowns = other.m_NodeUnknowns;
    return *this;
}

/**
 * @brief   Move-constructs an MNA system.
 * @param[in,out] other  System to move from.
 */
MnaSystem::MnaSystem(MnaSystem &&other) noexcept = default;

/**
 * @brief   Move-assigns an MNA system.
 * @param[in,out] other  System to move from.
 * @return  Reference to this system.
 */
MnaSystem &MnaSystem::operator=(MnaSystem &&other) noexcept = default;

/**
 * @brief   Destroys the MNA system and its matrix storage.
 */
MnaSystem::~MnaSystem() = default;

/**
 * @brief   Returns the total number of unknowns (node voltages plus branch currents).
 * @return  System dimension.
 */
int MnaSystem::GetSize() const {
    return m_Storage->Real.Matrix.Size();
}

/**
 * @brief   Maps a 1-based circuit node number to its 0-based unknown index.
 * @param[in] node  Circuit node number (`0` for ground).
 * @return  Zero-based unknown index, or `-1` for ground.
 */
int MnaSystem::NodeIndex(const int node) const {
    return node <= 0 ? -1 : node - 1;
}

/**
 * @brief   Maps a 0-based branch ordinal to its unknown index (when all nodes precede all branches).
 * @param[in] ordinal  Zero-based branch ordinal.
 * @return  Unknown index for the branch current.
 */
int MnaSystem::BranchIndex(const int ordinal) const {
    return m_NodeUnknowns + ordinal;
}

/**
 * @brief   Returns the number of node-voltage unknowns in the system.
 * @return  Count of node-voltage unknowns.
 */
int MnaSystem::GetNodeUnknownCount() const {
    return m_NodeUnknowns;
}

/**
 * @brief   Returns how many times the real sparsity ordering was computed or refreshed.
 * @return  Cumulative real symbolic analysis count.
 */
std::uint64_t MnaSystem::GetRealSymbolicAnalysisCount() const {
    return m_Storage->Real.SymbolicAnalysisCount;
}

/**
 * @brief   Returns how many times the complex AC sparsity ordering was computed or refreshed.
 * @return  Cumulative AC symbolic analysis count.
 */
std::uint64_t MnaSystem::GetAcSymbolicAnalysisCount() const {
    return m_Storage->Ac.SymbolicAnalysisCount;
}

/**
 * @brief   Returns assembled matrix entry \f$A(\text{row}, \text{col})\f$.
 * @param[in] row  Zero-based row index.
 * @param[in] col  Zero-based column index.
 * @return  Matrix entry value, or `0.0` when out of bounds or absent.
 */
double MnaSystem::Entry(const int row, const int col) const {
    return m_Storage->Real.Matrix.Entry(row, col);
}

/**
 * @brief   Materializes a dense copy of \f$A\f$ for inherently dense algorithms (e.g. QZ generalized eigenvalues in
 *          `.pz`).
 * @return  Dense copy of the assembled matrix.
 */
DenseMatrix MnaSystem::ToDenseMatrix() const {
    const std::size_t n = static_cast<std::size_t>(GetSize());
    DenseMatrix dense(n, n);
    ForEachNonZero([&dense](const int row, const int col, const double value) {
        dense.At(static_cast<std::size_t>(row), static_cast<std::size_t>(col)) = value;
    });
    return dense;
}

/** @brief   Returns the assembled real CSC matrix, finalizing pending contributions, for read-only sharing.
 *  @return  The assembled real matrix.
 */
const SparseMatrix &MnaSystem::AssembledRealMatrix() const {
    m_Storage->Real.Matrix.Assemble();
    return m_Storage->Real.Matrix;
}

/**
 * @brief   Returns the assembled right-hand side vector.
 * @return  Const reference to the right-hand side vector.
 */
const std::vector<double> &MnaSystem::Rhs() const {
    return m_Rhs;
}

/**
 * @brief   Reports whether an unknown index represents a node voltage or a branch current.
 * @param[in] index  Zero-based unknown index.
 * @return  True when `index` is a node voltage (KCL row); false when it is a branch current or out of range.
 */
bool MnaSystem::IsNodeUnknown(const int index) const {
    return index >= 0 && static_cast<std::size_t>(index) < m_IsNodeUnknown.size()
        && m_IsNodeUnknown[static_cast<std::size_t>(index)];
}

/**
 * @brief   Adds `value` to matrix entry \f$A(\text{row}, \text{col})\f$; silently ignores negative indices (ground).
 * @param[in] row    Zero-based row index, or negative for ground.
 * @param[in] col    Zero-based column index, or negative for ground.
 * @param[in] value  Contribution to accumulate.
 */
void MnaSystem::AddA(const int row, const int col, const double value) {
    if (row < 0 || col < 0) {
        return;
    }
    m_Storage->Real.HasFactor = false;
    m_Storage->Real.Matrix.Add(row, col, value);
}

/**
 * @brief   Adds every non-zero matrix entry of `source` into this system's matrix \f$A\f$.
 * @param[in] source  System whose assembled matrix entries are added.
 */
void MnaSystem::AddMatrixFrom(const MnaSystem &source) {
    source.ForEachNonZero([this](const int row, const int col, const double value) { AddA(row, col, value); });
}

/**
 * @brief   Adds `value` to right-hand side entry \f$\text{rhs}(\text{row})\f$; silently ignores negative indices
 *          (ground).
 * @param[in] row    Zero-based row index, or negative for ground.
 * @param[in] value  Contribution to accumulate.
 */
void MnaSystem::AddRhs(const int row, const double value) {
    if (row < 0) {
        return;
    }
    m_Rhs[static_cast<std::size_t>(row)] += value;
}

/**
 * @brief   Adds a small conductance \f$G_{\min}\f$ from every node unknown to ground to regularize floating/cutset
 *          nodes.
 * @param[in] conductance  Conductance to ground in Siemens.
 */
void MnaSystem::AddGminToNodes(const double conductance) {
    const int size = GetSize();
    for (int index = 0; index < size; ++index) {
        if (IsNodeUnknown(index)) {
            AddA(index, index, conductance);
        }
    }
}

/**
 * @brief   Registers a frequency-dependent matrix delta callback invoked per \f$\omega\f$.
 * @param[in] stamp  Callback and context for the distributed/dispersive element.
 */
void MnaSystem::AddFrequencyStamp(const FrequencyStamp stamp) {
    if (stamp.Stamp != nullptr) {
        m_FrequencyStamps.push_back(stamp);
    }
}

/**
 * @brief   Returns the frequency-dependent matrix delta callbacks registered with this reactive system.
 * @return  Registered frequency stamp callbacks.
 */
const std::vector<FrequencyStamp> &MnaSystem::FrequencyStamps() const {
    return m_FrequencyStamps;
}

/**
 * @brief   Zeros both \f$A\f$ and \f$\text{rhs}\f$ before stamping a new Newton iteration while keeping the locked
 *          sparsity pattern and cached symbolic ordering intact.
 */
void MnaSystem::Clear() {
    m_Storage->Real.Matrix.ZeroValues();
    m_Storage->Real.HasFactor = false;
    std::ranges::fill(m_Rhs, 0.0);
    m_FrequencyStamps.clear();
}

/**
 * @brief   Zeros only \f$\text{rhs}\f$ while preserving the linearized matrix \f$A\f$ (used for small-signal `.tf`
 *          solves).
 */
void MnaSystem::ClearRhs() {
    std::ranges::fill(m_Rhs, 0.0);
}

/**
 * @brief   Solves \f$A \cdot x = \text{rhs}\f$ via row-equilibrated sparse LU with partial pivoting and refinement.
 * @param[out] x  Solution vector.
 * @return  False if the matrix is singular.
 */
bool MnaSystem::Solve(std::vector<double> &x) const {
    return EnsureRealSparseFactored(m_Storage->Real)
        && SolveSparseEquilibrated(m_Storage->Real.Matrix, m_Storage->Real.Lu, m_Storage->Real.RowScales, m_Rhs, x);
}

/**
 * @brief   Solves the transposed (adjoint) system \f$A^T \cdot x = \text{rhs}\f$ reusing the factored sparse LU.
 * @param[in]  rhs  Right-hand side vector.
 * @param[out] x    Adjoint solution vector.
 * @return  False if the matrix is singular or `rhs` size does not match.
 */
bool MnaSystem::SolveTranspose(const std::vector<double> &rhs, std::vector<double> &x) const {
    return EnsureRealSparseFactored(m_Storage->Real)
        && SolveSparseTransposeEquilibrated(m_Storage->Real.Matrix,
                                            m_Storage->Real.Lu,
                                            m_Storage->Real.RowScales,
                                            rhs,
                                            x);
}

/**
 * @brief   Verifies that the equation residual \f$|A \cdot x - \text{rhs}|\f$ satisfies KCL and branch tolerances.
 * @param[in] x               Candidate solution vector.
 * @param[in] voltage_abstol  Absolute tolerance for branch voltage equations in Volts.
 * @param[in] current_abstol  Absolute tolerance for node KCL equations in Amperes.
 * @param[in] reltol          Relative tolerance applied to the largest term or RHS entry per row.
 * @return  True when every equation row satisfies its residual tolerance.
 */
bool MnaSystem::CheckResidual(const std::vector<double> &x,
                              const double voltage_abstol,
                              const double current_abstol,
                              const double reltol) const {
    return CheckSparseResidual(m_Storage->Real.Matrix,
                               m_Rhs,
                               m_IsNodeUnknown,
                               x,
                               voltage_abstol,
                               current_abstol,
                               reltol);
}

/**
 * @brief   The largest KCL/KVL mismatch at a candidate, over the tolerance each row allows.
 * @param[in] x               Candidate solution.
 * @param[in] voltage_abstol  Absolute tolerance of a KVL row.
 * @param[in] current_abstol  Absolute tolerance of a KCL row.
 * @param[in] reltol          Relative tolerance over the row's magnitude scale.
 * @return  The worst normalized mismatch; 1 or less means every row is within its tolerance.
 */
double MnaSystem::ResidualNorm(const std::vector<double> &x,
                               const double voltage_abstol,
                               const double current_abstol,
                               const double reltol) const {
    return SparseResidualNorm(m_Storage->Real.Matrix,
                              m_Rhs,
                              m_IsNodeUnknown,
                              x,
                              voltage_abstol,
                              current_abstol,
                              reltol);
}

/**
 * @brief   The largest KCL/KVL mismatch at a candidate and the MNA row where it occurred.
 * @param[in] x               Candidate solution.
 * @param[in] voltage_abstol  Absolute tolerance of a KVL row.
 * @param[in] current_abstol  Absolute tolerance of a KCL row.
 * @param[in] reltol          Relative tolerance over the row's magnitude scale.
 * @return  The worst normalized mismatch and its row index (-1 when the system is empty).
 */
ResidualPeak MnaSystem::ResidualWorst(const std::vector<double> &x,
                                      const double voltage_abstol,
                                      const double current_abstol,
                                      const double reltol) const {
    return SparseResidualWorst(m_Storage->Real.Matrix,
                               m_Rhs,
                               m_IsNodeUnknown,
                               x,
                               voltage_abstol,
                               current_abstol,
                               reltol);
}

void MnaSystem::VisitNonZeros(void (*callback)(int, int, double, const void *), const void *context) const {
    m_Storage->Real.Matrix.ForEachNonZeroRowMajor(
        [callback, context](const int row, const int col, const double value) { callback(row, col, value, context); });
}

} // namespace Nodalys
