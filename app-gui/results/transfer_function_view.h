/**
 * @file    transfer_function_view.h
 * @brief   What the Output window shows of a transfer function: its table of gain and impedances.
 * @details A pure function with no ImGui, so the tests run it; the drawing is in the result tables.
 */

#ifndef IMCSIM_TRANSFER_FUNCTION_VIEW_H
#define IMCSIM_TRANSFER_FUNCTION_VIEW_H

#include "results/result_table.h"
#include "simulation/simulation_results.h"

namespace GUI {

// Table
ResultTable TabulateTransferFunction(const Core::TransferFunction &transfer);

} // namespace GUI

#endif // IMCSIM_TRANSFER_FUNCTION_VIEW_H
