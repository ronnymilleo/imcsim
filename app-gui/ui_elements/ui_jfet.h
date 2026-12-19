/**
 * @file    ui_jfet.h
 * @brief   Schematic symbol of an N- or P-channel JFET.
 */

#ifndef IMCSIM_UI_JFET_H
#define IMCSIM_UI_JFET_H

#include "ui_elements/ui_transistor.h"

namespace GUI {

/**
 * @class   UIJFET
 * @brief   Junction FET drawn as a gate lead meeting a continuous channel bar between drain and source.
 * @details The arrow on the gate lead points into the channel for NJF and out of it for PJF. IEC style encloses the
 *          junction in a circle while ANSI leaves it open.
 */
class UIJFET : public UITransistor {
public:
    UIJFET(Core::ComponentType type, GridPoint position, Rotation rotation);
    ~UIJFET() override = default;

protected:
    void DrawSymbol(SchematicCanvas &canvas, const ViewTransform &view, ImU32 color, SymbolStyle style) const override;
    const char *GetModelName() const override;
};

} // namespace GUI

#endif // IMCSIM_UI_JFET_H
