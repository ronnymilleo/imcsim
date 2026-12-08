/**
 * @file    export_color.h
 * @brief   Converts packed ImGui colors to 8-bit sRGB colors for vector exports.
 */

#ifndef IMCSIM_EXPORT_COLOR_H
#define IMCSIM_EXPORT_COLOR_H

#include "base/svg_writer.h"
#include "imgui.h"

namespace GUI {

ExportColor ToExportColor(ImU32 color);

} // namespace GUI

#endif // IMCSIM_EXPORT_COLOR_H
