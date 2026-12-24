/**
 * @file    screenshot_annotations.cpp
 * @brief   Declarative tutorial callouts, arrows, circles and highlight boxes drawn onto ImGui's foreground draw list.
 */

#include "screenshot_annotations.h"

#include "imgui_internal.h"
#include "ui_elements/ui_element.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <numbers>
#include <utility>

namespace GUI {

namespace {

constexpr ImU32 HALO_DARK = IM_COL32(12, 14, 20, 200);
constexpr ImU32 PILL_BG = IM_COL32(20, 23, 31, 238);
constexpr ImU32 PILL_TEXT = IM_COL32(248, 250, 252, 255);
constexpr ImU32 BADGE_TEXT = IM_COL32(255, 255, 255, 255);
constexpr float ARROW_HEAD_LENGTH = 14.0f;
constexpr float ARROW_HEAD_HALF_WIDTH = 6.2f;
constexpr float BADGE_RADIUS = 13.0f;

std::optional<std::uint8_t> ParseHexNibble(const char ch) {
    if (ch >= '0' && ch <= '9') {
        return static_cast<std::uint8_t>(ch - '0');
    }
    if (ch >= 'a' && ch <= 'f') {
        return static_cast<std::uint8_t>(10 + (ch - 'a'));
    }
    if (ch >= 'A' && ch <= 'F') {
        return static_cast<std::uint8_t>(10 + (ch - 'A'));
    }
    return std::nullopt;
}

std::optional<std::uint8_t> ParseHexByte(const std::string_view digits) {
    if (digits.size() != 2) {
        return std::nullopt;
    }
    const auto hi = ParseHexNibble(digits[0]);
    const auto lo = ParseHexNibble(digits[1]);
    if (!hi || !lo) {
        return std::nullopt;
    }
    return static_cast<std::uint8_t>((*hi << 4U) | *lo);
}

ImU32 WithAlpha(const ImU32 color, const std::uint8_t alpha) {
    return (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(alpha) << IM_COL32_A_SHIFT);
}

ImGuiWindow *FindVisibleWindow(const std::string_view name) {
    if (name.empty()) {
        return nullptr;
    }
    const std::string owned(name);
    if (ImGuiWindow *exact = ImGui::FindWindowByName(owned.c_str()); exact != nullptr && exact->WasActive) {
        return exact;
    }
    ImGuiContext &ctx = *ImGui::GetCurrentContext();
    for (ImGuiWindow *window : ctx.Windows) {
        if (window != nullptr && window->WasActive && std::string_view(window->Name).contains(name)) {
            return window;
        }
    }
    return nullptr;
}

std::optional<std::pair<ImVec2, ImVec2>> FindComponentScreenBounds(const std::string_view designator,
                                                                   const EditorWindow &editor) {
    const std::optional<ViewTransform> view = editor.GetLastCanvasView();
    if (!view || designator.empty()) {
        return std::nullopt;
    }
    for (const auto &element : editor.GetShownSchematic().GetElements()) {
        if (element->GetComponent().GetName() != designator) {
            continue;
        }
        const WorldBounds bounds = element->GetWorldBounds();
        const ImVec2 a = view->ToScreen(bounds.Min);
        const ImVec2 b = view->ToScreen(bounds.Max);
        return std::pair{ImVec2{std::min(a.x, b.x), std::min(a.y, b.y)},
                         ImVec2{std::max(a.x, b.x), std::max(a.y, b.y)}};
    }
    return std::nullopt;
}

ImVec2 LerpRect(const ImVec2 min, const ImVec2 max, const ImVec2 rel, const ImVec2 offset) {
    return {min.x + (max.x - min.x) * rel.x + offset.x, min.y + (max.y - min.y) * rel.y + offset.y};
}

void DrawPillLabel(ImDrawList *draw_list, const ImVec2 anchor, const std::string_view text, const ImU32 accent) {
    if (text.empty()) {
        return;
    }
    const std::string owned(text);
    const ImVec2 text_size = ImGui::CalcTextSize(owned.c_str());
    const ImVec2 pad{9.0f, 5.0f};
    const ImVec2 min{anchor.x, anchor.y - text_size.y * 0.5f - pad.y};
    const ImVec2 max{anchor.x + text_size.x + pad.x * 2.0f, anchor.y + text_size.y * 0.5f + pad.y};
    draw_list->AddRectFilled({min.x + 1.5f, min.y + 2.0f}, {max.x + 1.5f, max.y + 2.0f}, HALO_DARK, 6.0f);
    draw_list->AddRectFilled(min, max, PILL_BG, 6.0f);
    draw_list->AddRect(min, max, accent, 6.0f, 0, 1.8f);
    draw_list->AddText({min.x + pad.x, min.y + pad.y}, PILL_TEXT, owned.c_str());
}

void DrawBoxAnnotation(ImDrawList *draw_list, const ScreenshotAnnotation &item, const AppFrame &frame) {
    ImVec2 min{};
    ImVec2 max{};
    if (item.HasEndpoints) {
        const auto a = ResolveAnchorPoint(item.From, frame);
        const auto b = ResolveAnchorPoint(item.To, frame);
        if (!a || !b) {
            return;
        }
        min = {std::min(a->x, b->x) - item.Padding, std::min(a->y, b->y) - item.Padding};
        max = {std::max(a->x, b->x) + item.Padding, std::max(a->y, b->y) + item.Padding};
    } else if (item.Size.x > 0.0f && item.Size.y > 0.0f) {
        const auto center = ResolveAnchorPoint(item.At, frame);
        if (!center) {
            return;
        }
        min = {center->x - item.Size.x * 0.5f, center->y - item.Size.y * 0.5f};
        max = {center->x + item.Size.x * 0.5f, center->y + item.Size.y * 0.5f};
    } else {
        const auto bounds = ResolveAnchorBounds(item.At, frame);
        if (!bounds) {
            return;
        }
        min = {bounds->first.x - item.Padding + item.At.Offset.x, bounds->first.y - item.Padding + item.At.Offset.y};
        max = {bounds->second.x + item.Padding + item.At.Offset.x, bounds->second.y + item.Padding + item.At.Offset.y};
    }
    if (item.Filled) {
        draw_list->AddRectFilled(min, max, WithAlpha(item.Color, 26), item.Rounding);
    }
    draw_list->AddRect(min, max, HALO_DARK, item.Rounding, 0, item.Thickness + 2.6f);
    draw_list->AddRect(min, max, item.Color, item.Rounding, 0, item.Thickness);
}

void DrawCircleAnnotation(ImDrawList *draw_list, const ScreenshotAnnotation &item, const AppFrame &frame) {
    const auto center = ResolveAnchorPoint(item.At, frame);
    if (!center) {
        return;
    }
    float rx = item.Radius;
    if (rx <= 0.0f) {
        if (const auto bounds = ResolveAnchorBounds(item.At, frame)) {
            const float dx = (bounds->second.x - bounds->first.x) * 0.5f;
            const float dy = (bounds->second.y - bounds->first.y) * 0.5f;
            rx = std::hypot(dx, dy) + item.Padding;
        } else {
            rx = 24.0f;
        }
    }
    const float ry = item.RadiusY > 0.0f ? item.RadiusY : rx;
    if (item.Filled) {
        draw_list->AddEllipseFilled(*center, {rx, ry}, WithAlpha(item.Color, 26), 0.0f, 48);
    }
    draw_list->AddEllipse(*center, {rx, ry}, HALO_DARK, 0.0f, 48, item.Thickness + 2.6f);
    draw_list->AddEllipse(*center, {rx, ry}, item.Color, 0.0f, 48, item.Thickness);
}

void DrawArrowAnnotation(ImDrawList *draw_list, const ScreenshotAnnotation &item, const AppFrame &frame) {
    const auto from = ResolveAnchorPoint(item.From, frame);
    const auto raw_to = ResolveAnchorPoint(item.To, frame);
    if (!from || !raw_to) {
        return;
    }
    const float dx = raw_to->x - from->x;
    const float dy = raw_to->y - from->y;
    const float len = std::hypot(dx, dy);
    if (len < 4.0f) {
        return;
    }
    const ImVec2 dir{dx / len, dy / len};
    const ImVec2 perp{-dir.y, dir.x};
    const float tip_advance = std::max(0.0f, len - item.TipGap);
    const ImVec2 tip{from->x + dir.x * tip_advance, from->y + dir.y * tip_advance};
    const float head_len = std::min(ARROW_HEAD_LENGTH, tip_advance * 0.65f);
    const ImVec2 base{tip.x - dir.x * head_len, tip.y - dir.y * head_len};
    const ImVec2 left{base.x + perp.x * ARROW_HEAD_HALF_WIDTH, base.y + perp.y * ARROW_HEAD_HALF_WIDTH};
    const ImVec2 right{base.x - perp.x * ARROW_HEAD_HALF_WIDTH, base.y - perp.y * ARROW_HEAD_HALF_WIDTH};
    const ImVec2 shaft_end{tip.x - dir.x * (head_len * 0.7f), tip.y - dir.y * (head_len * 0.7f)};

    draw_list->AddLine(*from, shaft_end, HALO_DARK, item.Thickness + 2.8f);
    draw_list->AddTriangle(tip, left, right, HALO_DARK, 3.2f);
    draw_list->AddLine(*from, shaft_end, item.Color, item.Thickness);
    draw_list->AddTriangleFilled(tip, left, right, item.Color);

    if (!item.Label.empty()) {
        const std::string owned(item.Label);
        const ImVec2 text_size = ImGui::CalcTextSize(owned.c_str());
        const float pill_w = text_size.x + 18.0f;
        const ImVec2 label_pos =
            dir.x >= 0.0f ? ImVec2{from->x - pill_w - 6.0f, from->y} : ImVec2{from->x + 6.0f, from->y};
        DrawPillLabel(draw_list, label_pos, item.Label, item.Color);
    }
}

void DrawCalloutAnnotation(ImDrawList *draw_list, const ScreenshotAnnotation &item, const AppFrame &frame) {
    const auto center = ResolveAnchorPoint(item.At, frame);
    if (!center) {
        return;
    }
    float cursor_x = center->x;
    if (item.Number > 0) {
        const float radius = item.Radius > 0.0f ? item.Radius : BADGE_RADIUS;
        draw_list->AddCircleFilled({center->x + 1.2f, center->y + 1.8f}, radius + 1.2f, HALO_DARK, 32);
        draw_list->AddCircleFilled(*center, radius, item.Color, 32);
        draw_list->AddCircle(*center, radius, IM_COL32(255, 255, 255, 230), 32, 1.8f);
        const std::string num = std::format("{}", item.Number);
        const ImVec2 num_size = ImGui::CalcTextSize(num.c_str());
        draw_list->AddText({center->x - num_size.x * 0.5f, center->y - num_size.y * 0.5f}, BADGE_TEXT, num.c_str());
        cursor_x = center->x + radius + 6.0f;
    }
    if (!item.Label.empty()) {
        DrawPillLabel(draw_list, {cursor_x, center->y}, item.Label, item.Color);
    }
}

} // namespace

/**
 * @brief   Parses a CSS-style `#RRGGBB` or `#RRGGBBAA` hex color string into an `ImU32` color.
 * @param[in] hex  Color text starting with optional `#`.
 * @return  Packed `ImU32` color, or `std::nullopt` when the string is not valid hex.
 */
std::optional<ImU32> ParseAnnotationColor(std::string_view hex) {
    if (!hex.empty() && hex.front() == '#') {
        hex.remove_prefix(1);
    }
    if (hex.size() != 6 && hex.size() != 8) {
        return std::nullopt;
    }
    const auto r = ParseHexByte(hex.substr(0, 2));
    const auto g = ParseHexByte(hex.substr(2, 2));
    const auto b = ParseHexByte(hex.substr(4, 2));
    const std::optional<std::uint8_t> a = hex.size() == 8 ? ParseHexByte(hex.substr(6, 2)) : std::uint8_t{255};
    if (!r || !g || !b || !a) {
        return std::nullopt;
    }
    return IM_COL32(*r, *g, *b, *a);
}

/**
 * @brief   Resolves an annotation anchor to screen-space pixel coordinates in the current frame.
 * @param[in] anchor  Declarative anchor specification.
 * @param[in] frame   Rendered application frame holding active schematic and ImGui windows.
 * @return  Screen-space pixel point, or `std::nullopt` when the named component or window is not visible.
 */
std::optional<ImVec2> ResolveAnchorPoint(const AnnotationAnchor &anchor, const AppFrame &frame) {
    if (anchor.Pixel) {
        return ImVec2{anchor.Pixel->x + anchor.Offset.x, anchor.Pixel->y + anchor.Offset.y};
    }
    if (anchor.Grid) {
        const std::optional<ViewTransform> view = frame.GetEditorWindow().GetLastCanvasView();
        if (!view) {
            return std::nullopt;
        }
        const ImVec2 screen = view->ToScreen(*anchor.Grid);
        return ImVec2{screen.x + anchor.Offset.x, screen.y + anchor.Offset.y};
    }
    if (const auto bounds = ResolveAnchorBounds(anchor, frame)) {
        return LerpRect(bounds->first, bounds->second, anchor.Rel, anchor.Offset);
    }
    return std::nullopt;
}

/**
 * @brief   Resolves the bounding screen rectangle of an anchor's target component, window, or full viewport.
 * @param[in] anchor  Declarative anchor specification.
 * @param[in] frame   Rendered application frame.
 * @return  `(min, max)` screen coordinates, or `std::nullopt` when the named target is missing.
 */
std::optional<std::pair<ImVec2, ImVec2>> ResolveAnchorBounds(const AnnotationAnchor &anchor, const AppFrame &frame) {
    if (!anchor.Component.empty()) {
        return FindComponentScreenBounds(anchor.Component, frame.GetEditorWindow());
    }
    if (!anchor.Window.empty()) {
        ImGuiWindow *window = FindVisibleWindow(anchor.Window);
        if (window == nullptr) {
            return std::nullopt;
        }
        return std::pair{window->Pos, ImVec2{window->Pos.x + window->Size.x, window->Pos.y + window->Size.y}};
    }
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    return std::pair{ImVec2{0.0f, 0.0f}, display};
}

/**
 * @brief   Renders a sequence of declarative tutorial annotations onto the foreground draw list.
 * @param[in,out] draw_list    Foreground `ImDrawList` (`ImGui::GetForegroundDrawList()`).
 * @param[in]     annotations  Ordered annotations to render from back to front.
 * @param[in]     frame        Application frame providing window and schematic geometry.
 */
void DrawScreenshotAnnotations(ImDrawList *draw_list,
                               const std::span<const ScreenshotAnnotation> annotations,
                               const AppFrame &frame) {
    if (draw_list == nullptr) {
        return;
    }
    for (const ScreenshotAnnotation &item : annotations) {
        switch (item.Shape) {
        case AnnotationShape::BOX:
            DrawBoxAnnotation(draw_list, item, frame);
            break;
        case AnnotationShape::CIRCLE:
            DrawCircleAnnotation(draw_list, item, frame);
            break;
        case AnnotationShape::ARROW:
            DrawArrowAnnotation(draw_list, item, frame);
            break;
        case AnnotationShape::CALLOUT:
            DrawCalloutAnnotation(draw_list, item, frame);
            break;
        default:
            break;
        }
    }
}

} // namespace GUI
