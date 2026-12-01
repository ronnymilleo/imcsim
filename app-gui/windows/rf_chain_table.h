/**
 * @file    rf_chain_table.h
 * @brief   The tables of the link budget window: the stages of the RF chain as typed in, and their cascade.
 */

#ifndef IMCSIM_RF_CHAIN_TABLE_H
#define IMCSIM_RF_CHAIN_TABLE_H

#include "circuit/rf_cascade.h"
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace GUI {

/**
 * @enum    StageEditKind
 * @brief   A change to the list of stages, as opposed to the figures of one stage.
 */
enum class StageEditKind {
    ADD,       ///< A new stage at the end of the chain.
    REMOVE,    ///< The stage at the index leaves the chain.
    MOVE_UP,   ///< The stage at the index swaps with the one before it, towards the input.
    MOVE_DOWN, ///< The stage at the index swaps with the one after it, towards the output.
};

/**
 * @struct  StageEdit
 * @brief   A change to the list of stages that a button of the table asks for.
 */
struct StageEdit {
    StageEditKind Kind = StageEditKind::ADD;
    std::size_t Index = 0; ///< The stage the change applies to; unused for ADD.

    /**
     * @brief   Checks whether two StageEdit instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const StageEdit &) const = default;
};

// Editing
void ApplyStageEdit(std::vector<Core::RfStage> &stages, const StageEdit &edit);
std::optional<StageEdit> DrawStageEditor(std::vector<Core::RfStage> &stages);

// Cascade
void DrawCascadeTable(std::span<const Core::RfStage> stages, const Core::Cascade &cascade);

} // namespace GUI

#endif // IMCSIM_RF_CHAIN_TABLE_H
