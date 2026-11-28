/**
 * @file    netlist_directive_sources.cpp
 * @brief   Source-lookup helpers used by SPICE `.pz` and `.sens ... ac` directives.
 */

#include "parser/netlist/netlist_directive_sources.h"

#include "parser/syntax/spice_text.h"
#include "text/spice_number.h"
#include "text/text_case.h"
#include <cctype>
#include <cstddef>
#include <format>

namespace Nodalys {

namespace {

/**
 * @brief   Lists top-level independent sources carrying a non-zero `AC` magnitude.
 */
std::vector<std::string> FindAcSources(const std::vector<DeckLine> &circuit_lines) {
    constexpr std::size_t FIRST_AFTER_NODES = 3;
    std::vector<std::string> names;
    for (const DeckLine &line : circuit_lines) {
        const std::vector<std::string> &tokens = line.Tokens;
        const char kind = GetElementLetter(tokens.front());
        if (tokens.size() < FIRST_AFTER_NODES || (kind != 'V' && kind != 'I')) {
            continue;
        }
        for (std::size_t index = FIRST_AFTER_NODES; index + 1 < tokens.size(); ++index) {
            if (ToUpper(tokens[index]) == "AC") {
                if (ParseSpiceNumber(tokens[index + 1]).value_or(1.0) != 0.0) {
                    names.push_back(tokens.front());
                }
                break;
            }
        }
    }
    return names;
}

} // namespace

/**
 * @brief   Finds the unique top-level independent source with a non-zero AC magnitude for `.sens ... ac`.
 * @param[in] circuit_lines  Parsed circuit element lines.
 * @return  Source name on success, or a diagnostic error when zero or multiple AC sources exist.
 */
std::expected<std::string, std::string> FindAcSensitivityInput(const std::vector<DeckLine> &circuit_lines) {
    const std::vector<std::string> sources = FindAcSources(circuit_lines);
    if (sources.empty()) {
        return std::unexpected("No source has an AC magnitude, so .sens ac has no input; give one source 'AC 1'");
    }
    if (sources.size() > 1) {
        std::string names;
        for (const std::string &name : sources) {
            names += (names.empty() ? "" : ", ") + name;
        }
        return std::unexpected(std::format("More than one source has an AC magnitude ({}), so .sens ac cannot tell "
                                           "its input; leave AC on one source only",
                                           names));
    }
    return sources.front();
}

/**
 * @brief   Finds an independent source connected between `positive` and `negative` (in either polarity) for `.pz`.
 * @param[in] context   Parsed deck context holding top-level lines and expanded subcircuit sources.
 * @param[in] positive  First node token.
 * @param[in] negative  Second node token.
 * @return  Source name when found, or empty.
 */
std::optional<std::string>
FindSourceBetween(const DeckContext &context, const std::string &positive, const std::string &negative) {
    for (const DeckLine &line : context.Lines.CircuitLines) {
        const std::vector<std::string> &tokens = line.Tokens;
        const char kind = static_cast<char>(std::toupper(static_cast<unsigned char>(tokens.front().front())));
        const bool is_source = tokens.size() >= 3 && (kind == 'V' || kind == 'I');
        if (is_source
            && ((tokens[1] == positive && tokens[2] == negative) || (tokens[1] == negative && tokens[2] == positive))) {
            return tokens.front();
        }
    }
    const NodeId positive_node = context.Nodes.Resolve(positive);
    const NodeId negative_node = context.Nodes.Resolve(negative);
    for (const BlockSource &source : context.BlockSources) {
        if ((source.Positive == positive_node && source.Negative == negative_node)
            || (source.Positive == negative_node && source.Negative == positive_node)) {
            return source.Name;
        }
    }
    return std::nullopt;
}

} // namespace Nodalys
