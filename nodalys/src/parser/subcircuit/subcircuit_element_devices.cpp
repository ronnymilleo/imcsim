/**
 * @file    subcircuit_element_devices.cpp
 * @brief   Semiconductor element handlers for subcircuits kept as SPICE text.
 */

#include "parser/subcircuit/subcircuit_element_devices.h"

#include "parser/subcircuit/subcircuit_models.h"
#include "parser/syntax/element_arguments.h"
#include "text/text_case.h"
#include <cstddef>
#include <format>
#include <optional>
#include <string>

namespace Nodalys {

namespace {

using Result = std::expected<void, std::string>;

std::expected<double, std::string> ReadPositiveMultiplier(const TextScope &scope, const Arguments &arguments) {
    const auto found = arguments.Options.find("M");
    if (found == arguments.Options.end()) {
        return 1.0;
    }
    const auto value = scope.Evaluate(found->second);
    if (!value) {
        return std::unexpected(value.error());
    }
    if (*value <= 0.0) {
        return std::unexpected("the multiplier M must be positive");
    }
    return *value;
}

/**
 * @brief   Reads the area and parallel multiplier `M=` of a semiconductor line.
 */
std::expected<double, std::string>
ReadArea(const TextScope &scope, const Arguments &arguments, const std::size_t area_position) {
    if (const Result checked = CheckOptions(arguments, {"AREA", "M"}); !checked) {
        return std::unexpected(checked.error());
    }
    if (const Result counted = CheckPositionalCount(arguments, area_position + 1); !counted) {
        return std::unexpected(counted.error());
    }
    double area = 1.0;
    const auto option = arguments.Options.find("AREA");
    const std::optional<std::string> area_text =
        option != arguments.Options.end()
            ? std::optional(option->second)
            : (arguments.Positional.size() > area_position ? std::optional(arguments.Positional[area_position])
                                                           : std::nullopt);
    if (area_text) {
        const auto value = scope.Evaluate(*area_text);
        if (!value) {
            return std::unexpected(value.error());
        }
        area = *value;
    }
    const auto multiplier = ReadPositiveMultiplier(scope, arguments);
    if (!multiplier) {
        return std::unexpected(multiplier.error());
    }
    return area * *multiplier;
}

/**
 * @brief   Tells where the model of a bipolar transistor line is: the word after its three nodes, unless no model has
 *          that name and a word follows it, which makes it the substrate node and the next word the model.
 * @note    The line must have its three nodes and one word after them.
 */
std::size_t FindBjtModelIndex(const ElementLine &element) {
    constexpr std::size_t AFTER_NODES = FIRST_NODE_INDEX + 3;
    const bool is_substrate = element.Scope.FindModel(ToUpper(element.Tokens[AFTER_NODES])) == nullptr
                           && element.Tokens.size() > AFTER_NODES + 1;
    return is_substrate ? AFTER_NODES + 1 : AFTER_NODES;
}

Result AddVdmosInstance(const ElementLine &element, const TextModel &model, const Arguments &arguments) {
    if (const Result checked = CheckOptions(arguments, {"M"}); !checked) {
        return checked;
    }
    const auto multiplier = ReadPositiveMultiplier(element.Scope, arguments);
    if (!multiplier) {
        return std::unexpected(multiplier.error());
    }
    VdmosParameters parameters = UseModelParameters(element.Scope.GetContext(), model, BuildVdmosParameters);
    ScaleVdmosParameters(parameters, *multiplier);
    element.GetBuilder().AddVdmos(element.Name,
                                  element.ResolveNode(0),
                                  element.ResolveNode(1),
                                  element.ResolveNode(2),
                                  model.Card.Kind == ParsedModel::ModelKind::VDMOS_P,
                                  parameters);
    return {};
}

Result AddLevel1MosfetInstance(const ElementLine &element, const TextModel &model, const Arguments &arguments) {
    if (const Result checked = CheckOptions(arguments, {"L", "W", "M"}); !checked) {
        return checked;
    }
    const auto multiplier = ReadPositiveMultiplier(element.Scope, arguments);
    if (!multiplier) {
        return std::unexpected(multiplier.error());
    }
    MosfetParameters parameters = UseModelParameters(element.Scope.GetContext(), model, BuildMosfetParameters);
    for (const auto &[key, text] : arguments.Options) {
        if (key == "M") {
            continue;
        }
        const auto value = element.Scope.Evaluate(text);
        if (!value) {
            return std::unexpected(value.error());
        }
        (key == "L" ? parameters.Length : parameters.Width) = *value;
    }
    ScaleMosfetParameters(parameters, *multiplier);
    element.GetBuilder().AddMosfet(element.Name,
                                   element.ResolveNode(0),
                                   element.ResolveNode(1),
                                   element.ResolveNode(2),
                                   model.Card.Kind != ParsedModel::ModelKind::MOSFET_PMOS,
                                   parameters);
    return {};
}

Result DispatchMosfetOrVdmos(const ElementLine &element, const TextModel &model, const Arguments &arguments) {
    if (model.Card.Kind == ParsedModel::ModelKind::VDMOS_N || model.Card.Kind == ParsedModel::ModelKind::VDMOS_P) {
        return AddVdmosInstance(element, model, arguments);
    }
    return AddLevel1MosfetInstance(element, model, arguments);
}

} // namespace

/**
 * @brief   Adds a diode (`D`) line inside a subcircuit expansion.
 * @param[in] element  Parsed element line within its subcircuit scope.
 * @return  Nothing on success, or a diagnostic error string.
 */
Result AddDiodeLine(const ElementLine &element) {
    constexpr std::size_t NODES = 2;
    if (const Result nodes = CheckNodeCount(element, NODES + 1); !nodes) {
        return nodes;
    }
    const auto model =
        UseTextModel(element.Scope, element.Tokens[FIRST_NODE_INDEX + NODES], {ParsedModel::ModelKind::DIODE});
    if (!model) {
        return std::unexpected(model.error());
    }
    const auto area = ReadArea(element.Scope, SplitArguments(element.Tokens, FIRST_NODE_INDEX + NODES + 1), 0);
    if (!area) {
        return std::unexpected(area.error());
    }
    const DiodeParameters parameters = UseModelParameters(element.Scope.GetContext(), **model, BuildDiodeParameters);
    element.GetBuilder().AddDiode(element.Name, element.ResolveNode(0), element.ResolveNode(1), parameters, *area);
    return {};
}

/**
 * @brief   Adds a bipolar junction transistor (`Q`) line inside a subcircuit expansion.
 * @param[in] element  Parsed element line within its subcircuit scope.
 * @return  Nothing on success, or a diagnostic error string.
 */
Result AddBjtLine(const ElementLine &element) {
    constexpr std::size_t NODES = 3;
    if (const Result nodes = CheckNodeCount(element, NODES + 1); !nodes) {
        return nodes;
    }
    const std::size_t model_index = FindBjtModelIndex(element);
    const auto model = UseTextModel(element.Scope,
                                    element.Tokens[model_index],
                                    {ParsedModel::ModelKind::BJT_NPN, ParsedModel::ModelKind::BJT_PNP});
    if (!model) {
        return std::unexpected(model.error());
    }
    const auto area = ReadArea(element.Scope, SplitArguments(element.Tokens, model_index + 1), 0);
    if (!area) {
        return std::unexpected(area.error());
    }
    const BjtParameters parameters = UseModelParameters(element.Scope.GetContext(), **model, BuildBjtParameters);
    element.GetBuilder().AddBjt(element.Name,
                                element.ResolveNode(0),
                                element.ResolveNode(1),
                                element.ResolveNode(2),
                                (*model)->Card.Kind != ParsedModel::ModelKind::BJT_PNP,
                                parameters,
                                *area);
    return {};
}

/**
 * @brief   Adds a JFET (`J`) line inside a subcircuit expansion.
 * @param[in] element  Parsed element line within its subcircuit scope.
 * @return  Nothing on success, or a diagnostic error string.
 */
Result AddJfetLine(const ElementLine &element) {
    constexpr std::size_t NODES = 3;
    if (const Result nodes = CheckNodeCount(element, NODES + 1); !nodes) {
        return nodes;
    }
    const auto model = UseTextModel(element.Scope,
                                    element.Tokens[FIRST_NODE_INDEX + NODES],
                                    {ParsedModel::ModelKind::JFET_N, ParsedModel::ModelKind::JFET_P});
    if (!model) {
        return std::unexpected(model.error());
    }
    const auto area = ReadArea(element.Scope, SplitArguments(element.Tokens, FIRST_NODE_INDEX + NODES + 1), 0);
    if (!area) {
        return std::unexpected(area.error());
    }
    const JfetParameters parameters = UseModelParameters(element.Scope.GetContext(), **model, BuildJfetParameters);
    element.GetBuilder().AddJfet(element.Name,
                                 element.ResolveNode(0),
                                 element.ResolveNode(1),
                                 element.ResolveNode(2),
                                 (*model)->Card.Kind == ParsedModel::ModelKind::JFET_P,
                                 parameters,
                                 *area);
    return {};
}

/**
 * @brief   Adds a MESFET (`Z`) line inside a subcircuit expansion.
 * @param[in] element  Parsed element line within its subcircuit scope.
 * @return  Nothing on success, or a diagnostic error string.
 */
Result AddMesfetLine(const ElementLine &element) {
    constexpr std::size_t NODES = 3;
    if (const Result nodes = CheckNodeCount(element, NODES + 1); !nodes) {
        return nodes;
    }
    const auto model = UseTextModel(element.Scope,
                                    element.Tokens[FIRST_NODE_INDEX + NODES],
                                    {ParsedModel::ModelKind::MESFET_N, ParsedModel::ModelKind::MESFET_P});
    if (!model) {
        return std::unexpected(model.error());
    }
    const auto area = ReadArea(element.Scope, SplitArguments(element.Tokens, FIRST_NODE_INDEX + NODES + 1), 0);
    if (!area) {
        return std::unexpected(area.error());
    }
    const MesfetParameters parameters = UseModelParameters(element.Scope.GetContext(), **model, BuildMesfetParameters);
    element.GetBuilder().AddMesfet(element.Name,
                                   element.ResolveNode(0),
                                   element.ResolveNode(1),
                                   element.ResolveNode(2),
                                   (*model)->Card.Kind == ParsedModel::ModelKind::MESFET_P,
                                   parameters,
                                   *area);
    return {};
}

/**
 * @brief   Adds a MOSFET (`M`, level 1 or VDMOS) line inside a subcircuit expansion.
 * @param[in] element  Parsed element line within its subcircuit scope.
 * @return  Nothing on success, or a diagnostic error string.
 */
Result AddMosfetLine(const ElementLine &element) {
    std::size_t positional_after_name = 0;
    while (FIRST_NODE_INDEX + positional_after_name < element.Tokens.size()
           && element.Tokens[FIRST_NODE_INDEX + positional_after_name].find('=') == std::string::npos) {
        ++positional_after_name;
    }
    const std::size_t nodes = (positional_after_name == 4) ? 3 : 4;
    if (const Result checked_nodes = CheckNodeCount(element, nodes + 1); !checked_nodes) {
        return checked_nodes;
    }
    const auto model = (nodes == 3) ? UseTextModel(element.Scope,
                                                   element.Tokens[FIRST_NODE_INDEX + nodes],
                                                   {ParsedModel::ModelKind::VDMOS_N, ParsedModel::ModelKind::VDMOS_P})
                                    : UseTextModel(element.Scope,
                                                   element.Tokens[FIRST_NODE_INDEX + nodes],
                                                   {ParsedModel::ModelKind::MOSFET_NMOS,
                                                    ParsedModel::ModelKind::MOSFET_PMOS,
                                                    ParsedModel::ModelKind::VDMOS_N,
                                                    ParsedModel::ModelKind::VDMOS_P});
    if (!model) {
        return std::unexpected(model.error());
    }
    const Arguments arguments = SplitArguments(element.Tokens, FIRST_NODE_INDEX + nodes + 1);
    if (const Result counted = CheckPositionalCount(arguments, 0); !counted) {
        return counted;
    }
    return DispatchMosfetOrVdmos(element, **model, arguments);
}

} // namespace Nodalys
