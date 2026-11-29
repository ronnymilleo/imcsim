/**
 * @file    schematic_loading.h
 * @brief   Loads a schematic file in a test, failing the test when the file does not load.
 */

#ifndef IMCSIM_SCHEMATIC_LOADING_H
#define IMCSIM_SCHEMATIC_LOADING_H

#include "schematic/schematic_file.h"
#include <catch2/catch_test_macros.hpp>
#include <string>
#include <utility>

/**
 * @brief   Loads a schematic from its JSON text.
 * @param[in] text  JSON text of the file.
 * @return  What the file holds; the test fails, with the error of the loader, when it does not load.
 */
inline GUI::LoadedSchematic LoadOrFail(const std::string &text) {
    auto loaded = GUI::LoadSchematic(text);
    if (!loaded) {
        FAIL(loaded.error());
    }
    return std::move(*loaded);
}

#endif // IMCSIM_SCHEMATIC_LOADING_H
