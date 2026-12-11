/**
 * @file    subcircuit_elements.cpp
 * @brief   Adds one element line of a subcircuit kept as SPICE text to the circuit being built.
 */

#include "parser/subcircuit/subcircuit_elements.h"

#include "parser/subcircuit/subcircuit_element_devices.h"
#include "parser/subcircuit/subcircuit_element_sources.h"
#include "parser/subcircuit/subcircuit_models.h"
#include "parser/syntax/element_arguments.h"

#include <cctype>
#include <cmath>
#include <cstddef>
#include <format>
#include <functional>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Nodalys {

namespace {

using Result = std::expected<void, std::string>;

using Handler = Result (*)(const ElementLine &element);

/**
 * @brief   The value of a two-terminal element and its initial condition.
 */
struct PassiveValues {
    double Value = 0.0;
    double InitialCondition = 0.0;
    double Multiplier = 1.0;
};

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
 * @brief   The text of the value of a two-terminal element: its NAME=VALUE option, such as R=1k, or else the word after
 *          its nodes.
 */
std::optional<std::string> FindValueText(const Arguments &arguments, const std::string_view value_option) {
    if (const auto option = arguments.Options.find(std::string(value_option)); option != arguments.Options.end()) {
        return option->second;
    }
    if (!arguments.Positional.empty()) {
        return arguments.Positional.front();
    }
    return std::nullopt;
}

/**
 * @brief   Reads the value of a resistor, capacitor or inductor and, when the element has one, its initial condition.
 * @param[in] element  The element line.
 * @param[in] options  The options the element takes; the first is the one that may give its value, such as "R", and
 *                     an element that keeps an initial condition lists "IC" too.
 */
std::expected<PassiveValues, std::string> ReadPassive(const ElementLine &element,
                                                      const std::initializer_list<std::string_view> options) {
    if (const Result nodes = CheckNodeCount(element, 2); !nodes) {
        return std::unexpected(nodes.error());
    }
    const Arguments arguments = SplitArguments(element.Tokens, TWO_TERMINAL_VALUE_INDEX);
    if (const Result checked = CheckOptions(arguments, options); !checked) {
        return std::unexpected(checked.error());
    }
    if (const Result counted = CheckPositionalCount(arguments, 1); !counted) {
        return std::unexpected(counted.error());
    }
    const std::optional<std::string> text = FindValueText(arguments, *options.begin());
    if (!text) {
        return std::unexpected("it has no value");
    }
    PassiveValues values;
    const auto value = element.Scope.Evaluate(*text);
    if (!value) {
        return std::unexpected(value.error());
    }
    values.Value = *value;
    // CheckOptions has refused IC on an element that does not take it
    if (const auto initial = arguments.Options.find("IC"); initial != arguments.Options.end()) {
        const auto condition = element.Scope.Evaluate(initial->second);
        if (!condition) {
            return std::unexpected(condition.error());
        }
        values.InitialCondition = *condition;
    }
    const auto multiplier = ReadPositiveMultiplier(element.Scope, arguments);
    if (!multiplier) {
        return std::unexpected(multiplier.error());
    }
    values.Multiplier = *multiplier;
    return values;
}

Result AddResistorLine(const ElementLine &element) {
    const auto values = ReadPassive(element, {"R", "M"});
    if (!values) {
        return std::unexpected(values.error());
    }
    element.GetBuilder().AddResistor(element.Name,
                                     element.ResolveNode(0),
                                     element.ResolveNode(1),
                                     values->Value / values->Multiplier);
    return {};
}

/**
 * @brief   Adds the capacitor C or the inductor L, which take their value under their own letter and keep an initial
 *          condition.
 */
Result AddStorageLine(const ElementLine &element) {
    const std::string_view value_option(&element.Letter, 1);
    const auto values = ReadPassive(element, {value_option, "IC", "M"});
    if (!values) {
        return std::unexpected(values.error());
    }
    const bool is_capacitor = element.Letter == 'C';
    const double scaled_value = is_capacitor ? values->Value * values->Multiplier : values->Value / values->Multiplier;
    const auto add = is_capacitor ? &CircuitBuilder::AddCapacitor : &CircuitBuilder::AddInductor;
    std::invoke(add,
                element.GetBuilder(),
                element.Name,
                element.ResolveNode(0),
                element.ResolveNode(1),
                scaled_value,
                values->InitialCondition);
    return {};
}

Result AddMutualLine(const ElementLine &element) {
    constexpr std::size_t MIN_TOKENS = 4;
    if (element.Tokens.size() < MIN_TOKENS) {
        return std::unexpected("it is written K<name> <L1> <L2> [<L3> ...] <k>");
    }
    const auto coupling_k = element.Scope.Evaluate(element.Tokens.back());
    if (!coupling_k) {
        return std::unexpected(coupling_k.error());
    }
    if (!std::isfinite(*coupling_k) || std::fabs(*coupling_k) > 1.0) {
        return std::unexpected(std::format("coupling factor {} must be finite and satisfy |k| <= 1", *coupling_k));
    }
    std::vector<std::string> inductors;
    inductors.reserve(element.Tokens.size() - 2);
    for (std::size_t idx = 1; idx + 1 < element.Tokens.size(); ++idx) {
        if (element.Tokens[idx].find('=') != std::string::npos) {
            return std::unexpected(std::format("'{}' is not an inductor name", element.Tokens[idx]));
        }
        inductors.push_back(element.Scope.MakeName(element.Tokens[idx]));
    }
    element.GetBuilder().AddMutualInductance(element.Name, std::move(inductors), *coupling_k);
    return {};
}

Result AddSwitchLine(const ElementLine &element) {
    constexpr std::size_t NODES = 4;
    if (const Result nodes = CheckNodeCount(element, NODES + 1); !nodes) {
        return nodes;
    }
    const auto model =
        UseTextModel(element.Scope, element.Tokens[FIRST_NODE_INDEX + NODES], {ParsedModel::ModelKind::SWITCH});
    if (!model) {
        return std::unexpected(model.error());
    }
    if (element.Tokens.size() > FIRST_NODE_INDEX + NODES + 1) {
        return std::unexpected(std::format("'{}' is not understood here; the initial state of a switch is not "
                                           "simulated",
                                           element.Tokens[FIRST_NODE_INDEX + NODES + 1]));
    }
    const SwitchParameters parameters = UseModelParameters(element.Scope.GetContext(), **model, BuildSwitchParameters);
    element.GetBuilder().AddSwitch(element.Name,
                                   element.ResolveNode(0),
                                   element.ResolveNode(1),
                                   element.ResolveNode(2),
                                   element.ResolveNode(3),
                                   parameters);
    return {};
}

Result AddTransmissionLine(const ElementLine &element) {
    constexpr std::size_t NODES = 4;
    if (const Result nodes = CheckNodeCount(element, NODES); !nodes) {
        return nodes;
    }
    const Arguments arguments = SplitArguments(element.Tokens, FIRST_NODE_INDEX + NODES);
    if (const Result counted = CheckPositionalCount(arguments, 0); !counted) {
        return counted;
    }
    const auto parameters =
        ParseTransmissionLineOptions(arguments, [&](const std::string_view /*key*/, const std::string_view text) {
            return element.Scope.Evaluate(text);
        });
    if (!parameters) {
        return std::unexpected(parameters.error());
    }
    element.GetBuilder().AddTransmissionLine(element.Name,
                                             element.ResolveNode(0),
                                             element.ResolveNode(1),
                                             element.ResolveNode(2),
                                             element.ResolveNode(3),
                                             *parameters);
    return {};
}

/**
 * @brief   What an element letter that the engine has no device for stands for, to say it in the message.
 */
std::string_view DescribeUnsupportedLetter(const char letter) {
    switch (letter) {
    case 'O':
        return "a lossy transmission line";
    case 'U':
        return "a distributed RC line or a digital gate";
    case 'W':
        return "a current-controlled switch";
    case 'A':
        return "a code model";
    case 'P':
        return "a port";
    default:
        return "an element";
    }
}

/**
 * @brief   The handler of each element letter the engine can simulate inside a block kept as text.
 */
const std::map<char, Handler> &GetHandlers() {
    static const std::map<char, Handler> handlers{
        {'R', AddResistorLine},
        {'C', AddStorageLine},
        {'L', AddStorageLine},
        {'K', AddMutualLine},
        {'V', AddSourceLine},
        {'I', AddSourceLine},
        {'E', AddVoltageControlledLine},
        {'G', AddVoltageControlledLine},
        {'H', AddCurrentControlledLine},
        {'F', AddCurrentControlledLine},
        {'B', AddBehavioralLine},
        {'D', AddDiodeLine},
        {'J', AddJfetLine},
        {'Z', AddMesfetLine},
        {'Q', AddBjtLine},
        {'M', AddMosfetLine},
        {'S', AddSwitchLine},
        {'T', AddTransmissionLine},
    };
    return handlers;
}

} // namespace

