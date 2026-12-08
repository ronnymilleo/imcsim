/**
 * @file    touchstone_block.h
 * @brief   A linear one-port or two-port part given by the S-parameters of a Touchstone file, kept in the schematic.
 */

#ifndef IMCSIM_TOUCHSTONE_BLOCK_H
#define IMCSIM_TOUCHSTONE_BLOCK_H

#include "circuit/components/component.h"
#include <complex>
#include <memory>
#include <string>
#include <vector>

namespace Core {

/**
 * @struct  SParameterPoint
 * @brief   The scattering matrix of a network at one frequency.
 */
struct SParameterPoint {
    double FrequencyHz = 0.0;
    /// The matrix row by row: \f$S_{11}, S_{12}, S_{21}, S_{22}\f$ for a two-port, which is not the order of the file.
    std::vector<std::complex<double>> Matrix;

    /**
     * @brief   Compares two SParameterPoint values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const SParameterPoint &) const = default;
};

/**
 * @struct  TouchstoneData
 * @brief   The S-parameters of a network at increasing frequencies, every port referred to one impedance.
 */
struct TouchstoneData {
    double ReferenceOhms = 50.0;
    std::vector<SParameterPoint> Points;

    /**
     * @brief   Compares two TouchstoneData values for equality.
     * @return  True when all fields match.
     */
    bool operator==(const TouchstoneData &) const = default;
};

/**
 * @class   TouchstoneBlock
 * @brief   A one-port (.s1p) or two-port (.s2p) block: each port between its terminal and the reference terminal, which
 *          comes last.
 * @details The block keeps the S-parameters it was loaded with, not a path, so a schematic opens with its blocks on
 *          any computer; the name of the file is kept only to show where they came from. A block that has not been
 *          given a file yet has no data and cannot be simulated. The part has no value.
 */
class TouchstoneBlock : public Component {
public:
    explicit TouchstoneBlock(ComponentType type);
    ~TouchstoneBlock() override = default;

    std::unique_ptr<Component> Clone() const override;

    // Ports
    int GetPortCount() const;

    // Network
    const std::string &GetFileName() const;
    const TouchstoneData &GetData() const;
    bool HasData() const;
    bool IsValidData(const TouchstoneData &data) const;
    void SetNetwork(std::string file_name, TouchstoneData data);

private:
    std::string m_FileName;
    TouchstoneData m_Data;
};

// Kinds
bool IsTouchstoneBlock(ComponentType type);
int GetTouchstonePortCount(ComponentType type);

} // namespace Core

#endif // IMCSIM_TOUCHSTONE_BLOCK_H
