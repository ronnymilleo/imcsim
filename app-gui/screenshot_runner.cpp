/**
 * @file    screenshot_runner.cpp
 * @brief   Command-line parser and JSON manifest executor for scripted offscreen screenshot generation.
 */

#include "screenshot_runner.h"

#include "app_frame.h"
#include "base/helpers.h"
#include "imgui.h"
#include "imgui_internal.h"
#include "nlohmann/json.hpp"
#include "screenshot_annotations.h"
#include "screenshot_capture.h"
#include "simulation/simulation_backend.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <fstream>
#include <print>
#include <sstream>
#include <thread>
#include <utility>
#include <vector>

namespace GUI {

namespace {

constexpr int DEFAULT_WIDTH = 1920;
constexpr int DEFAULT_HEIGHT = 1080;
constexpr float FRAME_DT = 1.0f / 60.0f;
constexpr int MAX_RUN_POLL_FRAMES = 1800;

struct BackendRestorer {
    ~BackendRestorer() { Core::SetBackend(nullptr); }
};

struct ShotContext {
    OffscreenCapture &Capture;
    AppFrame &Frame;
    std::filesystem::path BaseDir;
    int Width = DEFAULT_WIDTH;
    int Height = DEFAULT_HEIGHT;
};

using StepFn = std::expected<void, std::string> (*)(const ShotContext &, const nlohmann::json &);

struct NamedStep {
    std::string_view Name;
    StepFn Handler;
};

struct NamedEditorCommand {
    std::string_view Name;
    EditorCommand Command;
};

struct NamedKey {
    std::string_view Name;
    ImGuiKey Key;
};

constexpr auto EDITOR_COMMANDS = std::to_array<NamedEditorCommand>({
    {"NEW", EditorCommand::NEW},
    {"OPEN", EditorCommand::OPEN},
    {"SAVE", EditorCommand::SAVE},
    {"IMPORT_SPICE", EditorCommand::IMPORT_SPICE},
    {"EXPORT_SCHEMATIC", EditorCommand::EXPORT_SCHEMATIC},
    {"RUN", EditorCommand::RUN},
    {"UNDO", EditorCommand::UNDO},
    {"REDO", EditorCommand::REDO},
    {"ROTATE", EditorCommand::ROTATE},
    {"MIRROR", EditorCommand::MIRROR},
    {"FLIP", EditorCommand::FLIP},
    {"SELECT_ALL", EditorCommand::SELECT_ALL},
    {"DELETE_SELECTION", EditorCommand::DELETE_SELECTION},
    {"START_SELECTING", EditorCommand::START_SELECTING},
    {"START_WIRING", EditorCommand::START_WIRING},
    {"START_BUS_WIRING", EditorCommand::START_BUS_WIRING},
    {"START_PROBING", EditorCommand::START_PROBING},
    {"ADD_NOTE", EditorCommand::ADD_NOTE},
    {"PLACE_NET_LABEL", EditorCommand::PLACE_NET_LABEL},
    {"FIT", EditorCommand::FIT},
    {"CREATE_BLOCK", EditorCommand::CREATE_BLOCK},
    {"EDIT_BLOCK", EditorCommand::EDIT_BLOCK},
    {"OPEN_BLOCK_SETTINGS", EditorCommand::OPEN_BLOCK_SETTINGS},
    {"APPLY_BLOCK", EditorCommand::APPLY_BLOCK},
    {"DISCARD_BLOCK", EditorCommand::DISCARD_BLOCK},
});

constexpr auto KEY_NAMES = std::to_array<NamedKey>({
    {"Escape", ImGuiKey_Escape},
    {"Enter", ImGuiKey_Enter},
    {"Space", ImGuiKey_Space},
    {"Tab", ImGuiKey_Tab},
    {"Backspace", ImGuiKey_Backspace},
    {"Delete", ImGuiKey_Delete},
    {"Home", ImGuiKey_Home},
    {"F5", ImGuiKey_F5},
    {"P", ImGuiKey_P},
    {"W", ImGuiKey_W},
    {"R", ImGuiKey_R},
    {"0", ImGuiKey_0},
    {"1", ImGuiKey_1},
    {"2", ImGuiKey_2},
    {"3", ImGuiKey_3},
    {"4", ImGuiKey_4},
    {"5", ImGuiKey_5},
    {"6", ImGuiKey_6},
    {"7", ImGuiKey_7},
    {"8", ImGuiKey_8},
    {"9", ImGuiKey_9},
    {".", ImGuiKey_Period},
    {"-", ImGuiKey_Minus},
});

bool EqualsIgnoreCase(const std::string_view a, const std::string_view b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::expected<std::string, std::string> ReadFileString(const std::filesystem::path &path) {
    std::ifstream stream(path);
    if (!stream) {
        return std::unexpected(std::format("Cannot open file '{}'", path.string()));
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
}

std::filesystem::path ResolvePath(const std::filesystem::path &base_dir, const std::string_view raw) {
    const std::filesystem::path path(raw);
    return path.is_absolute() ? path : (base_dir / path);
}

[[nodiscard]] std::expected<void, std::string>
PumpFrames(const ShotContext &ctx, const int count, const float dt = FRAME_DT) {
    for (int i = 0; i < count; ++i) {
        if (const auto rendered = ctx.Capture.RenderFrame(ctx.Frame, ctx.Width, ctx.Height, dt); !rendered) {
            return rendered;
        }
    }
    return {};
}

ImVec2 ParseVec2(const nlohmann::json &node, const ImVec2 fallback) {
    if (!node.is_array() || node.size() != 2 || !node[0].is_number() || !node[1].is_number()) {
        return fallback;
    }
    return {node[0].get<float>(), node[1].get<float>()};
}

AnnotationAnchor ParseAnchor(const nlohmann::json &node) {
    AnnotationAnchor anchor;
    if (!node.is_object()) {
        return anchor;
    }
    anchor.Window = node.value("window", std::string{});
    anchor.Component = node.value("component", std::string{});
    if (node.contains("grid")) {
        anchor.Grid = ParseVec2(node["grid"], {0.0f, 0.0f});
    }
    if (node.contains("pixel")) {
        anchor.Pixel = ParseVec2(node["pixel"], {0.0f, 0.0f});
    }
    anchor.Rel = ParseVec2(node.value("rel", nlohmann::json{}), anchor.Rel);
    anchor.Offset = ParseVec2(node.value("offset", nlohmann::json{}), anchor.Offset);
    return anchor;
}

std::optional<AnnotationShape> ParseShape(const std::string_view text) {
    if (EqualsIgnoreCase(text, "arrow")) {
        return AnnotationShape::ARROW;
    }
    if (EqualsIgnoreCase(text, "box")) {
        return AnnotationShape::BOX;
    }
    if (EqualsIgnoreCase(text, "circle") || EqualsIgnoreCase(text, "ellipse")) {
        return AnnotationShape::CIRCLE;
    }
    if (EqualsIgnoreCase(text, "callout") || EqualsIgnoreCase(text, "badge")) {
        return AnnotationShape::CALLOUT;
    }
    return std::nullopt;
}

[[nodiscard]] std::expected<std::vector<ScreenshotAnnotation>, std::string>
ParseAnnotations(const nlohmann::json &shot_json) {
    std::vector<ScreenshotAnnotation> list;
    if (!shot_json.contains("annotations")) {
        return list;
    }
    const nlohmann::json &items = shot_json["annotations"];
    if (!items.is_array()) {
        return std::unexpected("'annotations' must be an array");
    }
    for (const nlohmann::json &entry : items) {
        const std::string kind = entry.value("type", std::string{"box"});
        const std::optional<AnnotationShape> shape = ParseShape(kind);
        if (!shape) {
            return std::unexpected(std::format("Unknown annotation type '{}'", kind));
        }
        ScreenshotAnnotation item;
        item.Shape = *shape;
        item.At = ParseAnchor(entry.value("at", entry));
        item.From = ParseAnchor(entry.value("from", nlohmann::json{}));
        item.To = ParseAnchor(entry.value("to", nlohmann::json{}));
        item.HasEndpoints = entry.contains("from") && entry.contains("to");
        item.Size = ParseVec2(entry.value("size", nlohmann::json{}), item.Size);
        item.Radius = entry.value("radius", item.Radius);
        item.RadiusY = entry.value("radius_y", item.RadiusY);
        item.Padding = entry.value("padding", item.Padding);
        item.Thickness = entry.value("thickness", item.Thickness);
        item.Rounding = entry.value("rounding", item.Rounding);
        item.TipGap = entry.value("tip_gap", item.TipGap);
        item.Filled = entry.value("filled", item.Filled);
        item.Number = entry.value("number", item.Number);
        item.Label = entry.value("label", std::string{});
        if (entry.contains("color")) {
            const std::string hex = entry["color"].get<std::string>();
            const std::optional<ImU32> parsed = ParseAnnotationColor(hex);
            if (!parsed) {
                return std::unexpected(std::format("Invalid annotation color '{}'", hex));
            }
            item.Color = *parsed;
        }
        list.push_back(std::move(item));
    }
    return list;
}

bool ApplyWireColorPreference(Preferences &prefs, const std::string_view name) {
    for (int i = 0; i < static_cast<int>(WireColoring::COUNT); ++i) {
        const auto mode = static_cast<WireColoring>(i);
        if (EqualsIgnoreCase(GetWireColoringName(mode), name)) {
            prefs.WireColors = mode;
            return true;
        }
    }
    return false;
}

bool ApplyLiveEffectsPreference(Preferences &prefs, const nlohmann::json &effects_json) {
    prefs.LiveEffects.fill(false);
    for (const nlohmann::json &item : effects_json) {
        const std::string wanted = item.get<std::string>();
        bool matched = false;
        for (int i = 0; i < static_cast<int>(LiveEffect::COUNT); ++i) {
            const auto effect = static_cast<LiveEffect>(i);
            if (EqualsIgnoreCase(GetLiveEffectName(effect), wanted)) {
                prefs.SetEffectOn(effect, true);
                matched = true;
            }
        }
        if (!matched) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::expected<void, std::string> ApplyShotPreferences(Preferences &prefs, const nlohmann::json &shot) {
    if (shot.contains("theme")) {
        prefs.Theme = shot["theme"].get<std::string>();
    }
    if (shot.contains("symbols")) {
        const std::string sym = shot["symbols"].get<std::string>();
        prefs.Symbols = EqualsIgnoreCase(sym, "ANSI") ? SymbolStyle::ANSI : SymbolStyle::IEC;
    }
    if (shot.contains("engine")) {
        const std::string eng = shot["engine"].get<std::string>();
        prefs.Engine = EqualsIgnoreCase(eng, "ngspice") ? SimulationEngine::NGSPICE : SimulationEngine::NODALYS;
    }
    if (shot.contains("bring_output_to_front")) {
        prefs.BringOutputToFront = shot["bring_output_to_front"].get<bool>();
    }
    if (shot.contains("wire_colors") && !ApplyWireColorPreference(prefs, shot["wire_colors"].get<std::string>())) {
        return std::unexpected(std::format("Unknown wire_colors '{}'", shot["wire_colors"].get<std::string>()));
    }
    if (shot.contains("live_effects") && !ApplyLiveEffectsPreference(prefs, shot["live_effects"])) {
        return std::unexpected("Unknown entry in 'live_effects'");
    }
    return {};
}

const Example *FindExampleByName(const std::string_view name) {
    const std::string with_ext = std::format("{}.imcsim", name);
    for (const Example &example : GetExamples()) {
        if (EqualsIgnoreCase(example.FileName, name) || EqualsIgnoreCase(example.FileName, with_ext)
            || EqualsIgnoreCase(example.Title, name)) {
            return &example;
        }
    }
    return nullptr;
}

std::expected<void, std::string> StepOpenExample(const ShotContext &ctx, const nlohmann::json &step) {
    const std::string name = step.value("name", std::string{});
    const Example *example = FindExampleByName(name);
    if (example == nullptr) {
        return std::unexpected(std::format("Unknown example '{}'", name));
    }
    ctx.Frame.RequestExample(*example);
    return PumpFrames(ctx, 4);
}

std::expected<void, std::string> StepOpenFile(const ShotContext &ctx, const nlohmann::json &step) {
    const std::filesystem::path path = ResolvePath(ctx.BaseDir, step.value("path", std::string{}));
    if (!std::filesystem::exists(path)) {
        return std::unexpected(std::format("Schematic file not found: '{}'", path.string()));
    }
    ctx.Frame.RequestOpenFile(path);
    return PumpFrames(ctx, 4);
}

std::expected<void, std::string> StepSelectAnalysis(const ShotContext &ctx, const nlohmann::json &step) {
    const std::string wanted = step.value("analysis", std::string{});
    for (const Analysis analysis : ALL_ANALYSES) {
        if (EqualsIgnoreCase(GetAnalysisName(analysis), wanted)) {
            SimulationSettings settings = ctx.Frame.GetSchematic().GetSimulationSettings();
            settings.Selected = analysis;
            ctx.Frame.GetSchematic().SetSimulationSettings(settings);
            return PumpFrames(ctx, 2);
        }
    }
    return std::unexpected(std::format("Unknown analysis '{}'", wanted));
}

std::expected<void, std::string> StepRun(const ShotContext &ctx, [[maybe_unused]] const nlohmann::json &step) {
    AnalysisControls &controls = ctx.Frame.GetAnalysisControls();
    controls.RunSelected();
    if (const auto first = PumpFrames(ctx, 1); !first) {
        return first;
    }
    for (int i = 0; i < MAX_RUN_POLL_FRAMES && controls.IsRunning(); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if (const auto tick = PumpFrames(ctx, 1); !tick) {
            return tick;
        }
    }
    if (controls.IsRunning()) {
        controls.StopRun();
        return std::unexpected("Simulation timed out during screenshot capture");
    }
    if (const std::optional<Analysis> last = controls.GetLastRun();
        last && controls.GetOutcome(*last) == RunOutcome::FAILED) {
        const std::optional<std::string> &err = controls.GetError(*last);
        return std::unexpected(std::format("Simulation failed: {}", err ? *err : "unknown error"));
    }
    return PumpFrames(ctx, 5);
}

std::expected<void, std::string> StepZoomCanvas(const ShotContext &ctx, const nlohmann::json &step) {
    const int steps = step.value("steps", 1);
    const float rel_x = step.value("rel_x", 0.4f);
    const float rel_y = step.value("rel_y", 0.5f);
    const EditorWindow &editor = ctx.Frame.GetEditorWindow();
    const ImVec2 origin = editor.GetLastCanvasOrigin();
    const ImVec2 size = editor.GetLastCanvasSize();
    ImGuiIO &io = ImGui::GetIO();
    io.AddMousePosEvent(origin.x + size.x * rel_x, origin.y + size.y * rel_y);
    if (const auto settled = PumpFrames(ctx, 2); !settled) {
        return settled;
    }
    const float direction = steps >= 0 ? 1.0f : -1.0f;
    for (int i = 0; i < std::abs(steps); ++i) {
        io.AddMouseWheelEvent(0.0f, direction);
        if (const auto tick = PumpFrames(ctx, 1); !tick) {
            return tick;
        }
    }
    return PumpFrames(ctx, 2);
}

std::expected<void, std::string> StepPanCanvas(const ShotContext &ctx, const nlohmann::json &step) {
    const float dx = step.value("dx", 0.0f);
    const float dy = step.value("dy", 0.0f);
    const EditorWindow &editor = ctx.Frame.GetEditorWindow();
    const ImVec2 origin = editor.GetLastCanvasOrigin();
    const ImVec2 size = editor.GetLastCanvasSize();
    const ImVec2 start{origin.x + size.x * 0.5f, origin.y + size.y * 0.5f};
    ImGuiIO &io = ImGui::GetIO();
    io.AddMousePosEvent(start.x, start.y);
    if (const auto r = PumpFrames(ctx, 1); !r) {
        return r;
    }
    io.AddMouseButtonEvent(ImGuiMouseButton_Middle, true);
    if (const auto r = PumpFrames(ctx, 1); !r) {
        return r;
    }
    // Cross ImGui's 6 px drag threshold first, then land at exact (start + delta) so total MouseDelta equals (dx, dy)
    io.AddMousePosEvent(start.x + 8.0f, start.y);
    if (const auto r = PumpFrames(ctx, 1); !r) {
        return r;
    }
    io.AddMousePosEvent(start.x + dx, start.y + dy);
    if (const auto r = PumpFrames(ctx, 1); !r) {
        return r;
    }
    io.AddMouseButtonEvent(ImGuiMouseButton_Middle, false);
    return PumpFrames(ctx, 2);
}

[[nodiscard]] std::expected<ImVec2, std::string> ResolveStepTarget(const ShotContext &ctx, const nlohmann::json &step) {
    const AnnotationAnchor anchor = step.contains("anchor")
                                      ? ParseAnchor(step["anchor"])
                                      : AnnotationAnchor{.Component = step.value("component", std::string{})};
    const std::optional<ImVec2> point = ResolveAnchorPoint(anchor, ctx.Frame);
    if (!point) {
        return std::unexpected("Could not resolve click target on screen");
    }
    return *point;
}

std::expected<void, std::string> StepClick(const ShotContext &ctx, const nlohmann::json &step) {
    const auto target = ResolveStepTarget(ctx, step);
    if (!target) {
        return std::unexpected(target.error());
    }
    ImGuiIO &io = ImGui::GetIO();
    io.AddMousePosEvent(target->x, target->y);
    if (const auto r = PumpFrames(ctx, 2); !r) {
        return r;
    }
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
    if (const auto r = PumpFrames(ctx, 1); !r) {
        return r;
    }
    io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
    return PumpFrames(ctx, 2);
}

std::expected<void, std::string> StepDoubleClick(const ShotContext &ctx, const nlohmann::json &step) {
    const auto target = ResolveStepTarget(ctx, step);
    if (!target) {
        return std::unexpected(target.error());
    }
    ImGuiIO &io = ImGui::GetIO();
    io.AddMousePosEvent(target->x, target->y);
    if (const auto r = PumpFrames(ctx, 2); !r) {
        return r;
    }
    for (int click = 0; click < 2; ++click) {
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, true);
        if (const auto r = PumpFrames(ctx, 1, 0.02f); !r) {
            return r;
        }
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, false);
        if (const auto r = PumpFrames(ctx, 1, 0.02f); !r) {
            return r;
        }
    }
    return PumpFrames(ctx, 3);
}

std::expected<void, std::string> StepHover(const ShotContext &ctx, const nlohmann::json &step) {
    const auto target = ResolveStepTarget(ctx, step);
    if (!target) {
        return std::unexpected(target.error());
    }
    ImGui::GetIO().AddMousePosEvent(target->x, target->y);
    return PumpFrames(ctx, step.value("frames", 3));
}

std::expected<void, std::string> StepParkPointer(const ShotContext &ctx, [[maybe_unused]] const nlohmann::json &step) {
    ImGui::GetIO().AddMousePosEvent(static_cast<float>(ctx.Width) - 8.0f, static_cast<float>(ctx.Height) - 8.0f);
    return PumpFrames(ctx, 2);
}

std::expected<void, std::string> StepOpenPartSearch(const ShotContext &ctx,
                                                    [[maybe_unused]] const nlohmann::json &step) {
    ctx.Frame.GetEditorWindow().OpenPartSearch();
    return PumpFrames(ctx, 2);
}

std::expected<void, std::string> StepTypeText(const ShotContext &ctx, const nlohmann::json &step) {
    const std::string text = step.value("text", std::string{});
    ImGui::GetIO().AddInputCharactersUTF8(text.c_str());
    return PumpFrames(ctx, 2);
}

std::expected<void, std::string> StepPressKey(const ShotContext &ctx, const nlohmann::json &step) {
    const std::string wanted = step.value("key", std::string{});
    for (const NamedKey &entry : KEY_NAMES) {
        if (EqualsIgnoreCase(entry.Name, wanted)) {
            ImGuiIO &io = ImGui::GetIO();
            io.AddKeyEvent(entry.Key, true);
            if (const auto down = PumpFrames(ctx, 1); !down) {
                return down;
            }
            io.AddKeyEvent(entry.Key, false);
            return PumpFrames(ctx, 2);
        }
    }
    return std::unexpected(std::format("Unknown key '{}'", wanted));
}

std::expected<void, std::string> StepEditorCommand(const ShotContext &ctx, const nlohmann::json &step) {
    const std::string wanted = step.value("command", std::string{});
    for (const NamedEditorCommand &entry : EDITOR_COMMANDS) {
        if (EqualsIgnoreCase(entry.Name, wanted)) {
            ctx.Frame.GetEditorWindow().RequestEditorCommand(entry.Command);
            return PumpFrames(ctx, 3);
        }
    }
    return std::unexpected(std::format("Unknown editor command '{}'", wanted));
}

std::optional<Core::PinSide> ParsePinSide(const std::string_view text) {
    if (EqualsIgnoreCase(text, "left")) {
        return Core::PinSide::LEFT;
    }
    if (EqualsIgnoreCase(text, "right")) {
        return Core::PinSide::RIGHT;
    }
    if (EqualsIgnoreCase(text, "top")) {
        return Core::PinSide::TOP;
    }
    if (EqualsIgnoreCase(text, "bottom")) {
        return Core::PinSide::BOTTOM;
    }
    return std::nullopt;
}

std::expected<void, std::string> StepOpenSpiceLibrary(const ShotContext &ctx, const nlohmann::json &step) {
    const std::filesystem::path path = ResolvePath(ctx.BaseDir, step.value("path", std::string{}));
    if (!std::filesystem::exists(path)) {
        return std::unexpected(std::format("SPICE library not found: '{}'", path.string()));
    }
    EditorWindow &editor = ctx.Frame.GetEditorWindow();
    editor.OpenSpiceLibraryFile(path);
    if (const auto opened = PumpFrames(ctx, 3); !opened) {
        return opened;
    }
    if (step.contains("pin_sides") && step["pin_sides"].is_object()) {
        for (const auto &[pin_name, side_val] : step["pin_sides"].items()) {
            const std::string side_str = side_val.get<std::string>();
            const std::optional<Core::PinSide> side = ParsePinSide(side_str);
            if (!side || !editor.SetSpiceImportPinSide(pin_name, *side)) {
                return std::unexpected(std::format("Could not set SPICE pin '{}' to '{}'", pin_name, side_str));
            }
        }
    }
    return PumpFrames(ctx, 2);
}

std::expected<void, std::string> StepSetPlayhead(const ShotContext &ctx, const nlohmann::json &step) {
    TransientPlayback &playback = ctx.Frame.GetPlayback();
    playback.Playing = false;
    if (step.contains("time")) {
        playback.Time = step["time"].get<double>();
        return PumpFrames(ctx, 2);
    }
    const double fraction = std::clamp(step.value("fraction", 0.5), 0.0, 1.0);
    const auto &transient = ctx.Frame.GetResults().GetTransient();
    if (!transient || transient->Times.empty()) {
        return std::unexpected("Cannot set playhead fraction without transient results");
    }
    const double t0 = transient->Times.front();
    const double t1 = transient->Times.back();
    playback.Time = t0 + (t1 - t0) * fraction;
    return PumpFrames(ctx, 2);
}

std::expected<void, std::string> StepSetTransientCursors(const ShotContext &ctx, const nlohmann::json &step) {
    ctx.Frame.GetOutputWindow().SetTransientCursors(step.value("a", 0.0), step.value("b", 0.0));
    return PumpFrames(ctx, 3);
}

std::expected<void, std::string> StepSetTransientXAxis(const ShotContext &ctx, const nlohmann::json &step) {
    if (step.contains("node")) {
        ctx.Frame.GetOutputWindow().SetTransientXAxis(NodeVoltageXAxis{.Node = step["node"].get<int>()});
    } else if (step.contains("current")) {
        ctx.Frame.GetOutputWindow().SetTransientXAxis(
            ComponentCurrentXAxis{.Name = step["current"].get<std::string>()});
    } else if (step.contains("math")) {
        ctx.Frame.GetOutputWindow().SetTransientXAxis(MathChannelXAxis{.Label = step["math"].get<std::string>()});
    } else {
        ctx.Frame.GetOutputWindow().SetTransientXAxis(DefaultXAxis{});
    }
    return PumpFrames(ctx, 3);
}

std::expected<void, std::string> StepShowOutputTab(const ShotContext &ctx, const nlohmann::json &step) {
    const std::string wanted = step.value("tab", std::string{});
    for (const PlotTab tab : PLOT_TABS) {
        if (EqualsIgnoreCase(GetTabLabel(tab), wanted) || EqualsIgnoreCase(GetTabTitle(tab), wanted)) {
            ctx.Frame.GetOutputWindow().ShowTab(tab);
            return PumpFrames(ctx, 3);
        }
    }
    return std::unexpected(std::format("Unknown Output tab '{}'", wanted));
}

std::expected<void, std::string> StepOpenExportPopup(const ShotContext &ctx,
                                                     [[maybe_unused]] const nlohmann::json &step) {
    ctx.Frame.GetOutputWindow().OpenExportPopup();
    return PumpFrames(ctx, 3);
}

std::expected<void, std::string> StepFocusWindow(const ShotContext &ctx, const nlohmann::json &step) {
    const std::string title = step.value("window", std::string{});
    ImGui::SetWindowFocus(title.c_str());
    return PumpFrames(ctx, 2);
}

std::expected<void, std::string> StepSetToolWindow(const ShotContext &ctx, const nlohmann::json &step) {
    ctx.Frame.SetToolWindowOpen(step.value("window", std::string{}), step.value("open", true));
    return PumpFrames(ctx, 2);
}

std::expected<void, std::string> StepWaitFrames(const ShotContext &ctx, const nlohmann::json &step) {
    return PumpFrames(ctx, std::max(1, step.value("count", 2)));
}

constexpr auto STEP_HANDLERS = std::to_array<NamedStep>({
    {"open_example", &StepOpenExample},
    {"open_file", &StepOpenFile},
    {"select_analysis", &StepSelectAnalysis},
    {"run", &StepRun},
    {"zoom_canvas", &StepZoomCanvas},
    {"pan_canvas", &StepPanCanvas},
    {"click", &StepClick},
    {"click_component", &StepClick},
    {"double_click", &StepDoubleClick},
    {"double_click_component", &StepDoubleClick},
    {"hover", &StepHover},
    {"park_pointer", &StepParkPointer},
    {"open_part_search", &StepOpenPartSearch},
    {"type_text", &StepTypeText},
    {"press_key", &StepPressKey},
    {"editor_command", &StepEditorCommand},
    {"open_spice_library", &StepOpenSpiceLibrary},
    {"set_playhead", &StepSetPlayhead},
    {"set_transient_cursors", &StepSetTransientCursors},
    {"set_transient_x_axis", &StepSetTransientXAxis},
    {"show_output_tab", &StepShowOutputTab},
    {"open_export_popup", &StepOpenExportPopup},
    {"focus_window", &StepFocusWindow},
    {"set_tool_window", &StepSetToolWindow},
    {"wait_frames", &StepWaitFrames},
});

[[nodiscard]] std::expected<void, std::string> ExecuteStep(const ShotContext &ctx, const nlohmann::json &step) {
    const std::string action = step.value("action", std::string{});
    for (const NamedStep &entry : STEP_HANDLERS) {
        if (EqualsIgnoreCase(entry.Name, action)) {
            return entry.Handler(ctx, step);
        }
    }
    return std::unexpected(std::format("Unknown screenshot step action '{}'", action));
}

ImGuiWindow *FindActiveImGuiWindow(const std::string_view wanted) {
    const std::string owned(wanted);
    if (ImGuiWindow *exact = ImGui::FindWindowByName(owned.c_str()); exact != nullptr && exact->WasActive) {
        return exact;
    }
    ImGuiContext &ctx = *ImGui::GetCurrentContext();
    for (ImGuiWindow *window : ctx.Windows) {
        if (window != nullptr && window->WasActive && std::string_view(window->Name).contains(wanted)) {
            return window;
        }
    }
    return nullptr;
}

[[nodiscard]] std::expected<std::optional<SDL_Rect>, std::string> ResolveCrop(const ShotContext &ctx,
                                                                              const nlohmann::json &shot) {
    if (!shot.contains("crop")) {
        return std::optional<SDL_Rect>{std::nullopt};
    }
    const nlohmann::json &crop = shot["crop"];
    if (!crop.is_object()) {
        return std::unexpected("'crop' must be an object");
    }
    if (crop.contains("window")) {
        const std::string name = crop["window"].get<std::string>();
        ImGuiWindow *win = FindActiveImGuiWindow(name);
        if (win == nullptr) {
            return std::unexpected(std::format("Crop window '{}' is not active", name));
        }
        const int pad = crop.value("padding", 0);
        const int skip_top = crop.value("skip_top", 0);
        const int height = crop.value("height", static_cast<int>(std::lround(win->Size.y)) - skip_top);
        return SDL_Rect{.x = static_cast<int>(std::lround(win->Pos.x)) - pad,
                        .y = static_cast<int>(std::lround(win->Pos.y)) + skip_top - pad,
                        .w = static_cast<int>(std::lround(win->Size.x)) + pad * 2,
                        .h = height + pad * 2};
    }
    if (crop.contains("canvas_top") || crop.contains("canvas_bottom")) {
        const EditorWindow &editor = ctx.Frame.GetEditorWindow();
        const ImVec2 origin = editor.GetLastCanvasOrigin();
        const ImVec2 size = editor.GetLastCanvasSize();
        const int width = crop.value("width", static_cast<int>(std::lround(size.x)));
        if (crop.contains("canvas_top")) {
            const int h = crop["canvas_top"].get<int>();
            return SDL_Rect{.x = static_cast<int>(std::lround(origin.x)),
                            .y = static_cast<int>(std::lround(origin.y)),
                            .w = width,
                            .h = h};
        }
        const int h = crop["canvas_bottom"].get<int>();
        return SDL_Rect{.x = static_cast<int>(std::lround(origin.x)),
                        .y = static_cast<int>(std::lround(origin.y + size.y)) - h,
                        .w = width,
                        .h = h};
    }
    return SDL_Rect{.x = crop.value("x", 0),
                    .y = crop.value("y", 0),
                    .w = crop.value("width", ctx.Width),
                    .h = crop.value("height", ctx.Height)};
}

[[nodiscard]] std::expected<void, std::string> RunSingleShot(OffscreenCapture &capture,
                                                             const nlohmann::json &shot,
                                                             const std::filesystem::path &base_dir,
                                                             const std::filesystem::path &output_dir) {
    const std::string output_rel = shot.value("output", std::string{});
    if (output_rel.empty()) {
        return std::unexpected("Shot is missing 'output'");
    }
    const int width = shot.value("width", DEFAULT_WIDTH);
    const int height = shot.value("height", DEFAULT_HEIGHT);

    if (ImGui::GetActiveID() != 0) {
        ImGui::ClearActiveID();
    }
    ImGui::ClearIniSettings();
    if (shot.contains("ini_file")) {
        const std::filesystem::path ini_path = ResolvePath(base_dir, shot["ini_file"].get<std::string>());
        if (!std::filesystem::exists(ini_path)) {
            return std::unexpected(std::format("Layout ini_file not found: '{}'", ini_path.string()));
        }
        ImGui::LoadIniSettingsFromDisk(ini_path.string().c_str());
    }
    ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);

    BackendRestorer backend_guard;
    AppFrame frame(capture.GetGlowRenderer());
    if (const auto prefs_ok = ApplyShotPreferences(frame.GetPreferences(), shot); !prefs_ok) {
        return prefs_ok;
    }

    const ShotContext ctx{.Capture = capture, .Frame = frame, .BaseDir = base_dir, .Width = width, .Height = height};
    if (const auto booted = PumpFrames(ctx, 3); !booted) {
        return booted;
    }

    if (shot.contains("steps")) {
        for (const nlohmann::json &step : shot["steps"]) {
            if (const auto ok = ExecuteStep(ctx, step); !ok) {
                return std::unexpected(std::format("{}: {}", output_rel, ok.error()));
            }
        }
    }

    const auto annotations = ParseAnnotations(shot);
    if (!annotations) {
        return std::unexpected(std::format("{}: {}", output_rel, annotations.error()));
    }
    const auto final_render = capture.RenderFrame(frame, width, height, FRAME_DT, [&] {
        DrawScreenshotAnnotations(ImGui::GetForegroundDrawList(), *annotations, frame);
    });
    if (!final_render) {
        return final_render;
    }

    const auto crop = ResolveCrop(ctx, shot);
    if (!crop) {
        return std::unexpected(std::format("{}: {}", output_rel, crop.error()));
    }
    const std::filesystem::path out_path = ResolvePath(output_dir, output_rel);
    if (const auto saved = capture.SavePng(out_path, *crop); !saved) {
        return std::unexpected(std::format("{}: {}", output_rel, saved.error()));
    }
    std::println("Captured {}", out_path.string());
    return {};
}

} // namespace

/**
 * @brief   Parses optional `--capture-screenshots <manifest.json> [--output-dir <dir>] [--only <name>]` arguments.
 * @param[in] args  Command-line tokens excluding `argv[0]`.
 * @return  Parsed options when `--capture-screenshots` is present, `std::nullopt` for normal GUI launch, or an error
 *          string on malformed flags.
 */
std::expected<std::optional<ScreenshotCliOptions>, std::string>
ParseScreenshotCli(const std::span<const std::string_view> args) {
    ScreenshotCliOptions options;
    bool requested = false;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string_view arg = args[i];
        if (arg == "--capture-screenshots") {
            if (i + 1 >= args.size()) {
                return std::unexpected("Missing manifest path after --capture-screenshots");
            }
            options.ManifestPath = args[++i];
            requested = true;
        } else if (arg == "--output-dir") {
            if (i + 1 >= args.size()) {
                return std::unexpected("Missing directory path after --output-dir");
            }
            options.OutputDir = args[++i];
        } else if (arg == "--only") {
            if (i + 1 >= args.size()) {
                return std::unexpected("Missing shot filter after --only");
            }
            options.OnlyShot = std::string(args[++i]);
        }
    }
    if (!requested) {
        return std::optional<ScreenshotCliOptions>{std::nullopt};
    }
    return std::optional<ScreenshotCliOptions>{std::move(options)};
}

/**
 * @brief   Overload parsing raw `main(argc, argv)` arguments for `--capture-screenshots`.
 * @param[in] argc  Argument count from `main`.
 * @param[in] argv  Argument vector from `main`.
 * @return  Parsed options when `--capture-screenshots` is present, `std::nullopt` for normal GUI launch, or an error
 *          string on malformed flags.
 */
std::expected<std::optional<ScreenshotCliOptions>, std::string> ParseScreenshotCli(const int argc, char **argv) {
    std::vector<std::string_view> args;
    for (int i = 1; i < argc; ++i) {
        if (argv[i] != nullptr) {
            args.emplace_back(argv[i]);
        }
    }
    return ParseScreenshotCli(args);
}

/**
 * @brief   Executes every matching screenshot recipe in a JSON manifest offscreen and saves the resulting PNGs.
 * @param[in] options  Manifest path, optional output directory override and optional shot filter.
 * @return  `EXIT_SUCCESS` when all matching shots succeed, or `EXIT_FAILURE` on any error.
 */
int RunScreenshotManifest(const ScreenshotCliOptions &options) {
    const auto text = ReadFileString(options.ManifestPath);
    if (!text) {
        std::println(stderr, "Error: {}", text.error());
        return EXIT_FAILURE;
    }
    const nlohmann::json manifest = nlohmann::json::parse(*text, nullptr, false);
    if (manifest.is_discarded() || !manifest.is_object() || !manifest.contains("shots")
        || !manifest["shots"].is_array()) {
        std::println(stderr, "Error: invalid screenshot manifest '{}'", options.ManifestPath.string());
        return EXIT_FAILURE;
    }

    const std::filesystem::path manifest_dir = std::filesystem::absolute(options.ManifestPath).parent_path();
    const std::filesystem::path base_dir = ResolvePath(manifest_dir, manifest.value("base_dir", std::string{"."}));
    const std::filesystem::path output_dir =
        options.OutputDir ? std::filesystem::absolute(*options.OutputDir)
                          : ResolvePath(manifest_dir, manifest.value("output_dir", std::string{"."}));

    OffscreenCapture capture;
    if (const auto init = capture.Init(); !init) {
        std::println(stderr, "Error initializing offscreen capture: {}", init.error());
        return EXIT_FAILURE;
    }

    int captured = 0;
    for (const nlohmann::json &shot : manifest["shots"]) {
        const std::string name = shot.value("name", shot.value("output", std::string{}));
        if (!options.OnlyShot.empty() && !name.contains(options.OnlyShot)) {
            continue;
        }
        if (const auto ok = RunSingleShot(capture, shot, base_dir, output_dir); !ok) {
            std::println(stderr, "Error capturing '{}': {}", name, ok.error());
            return EXIT_FAILURE;
        }
        ++captured;
    }
    if (captured == 0) {
        std::println(stderr, "Error: no shots matched filter '{}'", options.OnlyShot);
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}

} // namespace GUI
