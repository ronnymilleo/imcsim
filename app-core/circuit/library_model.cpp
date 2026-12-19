/**
 * @file    library_model.cpp
 * @brief   A .model line from a vendor's library, kept as text, which diodes and transistors can use by name.
 */

#include "circuit/library_model.h"

#include "circuit/components/bjt.h"
#include "circuit/components/diode.h"
#include "circuit/components/jfet.h"
#include "circuit/components/mosfet.h"
#include "spice/spice_text.h"
#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <utility>

namespace Core {

namespace {

struct KindName {
    std::string_view SpiceType;
    ComponentType Kind;
};

/// The SPICE model types a part of imcsim can use; switches and other primitives without a part stay out.
constexpr auto KINDS = std::to_array<KindName>({{"d", ComponentType::DIODE},
                                                {"npn", ComponentType::NPN},
                                                {"pnp", ComponentType::PNP},
                                                {"nmos", ComponentType::NMOS},
                                                {"pmos", ComponentType::PMOS},
                                                {"njf", ComponentType::NJF},
                                                {"pjf", ComponentType::PJF}});

struct ModelHeader {
    std::size_t NameStart = 0;
    std::size_t NameLength = 0;
    std::string Type;
    std::size_t AfterTypePosition = 0;
};

/// Prefix of the netlist name of a library model, which no ready model starts with.
constexpr std::string_view SPICE_NAME_PREFIX = "LIB_";

bool IsSpace(const char character) {
    return std::isspace(static_cast<unsigned char>(character)) != 0;
}

/**
 * @brief   Where the name of a .model statement starts and how long it is, or no value when the text is not one.
 */
std::optional<std::pair<std::size_t, std::size_t>> FindName(const std::string_view text) {
    std::size_t position = 0;
    while (position < text.size() && IsSpace(text[position])) {
        ++position;
    }
    const std::string_view keyword = ".model";
    if (ToLower(text.substr(position, keyword.size())) != keyword) {
        return std::nullopt;
    }
    position += keyword.size();
    if (position >= text.size() || !IsSpace(text[position])) {
        return std::nullopt;
    }
    while (position < text.size() && IsSpace(text[position])) {
        ++position;
    }
    const std::size_t start = position;
    while (position < text.size() && !IsSpace(text[position]) && text[position] != '(') {
        ++position;
    }
    if (position == start) {
        return std::nullopt;
    }
    return std::pair{start, position - start};
}

/**
 * @brief   Reads the model name position, lowercase type token, and trailing parameter offset of a .model statement.
 */
std::optional<ModelHeader> ReadModelHeader(const std::string_view text) {
    const auto name = FindName(text);
    if (!name) {
        return std::nullopt;
    }
    std::size_t position = name->first + name->second;
    while (position < text.size() && (IsSpace(text[position]) || text[position] == '+')) {
        ++position;
    }
    const std::size_t type_start = position;
    while (position < text.size() && std::isalpha(static_cast<unsigned char>(text[position])) != 0) {
        ++position;
    }
    if (position == type_start) {
        return std::nullopt;
    }
    return ModelHeader{.NameStart = name->first,
                       .NameLength = name->second,
                       .Type = ToLower(text.substr(type_start, position - type_start)),
                       .AfterTypePosition = position};
}

/**
 * @brief   Returns true when a VDMOS parameter list contains the bare PCHAN polarity flag.
 */
bool HasVdmosPchanFlag(const std::string_view after_type) {
    auto is_separator = [](const char ch) { return IsSpace(ch) || ch == '(' || ch == ')' || ch == ',' || ch == '+'; };
    std::size_t position = 0;
    while (position < after_type.size()) {
        while (position < after_type.size() && is_separator(after_type[position])) {
            ++position;
        }
        const std::size_t start = position;
        while (position < after_type.size() && !is_separator(after_type[position])) {
            ++position;
        }
        if (position > start && ToLower(after_type.substr(start, position - start)) == "pchan") {
            return true;
        }
    }
    return false;
}

} // namespace

/**
 * @brief   Reads a .model statement that a diode or a transistor can use.
 * @param[in] text  The statement, continuation lines included, such as ".model 2N3904 NPN(IS=6.734f BF=416.4 ...)".
 * @return  The model with its name, the family of parts it fits and the text as given; no value for any other text,
 *          or for a model type no part of imcsim takes, such as SW.
 */
std::optional<LibraryModel> ReadLibraryModel(const std::string_view text) {
    const std::optional<ModelHeader> header = ReadModelHeader(text);
    if (!header) {
        return std::nullopt;
    }
    ComponentType resolved_kind = ComponentType::DIODE;
    if (header->Type == "vdmos") {
        resolved_kind =
            HasVdmosPchanFlag(text.substr(header->AfterTypePosition)) ? ComponentType::PMOS : ComponentType::NMOS;
    } else {
        const auto found = std::ranges::find(KINDS, std::string_view(header->Type), &KindName::SpiceType);
        if (found == KINDS.end()) {
            return std::nullopt;
        }
        resolved_kind = found->Kind;
    }
    std::string model_text(text);
    if (!model_text.ends_with('\n')) {
        model_text += '\n';
    }
    return LibraryModel{.Name = std::string(text.substr(header->NameStart, header->NameLength)),
                        .Kind = resolved_kind,
                        .Text = std::move(model_text)};
}

/**
 * @brief   Tells whether a part can use a model of a family.
 * @param[in] part  Type of the part.
 * @param[in] kind  Family of the model, its LibraryModel::Kind.
 * @return  True for a diode model on any diode, LED or Zener, and for a transistor model on a transistor of its type.
 */
bool CanUseLibraryModel(const ComponentType part, const ComponentType kind) {
    if (kind == ComponentType::DIODE) {
        return IsDiode(part);
    }
    return (IsBJT(part) || IsMOSFET(part) || IsJFET(part)) && part == kind;
}

/**
 * @brief   Returns a readable name for the family of a model.
 * @param[in] kind  Family of the model, its LibraryModel::Kind.
 * @return  "diode", "NPN", "PNP", "NMOS", "PMOS", "NJF" or "PJF".
 */
const char *GetModelKindName(const ComponentType kind) {
    switch (kind) {
    case ComponentType::NPN:
        return "NPN";
    case ComponentType::PNP:
        return "PNP";
    case ComponentType::NMOS:
        return "NMOS";
    case ComponentType::PMOS:
        return "PMOS";
    case ComponentType::NJF:
        return "NJF";
    case ComponentType::PJF:
        return "PJF";
    case ComponentType::DIODE:
    default:
        return "diode";
    }
}

/**
 * @brief   Returns whether a library model uses the SPICE `VDMOS` model type rather than planar `NMOS`/`PMOS`.
 * @param[in] model  Library model to inspect.
 * @return  True when the model's `.model` statement specifies type `VDMOS` (case-insensitive).
 */
bool IsVdmosLibraryModel(const LibraryModel &model) {
    const std::optional<ModelHeader> header = ReadModelHeader(model.Text);
    return header.has_value() && header->Type == "vdmos";
}

/**
 * @brief   Returns the name a library model has in the netlist.
 * @param[in] name  Name of the model, as its library writes it.
 * @return  The name after a prefix that no ready model uses, such as "LIB_1N4148".
 */
std::string GetLibraryModelSpiceName(const std::string_view name) {
    return std::format("{}{}", SPICE_NAME_PREFIX, name);
}

/**
 * @brief   Writes a library model for the netlist.
 * @param[in] model  Model to write.
 * @return  Its text with the name it has in the netlist, GetLibraryModelSpiceName(), ending in a new line.
 */
std::string FormatLibraryModel(const LibraryModel &model) {
    return RenameLibraryModel(model, GetLibraryModelSpiceName(model.Name));
}

/**
 * @brief   Returns the text of a model under another name, as when a second model of the same name joins a schematic.
 * @param[in] model  Model to rename.
 * @param[in] name   New name.
 * @return  Its text with the name of its .model statement replaced; the text as it was when it has no name to replace.
 */
std::string RenameLibraryModel(const LibraryModel &model, const std::string_view name) {
    std::string text = model.Text;
    if (const auto found = FindName(text)) {
        text.replace(found->first, found->second, name);
    }
    return text;
}

} // namespace Core
