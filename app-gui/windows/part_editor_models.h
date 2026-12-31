/**
 * @file    part_editor_models.h
 * @brief   The properties of diodes, transistors and op-amps: the model they use and its parameters.
 */

#ifndef IMCSIM_PART_EDITOR_MODELS_H
#define IMCSIM_PART_EDITOR_MODELS_H

#include "base/value_field.h"
#include "circuit/components/bbd.h"
#include "circuit/components/bbd_clock_driver.h"
#include "circuit/components/bjt.h"
#include "circuit/components/charge_pump.h"
#include "circuit/components/compander.h"
#include "circuit/components/comparator.h"
#include "circuit/components/component.h"
#include "circuit/components/diode.h"
#include "circuit/components/dual_rail_charge_pump.h"
#include "circuit/components/igbt.h"
#include "circuit/components/jfet.h"
#include "circuit/components/linear_regulator.h"
#include "circuit/components/mosfet.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/ota.h"
#include "circuit/components/ota_buffer.h"
#include "circuit/components/pentode.h"
#include "circuit/components/triode.h"
#include "schematic/schematic.h"
#include <array>

namespace GUI {

/**
 * @struct  ModelFields
 * @brief   The texts being edited for the parameters of custom diodes, transistors and op-amps.
 * @details One field per member of the parameters of each.
 */
struct ModelFields {
    std::array<ValueField, 11> Diode;
    std::array<ValueField, 16> BJT;
    std::array<ValueField, 25> MOSFET;
    std::array<ValueField, 13> JFET;
    std::array<ValueField, 15> IGBT;
    std::array<ValueField, 12> Triode;
    std::array<ValueField, 16> Pentode;
    std::array<ValueField, 16> Bbd;
    ValueField BbdStageCount;
    std::array<ValueField, 12> BbdClockDriver;
    std::array<ValueField, 8> Compander;
    std::array<ValueField, 11> Ota;
    std::array<ValueField, 12> OtaBuffer;
    std::array<ValueField, 10> Comparator;
    std::array<ValueField, 6> LinearRegulator;
    std::array<ValueField, 6> ChargePump;
    std::array<ValueField, 8> DualRailChargePump;
    std::array<ValueField, 12> OpAmp;
};

// Loading
void LoadModelFields(ModelFields &fields, const Core::Component &component, ValueField &main_value);

// Drawing
void DrawDiode(Core::Diode &diode, ModelFields &fields, Schematic &schematic);
void DrawBJT(Core::BJT &bjt, ModelFields &fields, Schematic &schematic);
void DrawMOSFET(Core::MOSFET &mosfet, ModelFields &fields, Schematic &schematic);
void DrawJFET(Core::JFET &jfet, ModelFields &fields, Schematic &schematic);
void DrawIGBT(Core::IGBT &igbt, ModelFields &fields, Schematic &schematic);
void DrawTriode(Core::Triode &triode, ModelFields &fields, Schematic &schematic);
void DrawPentode(Core::Pentode &pentode, ModelFields &fields, Schematic &schematic);
void DrawBbd(Core::Bbd &bbd, ModelFields &fields, Schematic &schematic);
void DrawBbdClockDriver(Core::BbdClockDriver &driver, ModelFields &fields, Schematic &schematic);
void DrawCompander(Core::Compander &compander, ModelFields &fields, Schematic &schematic);
void DrawOta(Core::Ota &ota, ModelFields &fields, Schematic &schematic);
void DrawOtaBuffer(Core::OtaBuffer &buffer, ModelFields &fields, Schematic &schematic);
void DrawComparator(Core::Comparator &comparator, ModelFields &fields, Schematic &schematic);
void DrawLinearRegulator(Core::LinearRegulator &regulator, ModelFields &fields, Schematic &schematic);
void DrawChargePump(Core::ChargePump &pump, ModelFields &fields, Schematic &schematic);
void DrawDualRailChargePump(Core::DualRailChargePump &pump, ModelFields &fields, Schematic &schematic);
void DrawOpAmp(Core::OpAmp &op_amp, ModelFields &fields, ValueField &main_value, Schematic &schematic);

} // namespace GUI

#endif // IMCSIM_PART_EDITOR_MODELS_H
