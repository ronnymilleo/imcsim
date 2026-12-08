/**
 * @file    part_editor_rf_block.h
 * @brief   The properties of an RF IC block: presets and editable datasheet fields.
 */

#ifndef IMCSIM_PART_EDITOR_RF_BLOCK_H
#define IMCSIM_PART_EDITOR_RF_BLOCK_H

#include "base/value_field.h"
#include "circuit/components/rf_block.h"
#include "schematic/schematic.h"

namespace GUI {

/**
 * @struct  RfBlockFields
 * @brief   Editable text buffers for the datasheet parameters of an RF IC block.
 */
struct RfBlockFields {
    ValueField GainDecibels;
    ValueField NoiseFigureDecibels;
    ValueField InputP1dBDbm;
    ValueField InputIip3Dbm;
    ValueField InputImpedanceOhms;
    ValueField OutputImpedanceOhms;
    ValueField LoPhaseNoiseDbcHz;
    ValueField LoPhaseNoiseOffsetHz;
    ValueField SupplyCurrentAmps;
};

// Loading
void LoadRfBlockFields(RfBlockFields &fields, const Core::Component &component);

// Drawing
void DrawRfBlock(Core::RfBlock &block, RfBlockFields &fields, Schematic &schematic);

} // namespace GUI

#endif // IMCSIM_PART_EDITOR_RF_BLOCK_H