/**
 * @brief   Adds one element line to the circuit: R, C, L, K, V, I, E, G, H, F, B, D, J, Z, Q, M, S or T.
 * @details Any other element letter, and any option the element has no use for, is refused with the reason, since a
 *          line dropped without a word would change the circuit without anyone knowing.
 * @param[in,out] scope   Scope the line is in, which leads to the builder of the expansion.
 * @param[in]     line    The logical line.
 * @param[in]     tokens  Tokens of the line, the first being the element name.
 * @return  Nothing when the element was added, or why the engine cannot simulate it.
 */
std::expected<void, std::string>
AddTextElement(TextScope &scope, const std::string_view line, const std::vector<std::string> &tokens) {
    const char letter = static_cast<char>(std::toupper(static_cast<unsigned char>(tokens[0].front())));
    const auto handler = GetHandlers().find(letter);
    if (handler == GetHandlers().end()) {
        return std::unexpected(std::format("elements that start with {} ({}) are not simulated by Nodalys",
                                           letter,
                                           DescribeUnsupportedLetter(letter)));
    }
    return handler->second(ElementLine{.Scope = scope,
                                       .Text = line,
                                       .Tokens = tokens,
                                       .Letter = letter,
                                       .Name = scope.MakeName(tokens[0])});
}

} // namespace Nodalys
