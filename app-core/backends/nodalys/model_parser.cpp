/**
 * @file    model_parser.cpp
 * @brief   Turns the .model text of a library model into the parameter structs Nodalys evaluates.
 */

#include "backends/nodalys/model_parser.h"

#include "circuit/library_model_parser.h"

namespace Core {

/**
 * @brief   Resolves the parameters a diode part simulates with: its own, or its library `.model` parsed for Nodalys.
 * @param[in] circuit  Circuit that carries the library model the part names, when it names one.
 * @param[in] diode    Diode, Zener diode, or LED part to resolve the parameters of.
 * @return  The resolved parameters, or the reason its library model cannot be simulated by Nodalys.
 */
std::expected<DiodeParameters, std::string> ResolveParameters(const Circuit &circuit, const Diode &diode) {
    return ResolveDiodeParameters(circuit, diode);
}

/**
 * @brief   Resolves the parameters a BJT part simulates with: its own, or its library `.model` parsed for Nodalys.
 * @param[in] circuit  Circuit that carries the library model the part names, when it names one.
 * @param[in] bjt      NPN or PNP transistor part to resolve the parameters of.
 * @return  The resolved Gummel-Poon parameters, or the reason its library model cannot be simulated by Nodalys.
 */
std::expected<BJTParameters, std::string> ResolveParameters(const Circuit &circuit, const BJT &bjt) {
    return ResolveBJTParameters(circuit, bjt);
}

/**
 * @brief   Resolves the parameters a MOSFET part simulates with: its own, or its level-1 library `.model` parsed for
 *          Nodalys.
 * @param[in] circuit  Circuit that carries the library model the part names, when it names one.
 * @param[in] mosfet   NMOS or PMOS transistor part to resolve the parameters of.
 * @return  The resolved level-1 parameters, or an error when the model is missing, malformed, or not level 1.
 */
std::expected<MOSFETParameters, std::string> ResolveParameters(const Circuit &circuit, const MOSFET &mosfet) {
    return ResolveMOSFETParameters(circuit, mosfet);
}

/**
 * @brief   Resolves the parameters a JFET part simulates with: its own, or its Shichman-Hodges library `.model`
 *          parsed for Nodalys.
 * @param[in] circuit  Circuit that carries the library model the part names, when it names one.
 * @param[in] jfet     NJF or PJF transistor part to resolve the parameters of.
 * @return  The resolved parameters, or an error when the model is missing or malformed.
 */
std::expected<JFETParameters, std::string> ResolveParameters(const Circuit &circuit, const JFET &jfet) {
    return ResolveJFETParameters(circuit, jfet);
}

} // namespace Core
