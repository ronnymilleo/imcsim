/**
 * @file    editor_window.h
 * @brief   Schematic editor window with a pannable and zoomable grid canvas.
 */

#ifndef IMCSIM_EDITOR_WINDOW_H
#define IMCSIM_EDITOR_WINDOW_H

#include "analysis/analysis_controls.h"
#include "analysis/analysis_settings_panel.h"
#include "base/helpers.h"
#include "canvas/schematic_canvas.h"
#include "circuit/components/component.h"
#include "imgui.h"
#include "overlays/glow_renderer.h"
#include "overlays/schematic_overlays.h"
#include "results/playback.h"
#include "results/result_store.h"
#include "schematic/canvas_view.h"
#include "schematic/clipboard.h"
#include "schematic/editor_command.h"
#include "schematic/editor_mode.h"
#include "schematic/examples.h"
#include "schematic/preferences.h"
#include "schematic/probing.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file_actions.h"
#include "schematic/selection.h"
#include "schematic/shortcuts.h"
#include "schematic/wire_editing.h"
#include "ui_elements/ui_element.h"
#include "windows/annotation_popover.h"
#include "windows/app_window.h"
#include "windows/block_navigator.h"
#include "windows/editor_context_menu.h"
#include "windows/editor_menus.h"
#include "windows/editor_toolbar.h"
#include "windows/live_input_handler.h"
#include "windows/part_editor.h"
#include "windows/part_picker.h"
#include "windows/part_popover.h"
#include "windows/part_rail.h"
#include "windows/spice_import_dialog.h"
#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace GUI {

/**
 * @class   EditorWindow
 * @brief   Window where the schematic is drawn and edited: components are placed and wired on a grid.
 * @details Positions are stored in world units (one unit per grid cell) and converted to screen pixels
 *          using the current pan offset and zoom factor. The editor is in one EditorMode at a time: selecting (the
 *          default), placing a part, drawing wires, probing or pasting; starting one leaves the others. Modes start
 *          from the EditorToolbar, their keys, or the PartPicker that Space opens, which only ask for them; a status
 *          bar lists the keys of each mode.
 * Schematics are saved to and opened from JSON files by its SchematicFileActions, the colors of a result are drawn by
 * its SchematicOverlays, and where it looks is kept by its CanvasView. Its BlockNavigator moves it into and out of
 * blocks, and the input of each mode, the menus, the properties popover and the context menu live in modules of their
 * own. The root schematic belongs to the application. While a subcircuit is open, this window edits a temporary
 * document and applies it back to the root as one undo step; it otherwise keeps interaction state such as the current
 * mode and drag.
 */
class EditorWindow : public AppWindow {
public:
    EditorWindow(Schematic &schematic,
                 const ResultStore &results,
                 AnalysisControls &controls,
                 AnalysisSettingsPanel &settings_panel,
                 PartEditor &part_editor,
                 GlowRenderer &glow_renderer,
                 TransientPlayback &playback,
                 const Preferences &preferences);
    ~EditorWindow() override = default;

    // Requests, global shortcuts and file popups, whichever window is in front
    void Update();

    // Command bar, drawn by the application under the menu bar
    void DrawCommandBar();

    // Quitting
    void RequestQuit();
    bool IsQuitConfirmed() const;

    // Examples and files
    void RequestExample(const Example &example);
    void RequestInsertExample(const Example &example);
    void RequestImport(std::filesystem::path path);
    void RequestOpenFile(std::filesystem::path path);

    // Menus, drawn inside the main menu bar; their commands run on the next Update()
    void DrawFileMenuItems();
    void DrawEditMenuItems();
    void DrawViewMenuItems();

    // Inspection and scripted actions
    std::optional<ViewTransform> GetLastCanvasView() const;
    ImVec2 GetLastCanvasOrigin() const;
    ImVec2 GetLastCanvasSize() const;
    const Schematic &GetShownSchematic() const;
    Schematic &GetShownSchematic();
    void RequestEditorCommand(EditorCommand command);
    void OpenPartSearch();
    void OpenSpiceLibraryFile(const std::filesystem::path &path);
    bool SetSpiceImportPinSide(std::string_view pin_name, Core::PinSide side);

private:
    /**
     * @struct  TimeSpan
     * @brief   A stretch of time of the transient, in seconds.
     */
    struct TimeSpan {
        double From = 0.0;
        double To = 0.0;
    };

