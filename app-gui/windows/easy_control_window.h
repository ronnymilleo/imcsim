/**
 * @file    easy_control_window.h
 * @brief   Dockable Easy Control panel exposing potentiometers, switches, push buttons and logic inputs.
 */

#ifndef IMCSIM_EASY_CONTROL_WINDOW_H
#define IMCSIM_EASY_CONTROL_WINDOW_H

#include "analysis/analysis_controls.h"
#include "schematic/easy_control.h"
#include "schematic/schematic.h"
#include "windows/app_window.h"
#include <cstddef>
#include <functional>
#include <string_view>
#include <vector>

namespace GUI {

/**
 * @class   EasyControlWindow
 * @brief   Lists every interactive part of the active schematic as knobs, faders, switches or momentary buttons.
 * @details Works both during Live runs (updating the solver in place) and while stopped (marking the schematic
 *          modified with Undo/Redo and offering a Run button). Presentation overrides are saved on the document via
 *          Schematic::SetEasyControl().
 */
class EasyControlWindow : public AppWindow {
public:
    EasyControlWindow(Schematic &schematic,
                      AnalysisControls &controls,
                      std::function<void(std::size_t)> on_locate = {});
    ~EasyControlWindow() override = default;

    // Customization state
    bool IsCustomizing() const;
    void SetCustomizing(bool is_customizing);

    // Actions
    void ResetVisibleControls();

private:
    Schematic &m_Schematic;
    AnalysisControls &m_Controls;
    std::function<void(std::size_t)> m_OnLocate;
    bool m_IsCustomizing = false;
    bool m_ShowHidden = false;

    void Draw() override;
    void DrawToolbar(const EasyControlLayout &layout);
    void DrawCustomizeBar(const EasyControlLayout &layout);
    void DrawGroupSection(std::string_view title,
                          const std::vector<EasyControlItem> &items,
                          const EasyControlLayout &layout,
                          std::size_t total_count,
                          std::size_t &position_offset);
    void DrawControlCard(const EasyControlItem &item,
                         const EasyControlLayout &layout,
                         std::size_t position,
                         std::size_t total_count);
    void DrawCardHeader(const EasyControlItem &item);
    void DrawCardCustomizeFields(const EasyControlItem &item,
                                 const EasyControlLayout &layout,
                                 std::size_t position,
                                 std::size_t total_count);
};

} // namespace GUI

#endif // IMCSIM_EASY_CONTROL_WINDOW_H
