/**
 * @file    file_annotations.h
 * @brief   Writes schematic text annotations to JSON and reads them back, skipping invalid entries.
 * @details Only the file modules include this header, since nlohmann/json is private to the library.
 */

#ifndef IMCSIM_FILE_ANNOTATIONS_H
#define IMCSIM_FILE_ANNOTATIONS_H

#include "nlohmann/json_fwd.hpp"
#include "schematic/text_annotation.h"
#include <string>
#include <vector>

namespace GUI {

// Writing
nlohmann::json WriteAnnotations(const std::vector<TextAnnotation> &annotations);

// Reading
void ReadAnnotations(const nlohmann::json &object,
                     std::vector<TextAnnotation> &annotations,
                     std::vector<std::string> &warnings);

} // namespace GUI

#endif // IMCSIM_FILE_ANNOTATIONS_H
