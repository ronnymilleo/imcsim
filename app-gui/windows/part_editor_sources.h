/**
 * @file    part_editor_sources.h
 * @brief   The properties of voltage and current sources: the waveform they follow and its parameters.
 */

#ifndef IMCSIM_PART_EDITOR_SOURCES_H
#define IMCSIM_PART_EDITOR_SOURCES_H

#include "base/file_dialog.h"
#include "base/value_field.h"
#include "circuit/components/source.h"
#include "schematic/schematic.h"
#include <array>
#include <cstddef>
#include <optional>
#include <string>

namespace GUI {

/**
 * @struct  SourceFields
 * @brief   The texts being edited for the parameters of each waveform of a source.
 * @details One field per member of the parameters of each waveform, in the order the window lists them. The points of
 *          a piecewise linear source are one text of "time value" pairs.
 */
struct SourceFields {
    /**
     * @enum    ImportKind
     * @brief   File format being chosen in the PWL waveform import dialog.
     */
    enum class ImportKind {
        CSV,
        WAV
    };

    std::array<ValueField, 4> AC;
    std::array<ValueField, 7> Pulse;
    std::array<ValueField, 6> EXP;
    std::array<ValueField, 5> SFFM;
    std::array<ValueField, 5> AM;
    std::array<ValueField, 8> Noise;
    std::array<ValueField, 4> Random;
    std::string PWLText; ///< The "time value" points of a PWL source being typed, as long as the user wants them.
    ValueField WavPeak;  ///< Full-scale amplitude used for WAV imports and built-in PWL presets.
    double WavPeakValue = 1.0;
    Core::WavReconstruction PendingWavReconstruction = Core::WavReconstruction::LINEAR;
    FileDialog PWLImportDialog;
    ImportKind PendingImportKind = ImportKind::CSV;
    std::optional<std::size_t> PendingImportSelection;
    std::string PWLImportError;
};

// Loading
void LoadSourceFields(SourceFields &fields, const Core::Source &source);

// Drawing
void DrawSource(Core::Source &source, SourceFields &fields, ValueField &main_value, Schematic &schematic);

} // namespace GUI

#endif // IMCSIM_PART_EDITOR_SOURCES_H
