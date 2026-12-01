/**
 * @file    touchstone_block.cpp
 * @brief   A linear one-port or two-port part given by the S-parameters of a Touchstone file, kept in the schematic.
 */

#include "circuit/components/touchstone_block.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <optional>
#include <utility>

namespace Core {

namespace {

bool IsFiniteMatrix(const std::vector<std::complex<double>> &matrix) {
    return std::ranges::all_of(matrix, [](const std::complex<double> value) {
        return std::isfinite(value.real()) && std::isfinite(value.imag());
    });
}

} // namespace

/**
 * @brief   Creates a block with no data yet.
 * @param[in] type  TOUCHSTONE_ONE_PORT or TOUCHSTONE_TWO_PORT, which fixes the number of ports.
 */
TouchstoneBlock::TouchstoneBlock(const ComponentType type) : Component(type, 0.0) {
}

/**
 * @brief   Copies the block with its name, file name and S-parameters.
 * @return  An independent component of the same kind.
 */
std::unique_ptr<Component> TouchstoneBlock::Clone() const {
    return std::make_unique<TouchstoneBlock>(*this);
}

/**
 * @brief   Tells how many ports the block has, which its kind fixes.
 * @return  1 or 2.
 */
int TouchstoneBlock::GetPortCount() const {
    return GetTouchstonePortCount(m_Type);
}

/**
 * @brief   Returns the name of the file the S-parameters came from.
 * @return  Such as "filter.s2p"; empty until a file is loaded.
 */
const std::string &TouchstoneBlock::GetFileName() const {
    return m_FileName;
}

/**
 * @brief   Returns the S-parameters of the block.
 * @return  The reference impedance and the matrices; no points until a file is loaded.
 */
const TouchstoneData &TouchstoneBlock::GetData() const {
    return m_Data;
}

/**
 * @brief   Tells whether the block has S-parameters to simulate.
 * @return  True once a file is loaded.
 */
bool TouchstoneBlock::HasData() const {
    return !m_Data.Points.empty();
}

/**
 * @brief   Checks whether S-parameters fit the block and can be simulated.
 * @param[in] data  Candidate S-parameters.
 * @return  True for a positive reference impedance and at least one point, with finite non-negative frequencies that
 *          increase and a finite matrix of one row and one column per port at each.
 */
bool TouchstoneBlock::IsValidData(const TouchstoneData &data) const {
    if (!std::isfinite(data.ReferenceOhms) || data.ReferenceOhms <= 0.0 || data.Points.empty()) {
        return false;
    }
    const auto entries = static_cast<std::size_t>(GetPortCount() * GetPortCount());
    std::optional<double> previous_hz;
    for (const SParameterPoint &point : data.Points) {
        if (!std::isfinite(point.FrequencyHz) || point.FrequencyHz < 0.0
            || (previous_hz && point.FrequencyHz <= *previous_hz) || point.Matrix.size() != entries
            || !IsFiniteMatrix(point.Matrix)) {
            return false;
        }
        previous_hz = point.FrequencyHz;
    }
    return true;
}

/**
 * @brief   Gives the block the S-parameters of a file.
 * @param[in] file_name  Name of the file, kept to show where the data came from.
 * @param[in] data       S-parameters; nothing changes unless IsValidData() accepts them.
 */
void TouchstoneBlock::SetNetwork(std::string file_name, TouchstoneData data) {
    if (IsValidData(data)) {
        m_FileName = std::move(file_name);
        m_Data = std::move(data);
    }
}

/**
 * @brief   Tells a Touchstone block from the other parts.
 * @param[in] type  Kind of part.
 * @return  True for the one-port and the two-port blocks.
 */
bool IsTouchstoneBlock(const ComponentType type) {
    return GetFamily(type) == ComponentFamily::NETWORK_DATA;
}

/**
 * @brief   Tells how many ports a kind of Touchstone block has.
 * @param[in] type  Kind of part.
 * @return  2 for the two-port block, 1 for the one-port block and any other part.
 */
int GetTouchstonePortCount(const ComponentType type) {
    return type == ComponentType::TOUCHSTONE_TWO_PORT ? 2 : 1;
}

} // namespace Core
