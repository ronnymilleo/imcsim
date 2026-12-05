/**
 * @file    two_tone_measures_panel.h
 * @brief   Controls and readouts for single-point two-tone HB metrics: IM3, IIP3/OIP3 and mixer conversion gain.
 */

#ifndef IMCSIM_TWO_TONE_MEASURES_PANEL_H
#define IMCSIM_TWO_TONE_MEASURES_PANEL_H

#include "plots/harmonic_balance_view.h"
#include "schematic/schematic.h"
#include "simulation/simulation_results.h"
#include "simulation/two_tone_measures.h"
#include <cstddef>
#include <string>

namespace GUI {

/**
 * @class   TwoToneMeasuresPanel
 * @brief   Draws interactive selectors and readouts for mixer conversion gain and single-point IM3/IP3 inside the
 *          Harmonic balance tab.
 */
class TwoToneMeasuresPanel {
public:
    void Draw(std::size_t result_version, const Core::HarmonicBalance &result, Schematic &schematic);

private:
    std::size_t m_SyncedVersion = 0;
    std::string m_ConversionInputId;
    std::string m_ConversionOutputId;
    int m_ConversionRfTone = 1;
    Core::ConversionSideband m_ConversionSideband = Core::ConversionSideband::DIFFERENCE;
    std::string m_InterceptInputId;
    std::string m_InterceptOutputId;
    double m_ReferenceOhms = Core::DEFAULT_TWO_TONE_REFERENCE_OHMS;
};

} // namespace GUI

#endif // IMCSIM_TWO_TONE_MEASURES_PANEL_H
