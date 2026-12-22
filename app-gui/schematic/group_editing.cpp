/**
 * @file    group_editing.cpp
 * @brief   Turns and mirrors the parts of a selection about a point, and finds that point.
 */

#include "schematic/group_editing.h"

#include <algorithm>
#include <numeric>

namespace GUI {

/**
 * @brief   Moves a part as a point transform moves the schematic around it.
 * @param[in,out] element    Part to move: its position, rotation and mirroring change.
 * @param[in] transform      What happens to the schematic.
 * @note    A mirror is a flip of the local axis of the part plus the rotation that turns that axis into the one
 *          being mirrored, so a mirror of a part turned a quarter keeps its terminals on the line they were on.
 */
void TransformElement(UIElement &element, const PointTransform &transform) {
    element.SetPosition(transform.Apply(element.GetPosition()));
    switch (transform.Type) {
    case PointTransform::Kind::TRANSLATE:
        break;
    case PointTransform::Kind::QUARTER_TURN:
        element.SetRotation(NextRotation(element.GetRotation()));
        break;
    case PointTransform::Kind::MIRROR_LEFT_RIGHT:
        element.SetMirrored(!element.IsMirrored());
        element.SetRotation(InverseRotation(element.GetRotation()));
        break;
    case PointTransform::Kind::MIRROR_TOP_BOTTOM:
        element.SetMirrored(!element.IsMirrored());
        element.SetRotation(NextRotation(NextRotation(InverseRotation(element.GetRotation()))));
        break;
    }
}

/**
 * @brief   Finds the point a selection turns or mirrors about.
 * @param[in] elements     Parts of the schematic.
 * @param[in] wires        Wires of the schematic.
 * @param[in] selection    The selected parts, wires and annotations.
 * @param[in] annotations  Text notes of the schematic.
 * @return  The position of the single selected part or annotation so it pivots in place; otherwise the middle of the
 *          box around the positions of the selected parts, wires and annotations, on the grid.
 */
GridPoint FindPivot(const std::vector<std::unique_ptr<UIElement>> &elements,
                    const std::vector<UIWire> &wires,
                    const Selection &selection,
                    const std::vector<TextAnnotation> &annotations) {
    if (selection.Elements.size() == 1 && selection.Wires.empty() && selection.Annotations.empty()) {
        return elements[*selection.Elements.begin()]->GetPosition();
    }
    if (selection.Elements.empty() && selection.Wires.empty() && selection.Annotations.size() == 1) {
        const std::size_t index = *selection.Annotations.begin();
        if (index < annotations.size()) {
            return annotations[index].Position;
        }
    }
    std::vector<GridPoint> points;
    for (const std::size_t index : selection.Elements) {
        points.push_back(elements[index]->GetPosition());
    }
    for (const std::size_t index : selection.Wires) {
        points.push_back(wires[index].GetStart());
        points.push_back(wires[index].GetEnd());
    }
    for (const std::size_t index : selection.Annotations) {
        if (index < annotations.size()) {
            points.push_back(annotations[index].Position);
        }
    }
    if (points.empty()) {
        return {};
    }
    const auto [low_x, high_x] = std::ranges::minmax(points, {}, &GridPoint::X);
    const auto [low_y, high_y] = std::ranges::minmax(points, {}, &GridPoint::Y);
    return {std::midpoint(low_x.X, high_x.X), std::midpoint(low_y.Y, high_y.Y)};
}

} // namespace GUI
