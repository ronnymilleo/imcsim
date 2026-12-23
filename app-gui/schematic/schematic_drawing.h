/**
 * @file    schematic_drawing.h
 * @brief   Schematic drawing shared by the editor and the SVG export: colors, probe markers and the export itself.
 */

#ifndef IMCSIM_SCHEMATIC_DRAWING_H
#define IMCSIM_SCHEMATIC_DRAWING_H

#include "base/helpers.h"
#include "canvas/schematic_canvas.h"
#include "imgui.h"
#include "schematic/schematic.h"
#include "ui_elements/ui_element.h"
#include <expected>
#include <optional>
#include <string>

namespace GUI {

inline constexpr float MEASUREMENT_MARKER_RADIUS = 4.0f;
/// Terminal rings on screen, relative to the zoom like junction dots: 4 pixels at the default zoom.
inline constexpr float SCREEN_TERMINAL_RING_SCALE = 0.2f;

// Static annotations
void DrawTextAnnotation(SchematicCanvas &canvas,
                        const ViewTransform &view,
                        const TextAnnotation &annotation,
                        ImU32 color);
void DrawTextAnnotations(SchematicCanvas &canvas, const ViewTransform &view, const Schematic &schematic, ImU32 color);
void DrawMeasurementMarkers(SchematicCanvas &canvas, const ViewTransform &view, Schematic &schematic);
void DrawTerminalNumbers(SchematicCanvas &canvas,
                         const ViewTransform &view,
                         const Schematic &schematic,
                         float ring_scale);

/**
 * @struct  SchematicBounds
 * @brief   The area a schematic covers when drawn, labels and probe markers included, in grid units.
 */
struct SchematicBounds {
    ImVec2 Min;
    ImVec2 Max;
};

// Extent
std::optional<SchematicBounds> MeasureSchematic(Schematic &schematic, SymbolStyle style, bool terminal_numbers);

// Export
std::expected<std::string, std::string>
RenderSchematicSvg(Schematic &schematic, SymbolStyle style, bool terminal_numbers, bool dark);

} // namespace GUI

#endif // IMCSIM_SCHEMATIC_DRAWING_H
