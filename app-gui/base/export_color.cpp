/**
 * @file    export_color.cpp
 * @brief   Converts packed ImGui colors to 8-bit sRGB colors for vector exports.
 */

#include "base/export_color.h"

#include <cstdint>

namespace GUI {

/**
 * @brief   Extracts the red, green and blue channels of a packed ImGui color, discarding alpha.
 * @param[in] color  Packed 32-bit ImGui color (`IM_COL32`).
 * @return  8-bit sRGB channels for SVG or figure export.
 */
ExportColor ToExportColor(const ImU32 color) {
    return {static_cast<std::uint8_t>((color >> IM_COL32_R_SHIFT) & 0xFF),
            static_cast<std::uint8_t>((color >> IM_COL32_G_SHIFT) & 0xFF),
            static_cast<std::uint8_t>((color >> IM_COL32_B_SHIFT) & 0xFF)};
}

} // namespace GUI
