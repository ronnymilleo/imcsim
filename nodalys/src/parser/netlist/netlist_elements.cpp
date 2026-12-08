/**
 * @file    netlist_elements.cpp
 * @brief   Reads the element lines of a netlist, such as R1 or Q2, into the circuit being built.
 */

#include "parser/netlist/netlist_elements.h"

#include "parser/netlist/netlist_element_devices.h"
#include "parser/netlist/netlist_element_sources.h"
#include "parser/subcircuit/subcircuit_lines.h"
#include "parser/syntax/element_arguments.h"
#include "parser/syntax/spice_text.h"
#include "parser/syntax/touchstone_parser.h"
#include "parser/syntax/transfer_function_parser.h"
#include "text/spice_number.h"
#include "text/text_case.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <sstream>
#include <string_view>

namespace Nodalys {

namespace {

/// Prefix of the option token that selects a Touchstone S-parameter block on an `S` element line.
constexpr std::string_view TOUCHSTONE_FILE_PREFIX = "FILE=";

/// Where the nodes of an element start, after its name.
constexpr std::size_t FIRST_NODE = 1;

using ElementResult = std::expected<void, std::string>;

/**
 * @struct  ElementReader
 * @brief   What the engine knows of the elements of one letter: how to list the nodes of a line before they are
 *          numbered, and how to read it.
 */
struct ElementReader {
    char Letter;
    std::vector<std::string> (*ListNodes)(const DeckLine &);
    ElementResult (*Read)(DeckContext &, const DeckLine &);
};

/**
 * @struct  TwoTerminalValue
 * @brief   The nodes and the value of a resistor, capacitor or inductor line, "<name> <n1> <n2> <value> ...".
 */
struct TwoTerminalValue {
    NodeId First;
    NodeId Second;
    double Value;
};

// Passive parts

std::expected<TwoTerminalValue, std::string>
ReadTwoTerminalValue(const DeckContext &context, const DeckLine &line, const std::string_view kind) {
    constexpr std::size_t VALUE_INDEX = 3;
    const std::vector<std::string> &tokens = line.Tokens;
    if (tokens.size() <= VALUE_INDEX) {
        return std::unexpected(std::format("Malformed {}: '{}'", kind, line.Text));
    }
    const std::optional<double> value = ParseSpiceNumber(tokens[VALUE_INDEX]);
    if (!value) {
        return std::unexpected(std::format("Invalid {} value '{}'", kind, tokens[VALUE_INDEX]));
    }
    return TwoTerminalValue{.First = context.Nodes.Resolve(tokens[1]),
                            .Second = context.Nodes.Resolve(tokens[2]),
                            .Value = *value};
}

ElementResult ReadResistor(DeckContext &context, const DeckLine &line) {
    const auto part = ReadTwoTerminalValue(context, line, "resistor");
    if (!part) {
        return std::unexpected(part.error());
    }
    context.Builder.AddResistor(line.Tokens.front(), part->First, part->Second, part->Value);
    return {};
}

/**
 * @brief   C<name> <n1> <n2> <value> [IC=<volts>].
 */
ElementResult ReadCapacitor(DeckContext &context, const DeckLine &line) {
    const auto part = ReadTwoTerminalValue(context, line, "capacitor");
    if (!part) {
        return std::unexpected(part.error());
    }
    context.Builder.AddCapacitor(line.Tokens.front(),
                                 part->First,
                                 part->Second,
                                 part->Value,
                                 FindElementOptionValue(line.Tokens, 4, "IC").value_or(0.0));
    return {};
}

/**
 * @brief   L<name> <n1> <n2> <value> [IC=<amps>].
 */
ElementResult ReadInductor(DeckContext &context, const DeckLine &line) {
    const auto part = ReadTwoTerminalValue(context, line, "inductor");
    if (!part) {
        return std::unexpected(part.error());
    }
    context.Builder.AddInductor(line.Tokens.front(),
                                part->First,
                                part->Second,
                                part->Value,
                                FindElementOptionValue(line.Tokens, 4, "IC").value_or(0.0));
    return {};
}

/**
 * @brief   K<name> <L1> <L2> [<L3> ...] <k>.
 */
ElementResult ReadMutualInductance(DeckContext &context, const DeckLine &line) {
    constexpr std::size_t MIN_TOKENS = 4;
    const std::vector<std::string> &tokens = line.Tokens;
    if (tokens.size() < MIN_TOKENS) {
        return std::unexpected(std::format("Malformed mutual inductance: '{}'", line.Text));
    }
    const std::optional<double> coupling_k = ParseSpiceNumber(tokens.back());
    if (!coupling_k) {
        return std::unexpected(std::format("Invalid mutual inductance coupling value '{}'", tokens.back()));
    }
    std::vector<std::string> inductors(tokens.begin() + 1, tokens.end() - 1);
    context.Builder.AddMutualInductance(tokens.front(), std::move(inductors), *coupling_k);
    return {};
}

/**
 * @brief   T<name> <p1+> <p1-> <p2+> <p2-> Z0=<ohms> (TD=<sec> | F=<hz> [NL=<wavelengths>])
 *          [RDC=<ohms>] [RSKIN=<ohms>] [GDC=<siemens>] [TAND=<val>] [FREF=<hz>].
 */
ElementResult ReadTransmissionLine(DeckContext &context, const DeckLine &line) {
    constexpr std::size_t OPTION_START = 5;
    const std::vector<std::string> &tokens = line.Tokens;
    if (tokens.size() < OPTION_START) {
        return std::unexpected(std::format("Malformed transmission line: '{}'", line.Text));
    }
    const Arguments args = SplitArguments(tokens, OPTION_START);
    if (!args.Positional.empty()) {
        return std::unexpected(
            std::format("Unexpected argument '{}' on transmission line '{}'", args.Positional.front(), tokens.front()));
    }
    const auto params = ParseTransmissionLineOptions(
        args,
        [&](const std::string_view key, const std::string_view text) -> std::expected<double, std::string> {
            const std::optional<double> val = ParseSpiceNumber(text);
            if (!val) {
                return std::unexpected(std::format("invalid {} value '{}'", key, text));
            }
            return *val;
        });
    if (!params) {
        return std::unexpected(std::format("{}: {}", tokens.front(), params.error()));
    }
    context.Builder.AddTransmissionLine(tokens.front(),
                                        context.Nodes.Resolve(tokens[1]),
                                        context.Nodes.Resolve(tokens[2]),
                                        context.Nodes.Resolve(tokens[3]),
                                        context.Nodes.Resolve(tokens[4]),
                                        *params);
    return {};
}

std::optional<std::size_t> FindFileOptionIndex(const std::vector<std::string> &tokens) {
    for (std::size_t index = FIRST_NODE; index < tokens.size(); ++index) {
        if (ToUpper(tokens[index]).starts_with(TOUCHSTONE_FILE_PREFIX)) {
            return index;
        }
    }
    return std::nullopt;
}

std::string ExtractTouchstonePath(const std::string_view token) {
    std::string_view value = TrimSpaces(token.substr(TOUCHSTONE_FILE_PREFIX.size()));
    if (value.size() >= 2
        && ((value.front() == '"' && value.back() == '"') || (value.front() == '\'' && value.back() == '\''))) {
        value = value.substr(1, value.size() - 2);
    }
    return std::string(value);
}

std::expected<std::string, std::string> ReadTouchstoneFile(const std::filesystem::path &path,
                                                           const std::string_view name) {
    std::ifstream file(path, std::ios::in | std::ios::binary);
    if (!file) {
        return std::unexpected(std::format("{}: cannot open Touchstone file '{}'", name, path.string()));
    }
    std::ostringstream contents;
    contents << file.rdbuf();
    if (file.bad()) {
        return std::unexpected(std::format("{}: failed while reading Touchstone file '{}'", name, path.string()));
    }
    return contents.str();
}

std::expected<SParameterBlockParameters, std::string> LoadTouchstoneParameters(const DeckContext &context,
                                                                               const std::string_view name,
                                                                               const std::string_view raw_path,
                                                                               const int port_count) {
    if (raw_path.empty()) {
        return std::unexpected(std::format("{}: FILE= path is empty", name));
    }
    const std::optional<int> file_ports = GetTouchstoneFilePortCount(raw_path);
    if (!file_ports) {
        return std::unexpected(std::format("{}: '{}' must have a .sNp Touchstone extension", name, raw_path));
    }
    if (*file_ports != port_count) {
        return std::unexpected(std::format("{}: '{}' is a {}-port Touchstone file, but {} port node(s) were given",
                                           name,
                                           raw_path,
                                           *file_ports,
                                           port_count));
    }
    std::filesystem::path resolved_path(raw_path);
    if (resolved_path.is_relative() && !context.BaseDirectory.empty()) {
        resolved_path = context.BaseDirectory / resolved_path;
    }
    const std::expected<std::string, std::string> text = ReadTouchstoneFile(resolved_path, name);
    if (!text) {
        return std::unexpected(text.error());
    }
    std::expected<SParameterBlockParameters, std::string> params = ParseTouchstone(*text, *file_ports);
    if (!params) {
        return std::unexpected(std::format("{}: {}: {}", name, raw_path, params.error()));
    }
    return params;
}

/**
 * @brief   S<name> <p1> [<p2> ... <pN>] <ref> FILE=<path>.
 */
ElementResult ReadSParameterBlock(DeckContext &context, const DeckLine &line, const std::size_t file_index) {
    const std::vector<std::string> &tokens = line.Tokens;
    if (file_index + 1 < tokens.size()) {
        return std::unexpected(
            std::format("Unexpected argument '{}' on S-parameter block '{}'", tokens[file_index + 1], tokens.front()));
    }
    if (file_index < FIRST_NODE + 2) {
        return std::unexpected(std::format("Malformed S-parameter block: '{}'", line.Text));
    }
    const int port_count = static_cast<int>(file_index - FIRST_NODE - 1);
    std::expected<SParameterBlockParameters, std::string> params =
        LoadTouchstoneParameters(context, tokens.front(), ExtractTouchstonePath(tokens[file_index]), port_count);
    if (!params) {
        return std::unexpected(params.error());
    }
    std::vector<NodeId> port_nodes;
    port_nodes.reserve(static_cast<std::size_t>(port_count));
    for (std::size_t index = FIRST_NODE; index < file_index - 1; ++index) {
        port_nodes.push_back(context.Nodes.Resolve(tokens[index]));
    }
    const NodeId ref_node = context.Nodes.Resolve(tokens[file_index - 1]);
    context.Builder.AddSParameterBlock(tokens.front(), std::move(port_nodes), ref_node, std::move(*params));
    return {};
}

ElementResult ReadSwitchOrSParameter(DeckContext &context, const DeckLine &line) {
    if (const std::optional<std::size_t> file_index = FindFileOptionIndex(line.Tokens)) {
        return ReadSParameterBlock(context, line, *file_index);
    }
    return ReadSwitch(context, line);
}

/**
 * @brief   X lines are placed before the other lines are read, since the directives may name their nodes.
 */
ElementResult SkipInstance(DeckContext & /*context*/, const DeckLine & /*line*/) {
    return {};
}

// Nodes of each kind of element

/**
 * @brief   The first count node tokens of a line, or none when the line is too short to have them.
 */
std::vector<std::string> ListFirstNodes(const std::vector<std::string> &tokens, const std::size_t count) {
    if (tokens.size() <= count) {
        return {};
    }
    return {tokens.begin() + FIRST_NODE, tokens.begin() + static_cast<std::ptrdiff_t>(FIRST_NODE + count)};
}

std::vector<std::string> ListTwoNodes(const DeckLine &line) {
    return ListFirstNodes(line.Tokens, 2);
}

std::vector<std::string> ListThreeNodes(const DeckLine &line) {
    return ListFirstNodes(line.Tokens, 3);
}

std::vector<std::string> ListFourNodes(const DeckLine &line) {
    return ListFirstNodes(line.Tokens, 4);
}

std::vector<std::string> ListControlledNodes(const DeckLine &line) {
    if (line.Tokens.size() > 3 && ToUpper(line.Tokens[3]).starts_with("LAPLACE")) {
        return ListLaplaceElementNodes(line.Text);
    }
    return ListFourNodes(line);
}

std::vector<std::string> ListNoNodes(const DeckLine & /*line*/) {
    return {};
}

std::vector<std::string> ListSwitchOrSParameterNodes(const DeckLine &line) {
    if (const std::optional<std::size_t> file_index = FindFileOptionIndex(line.Tokens)) {
        return {line.Tokens.begin() + FIRST_NODE, line.Tokens.begin() + static_cast<std::ptrdiff_t>(*file_index)};
    }
    return ListFourNodes(line);
}

std::vector<std::string> ListInstanceNodes(const DeckLine &line) {
    const std::optional<InstanceLine> instance = SplitInstanceLine(line.Tokens);
    return instance ? instance->NodeNames : std::vector<std::string>{};
}

/**
 * @brief   The reader of the elements of a line, by the letter of its name.
 * @return  The reader, or null for a letter the engine has no element for.
 */
const ElementReader *FindElementReader(const DeckLine &line) {
    static constexpr auto ELEMENT_READERS = std::to_array<ElementReader>({
        {'R', ListTwoNodes, ReadResistor},
        {'C', ListTwoNodes, ReadCapacitor},
        {'L', ListTwoNodes, ReadInductor},
        {'K', ListNoNodes, ReadMutualInductance},
        {'V', ListTwoNodes, ReadSource},
        {'I', ListTwoNodes, ReadSource},
        {'P', ListTwoNodes, ReadPort},
        {'E', ListControlledNodes, ReadVcvs},
        {'G', ListControlledNodes, ReadVccs},
        {'H', ListTwoNodes, ReadCcvs},
        {'F', ListTwoNodes, ReadCccs},
        {'B', ListBehavioralNodes, ReadBehavioral},
        {'D', ListTwoNodes, ReadDiode},
        {'J', ListThreeNodes, ReadJfet},
        {'Q', ListThreeNodes, ReadBjt},
        {'M', ListMosfetNodes, ReadMosfet},
        {'S', ListSwitchOrSParameterNodes, ReadSwitchOrSParameter},
        {'T', ListFourNodes, ReadTransmissionLine},
        {'U', ListGateNodes, ReadLogicGate},
        {'X', ListInstanceNodes, SkipInstance},
        {'Z', ListThreeNodes, ReadMesfet},
    });
    const auto reader =
        std::ranges::find(ELEMENT_READERS, GetElementLetter(line.Tokens.front()), &ElementReader::Letter);
    return reader == ELEMENT_READERS.end() ? nullptr : &*reader;
}

} // namespace

/**
 * @brief   The nodes an element line names, before the nodes are numbered.
 * @param[in] line  An element line.
 * @return  Its nodes as written; none for a kind of element the engine does not read.
 */
std::vector<std::string> ListElementNodes(const DeckLine &line) {
    const ElementReader *reader = FindElementReader(line);
    return reader == nullptr ? std::vector<std::string>{} : reader->ListNodes(line);
}

/**
 * @brief   Reads one element line into the circuit being built.
 * @param[in,out] context  The netlist being parsed.
 * @param[in]     line     A line that is not a directive.
 * @return  Nothing once read, also for a letter the engine has no element for, which is noted in the diagnostics;
 *          the reason the line cannot be read otherwise.
 */
std::expected<void, std::string> ReadElement(DeckContext &context, const DeckLine &line) {
    if (GetElementLetter(line.Tokens.front()) == '\0') {
        return {};
    }
    const ElementReader *reader = FindElementReader(line);
    if (reader == nullptr) {
        context.Result.Diagnostics.push_back({std::format("Ignored unrecognized device line: '{}'", line.Text)});
        return {};
    }
    return reader->Read(context, line);
}

} // namespace Nodalys
