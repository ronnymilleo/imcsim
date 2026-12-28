/**
 * @file    file_easy_control.h
 * @brief   Writes Easy Control layout settings to JSON and reads them back, warning on invalid entries.
 * @details Only the file modules include this header, since nlohmann/json is private to the library.
 */

#ifndef IMCSIM_FILE_EASY_CONTROL_H
#define IMCSIM_FILE_EASY_CONTROL_H

#include "nlohmann/json_fwd.hpp"
#include "schematic/easy_control.h"
#include <string>
#include <vector>

namespace GUI {

// Writing
nlohmann::json WriteEasyControl(const EasyControlLayout &layout);

// Reading
EasyControlLayout ReadEasyControl(const nlohmann::json &object, std::vector<std::string> &warnings);

} // namespace GUI

#endif // IMCSIM_FILE_EASY_CONTROL_H
