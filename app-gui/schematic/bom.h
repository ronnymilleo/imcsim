/**
 * @file    bom.h
 * @brief   Builds a grouped Bill of Materials from a schematic and formats it as Markdown or CSV.
 */

#ifndef IMCSIM_BOM_H
#define IMCSIM_BOM_H

#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace GUI {

class Schematic;

/**
 * @struct  BomRow
 * @brief   One grouped entry in a Bill of Materials: parts sharing the same kind and value or model.
 */
struct BomRow {
    std::string Type;
    std::string ValueOrModel;
    std::size_t Quantity = 0;
    std::vector<std::string> Designators;

    /**
     * @brief   Compares two BomRow entries for equality.
     * @return  True when all fields match.
     */
    bool operator==(const BomRow &) const = default;
};

// Extraction
std::vector<BomRow> BuildBillOfMaterials(const Schematic &schematic);

// Formatting
std::string FormatBomMarkdown(std::span<const BomRow> rows);
std::string FormatBomCsv(std::span<const BomRow> rows);
std::string JoinBomDesignators(std::span<const std::string> designators);

} // namespace GUI

#endif // IMCSIM_BOM_H
