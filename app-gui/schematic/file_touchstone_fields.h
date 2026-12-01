/**
 * @file    file_touchstone_fields.h
 * @brief   Writes and reads the S-parameters of a Touchstone block in the schematic file.
 * @details The block keeps the data of its file, so the schematic opens without it. Only the file modules include this
 *          header, since nlohmann/json is private to the library.
 */

#ifndef IMCSIM_FILE_TOUCHSTONE_FIELDS_H
#define IMCSIM_FILE_TOUCHSTONE_FIELDS_H

#include "circuit/components/component.h"
#include "nlohmann/json_fwd.hpp"
#include <expected>
#include <string>

namespace GUI {

// S-parameters
void WriteTouchstoneFields(const Core::Component &component, nlohmann::json &object);
[[nodiscard]] std::expected<void, std::string> ReadTouchstoneFields(const nlohmann::json &object,
                                                                    Core::Component &component);

} // namespace GUI

#endif // IMCSIM_FILE_TOUCHSTONE_FIELDS_H