    /**
     * @struct  CanvasFrame
     * @brief   Where the canvas is this frame and what the cursor is over, which each step of the frame reads.
     */
    struct CanvasFrame {
        ImVec2 Origin; ///< Top left corner of the canvas on the screen.
        ImVec2 Size;
        ViewTransform View;     ///< Pan and zoom, once the wheel and the middle button of this frame moved them.
        bool IsHovered = false; ///< Whether the cursor is over the canvas.
        /// The part under the cursor that a live run lets the user set by hand, or none.
        std::optional<LivePart> HoveredLivePart;
    };

    Schematic &m_RootSchematic;
    const ResultStore &m_RootResults; ///< The results of the root schematic, the only one an analysis runs on.
    /// What the editor shows of the results while a block is open: none, since a block has no run of its own.
    const ResultStore m_NoResults{};
    SpiceImportDialog m_SpiceImport; ///< Imports SPICE libraries and sets up the pins of the blocks they become.
    AnalysisControls &m_Controls;
    AnalysisSettingsPanel &m_SettingsPanel;
    PartEditor &m_PartEditor;
    TransientPlayback &m_Playback;
    const Preferences &m_Preferences; ///< How the schematic is drawn and exported.

    // Parts of the editor, in the order they are built
    CanvasView m_View;
    SchematicFileActions m_Files;
    EditorToolbar m_Toolbar;
    PartPicker m_PartPicker;
    PartRail m_PartRail;
    SchematicOverlays m_Overlays;

    EditorMode m_Mode; ///< What clicks and keys on the canvas do now.
    /// The level on show, the document or an open block, which the mode, the overlays and the view follow.
    BlockNavigator m_Navigator;
    bool m_WireVerticalFirst = false; ///< Whether wires go up or down before they turn, kept from one wire to the next.
    LiveInputHandler m_Live; ///< Live runs: what the mouse does to the parts set by hand, and the push button it holds.
    PartPopover m_Popover;   ///< Properties of the selected part, over the canvas.
    AnnotationPopover m_NotePopover; ///< Multiline editor for the selected free-form text note.
    EditorContextMenu m_ContextMenu; ///< What a right click opens.
    /// ImGui closes a popup on Esc before the frame starts, so the editor checks the last frame to leave that
    /// Esc alone.
    bool m_PopupOpenLastFrame = false;

    std::optional<EditorCommand> m_RequestedCommand; ///< Menu command waiting for the next Update().
    std::optional<ViewTransform> m_LastCanvasView;   ///< Transform of the most recently drawn canvas frame, or none.
    ImVec2 m_LastCanvasOrigin{0.0f, 0.0f};           ///< Screen origin of the most recently drawn canvas frame.
    ImVec2 m_LastCanvasSize{0.0f, 0.0f};             ///< Screen size of the most recently drawn canvas frame.

    // Frame
    void Draw() override;
    void HandlePartPicker();
    void DrawRail();
    CanvasFrame BeginCanvas();
    static ImVec2 GetCanvasSize();
    std::optional<LivePart> FindHoveredLivePart(ImVec2 origin) const;
    void HandleCanvasInput(const CanvasFrame &frame);
    void DrawCanvas(const CanvasFrame &frame);
    void DrawSchematicLayers(const CanvasFrame &frame, SchematicCanvas &canvas);
    void HandleModeInput(const CanvasFrame &frame, SchematicCanvas &canvas);
    void DrawCanvasOverlays(const CanvasFrame &frame);
    std::optional<TimeSpan> GetWindowSpan() const;
    std::optional<double> GetShownInstant() const;

    // Modes
    void SetMode(EditorMode mode);

    // Blocks
    const ResultStore &GetShownResults() const;
    void ImportSpiceBlocks(SpiceImportResult imported);

    // Commands and shortcuts
    void HandleCommandRequest();
    void RunPressedShortcuts(ShortcutScope scope);
    void RunCommand(EditorCommand command);
    [[nodiscard]] bool RunFileCommand(EditorCommand command);
    [[nodiscard]] bool RunTurnCommand(EditorCommand command);
    [[nodiscard]] bool RunEditCommand(EditorCommand command);
    [[nodiscard]] bool RunModeCommand(EditorCommand command);
    [[nodiscard]] bool RunBlockCommand(EditorCommand command);
};

} // namespace GUI

#endif // IMCSIM_EDITOR_WINDOW_H
