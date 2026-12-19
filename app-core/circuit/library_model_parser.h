/**
 * @file    library_model_parser.h
 * @brief   Turns the .model text of a library model into the parameter structs the netlist and backends evaluate.
 */

#ifndef IMCSIM_LIBRARY_MODEL_PARSER_H
#define IMCSIM_LIBRARY_MODEL_PARSER_H

#include "circuit/components/bjt.h"
#include "circuit/components/diode.h"
#include "circuit/components/jfet.h"
#include "circuit/components/mosfet.h"
#include <expected>
#include <string>

namespace Core {

class Circuit;

// Parameter resolution
[[nodiscard]] std::expected<DiodeParameters, std::string> ResolveDiodeParameters(const Circuit &circuit,
                                                                                 const Diode &diode);
[[nodiscard]] std::expected<BJTParameters, std::string> ResolveBJTParameters(const Circuit &circuit, const BJT &bjt);
[[nodiscard]] std::expected<MOSFETParameters, std::string> ResolveMOSFETParameters(const Circuit &circuit,
                                                                                   const MOSFET &mosfet);
[[nodiscard]] std::expected<JFETParameters, std::string> ResolveJFETParameters(const Circuit &circuit,
                                                                               const JFET &jfet);

} // namespace Core

#endif // IMCSIM_LIBRARY_MODEL_PARSER_H
