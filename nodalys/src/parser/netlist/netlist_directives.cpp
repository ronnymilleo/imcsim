/**
 * @file    netlist_directives.cpp
 * @brief   Reads the directives of a netlist, such as .tran and .options, into the analyses and settings it asks for.
 */

#include "parser/netlist/netlist_directives.h"

#include "parser/netlist/netlist_directive_settings.h"
#include "parser/netlist/netlist_directive_sources.h"
#include "text/spice_number.h"
#include "text/text_case.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <format>
#include <optional>
#include <string_view>
#include <utility>

namespace Nodalys {

namespace {

/**
 * @struct  DirectiveReader
 * @brief   The function that reads one directive, by its upper-case name.
 */
struct DirectiveReader {
    std::string_view Name;
    std::expected<void, std::string> (*Read)(DeckContext &, const DeckLine &);
};

/**
 * @brief   Reads what a .pz directive looks for: POL for the poles alone, ZER for the zeros alone, anything else both.
 */
void ReadPoleZeroKind(const std::string_view word, PoleZeroConfig &config) {
    const std::string upper = ToUpper(word);
    if (upper == "POL") {
        config.FindZeros = false;
    } else if (upper == "ZER") {
        config.FindPoles = false;
    }
}

// One function per analysis directive

std::expected<void, std::string> ReadOperatingPoint(DeckContext &context, const DeckLine & /*line*/) {
    context.Result.Analyses.push_back({AnalysisKind::OPERATING_POINT, std::monostate{}});
    return {};
}

/**
 * @brief   .tran <tstep> <tstop> [<tstart> [<tmax>]] [uic]; the start time is not used.
 */
std::expected<void, std::string> ReadTransient(DeckContext &context, const DeckLine &line) {
    const std::vector<std::string> &tokens = line.Tokens;
    if (tokens.size() < 3) {
        return std::unexpected(std::format("Malformed .tran directive: '{}'", line.Text));
    }
    TransientConfig config;
    config.TimeStep = ParseSpiceNumber(tokens[1]).value_or(0.0);
    config.StopTime = ParseSpiceNumber(tokens[2]).value_or(0.0);
    if (tokens.size() >= 5 && !ToUpper(tokens[3]).contains("UIC")) {
        config.MaxStep = ParseSpiceNumber(tokens[4]).value_or(config.TimeStep);
    }
    config.UseInitialConditions =
        std::ranges::any_of(tokens, [](const std::string &token) { return ToUpper(token) == "UIC"; });
    if (config.MaxStep <= 0.0) {
        config.MaxStep = config.TimeStep;
    }
    context.Result.Analyses.push_back({AnalysisKind::TRANSIENT, config});
    return {};
}

/**
 * @brief   .dc <source> <start> <stop> <step> [<source2> <start2> <stop2> <step2>].
 */
std::expected<void, std::string> ReadDcSweep(DeckContext &context, const DeckLine &line) {
    constexpr std::size_t TOKENS_WITH_STEPPED_SOURCE = 9;
    const std::vector<std::string> &tokens = line.Tokens;
    if (tokens.size() < 5) {
        return std::unexpected(std::format("Malformed .dc directive: '{}'", line.Text));
    }
    DcSweepConfig config;
    config.SweptSource = tokens[1];
    config.SweptStart = ParseSpiceNumber(tokens[2]).value_or(0.0);
    config.SweptStop = ParseSpiceNumber(tokens[3]).value_or(0.0);
    config.SweptStep = ParseSpiceNumber(tokens[4]).value_or(0.0);
    if (tokens.size() >= TOKENS_WITH_STEPPED_SOURCE) {
        config.SteppedSource = tokens[5];
        config.SteppedStart = ParseSpiceNumber(tokens[6]).value_or(0.0);
        config.SteppedStop = ParseSpiceNumber(tokens[7]).value_or(0.0);
        config.SteppedStep = ParseSpiceNumber(tokens[8]).value_or(0.0);
    }
    context.Result.Analyses.push_back({AnalysisKind::DC_SWEEP, config});
    return {};
}

/**
 * @brief   .ac [DEC|OCT|LIN] <np> <fstart> <fstop>.
 */
std::expected<void, std::string> ReadAcSweep(DeckContext &context, const DeckLine &line) {
    if (line.Tokens.size() < 4) {
        return std::unexpected(std::format("Malformed .ac directive: '{}'", line.Text));
    }
    const auto sweep = ReadFrequencySweep(line.Tokens, 1, false, ".ac", line.Text);
    if (!sweep) {
        return std::unexpected(sweep.error());
    }
    AcSweepConfig config;
    config.SweepType = sweep->Type;
    config.PointsPerDecade = sweep->Points;
    config.StartFrequency = sweep->StartFrequency;
    config.StopFrequency = sweep->StopFrequency;
    context.Result.Analyses.push_back({AnalysisKind::AC_SWEEP, config});
    return {};
}

/**
 * @brief   .tf <out_var> <in_src>.
 */
std::expected<void, std::string> ReadTransferFunction(DeckContext &context, const DeckLine &line) {
    if (line.Tokens.size() < 3) {
        return std::unexpected(std::format("Malformed .tf directive: '{}'", line.Text));
    }
    const OutputNodes output = ReadOutputNodes(line.Tokens[1]);
    TransferFunctionConfig config;
    config.OutputPositiveNode = context.Nodes.Resolve(output.Positive);
    config.OutputNegativeNode = context.Nodes.Resolve(output.Negative);
    config.InputSource = line.Tokens[2];
    context.Result.Analyses.push_back({AnalysisKind::TRANSFER_FUNCTION, config});
    return {};
}

/**
 * @brief   .noise <out_var> <in_src> [DEC|OCT|LIN] <np> <fstart> <fstop>.
 */
std::expected<void, std::string> ReadNoise(DeckContext &context, const DeckLine &line) {
    if (line.Tokens.size() < 6) {
        return std::unexpected(std::format("Malformed .noise directive: '{}'", line.Text));
    }
    const OutputNodes output = ReadOutputNodes(line.Tokens[1]);
    NoiseConfig config;
    config.OutputPositiveNode = context.Nodes.Resolve(output.Positive);
    config.OutputNegativeNode = context.Nodes.Resolve(output.Negative);
    config.InputSource = line.Tokens[2];
    const auto sweep = ReadFrequencySweep(line.Tokens, 3, false, ".noise", line.Text);
    if (!sweep) {
        return std::unexpected(sweep.error());
    }
    config.SweepType = sweep->Type;
    config.PointsPerDecade = sweep->Points;
    config.StartFrequency = sweep->StartFrequency;
    config.StopFrequency = sweep->StopFrequency;
    context.Result.Analyses.push_back({AnalysisKind::NOISE, config});
    return {};
}

/**
 * @brief   .sp [DEC|OCT|LIN] <np> <fstart> <fstop>; a number that cannot be read takes the default of the analysis.
 */
std::expected<void, std::string> ReadSParameters(DeckContext &context, const DeckLine &line) {
    constexpr double DEFAULT_POINTS = 10.0;
    constexpr double DEFAULT_START = 1e6;
    constexpr double DEFAULT_STOP = 1e9;
    const std::vector<std::string> &tokens = line.Tokens;
    if (tokens.size() < 4) {
        return std::unexpected(std::format("Malformed .sp directive: '{}'", line.Text));
    }
    SParameterConfig config;
    std::size_t first_number = 1;
    if (const std::optional<FrequencySweepType> type = FindSweepType(tokens[1])) {
        config.SweepType = *type;
        first_number = 2;
    }
    config.Points = static_cast<int>(ParseSpiceNumber(tokens[first_number]).value_or(DEFAULT_POINTS));
    config.StartFrequency = ParseSpiceNumber(tokens[first_number + 1]).value_or(DEFAULT_START);
    config.StopFrequency = ParseSpiceNumber(tokens[first_number + 2]).value_or(DEFAULT_STOP);
    context.Result.Analyses.push_back({AnalysisKind::S_PARAMETERS, config});
    return {};
}

/**
 * @brief   .pz <out_var> <in_src> [POL|ZER|PZ], or .pz <in_pos> <in_neg> <out_pos> <out_neg> [VOL|CUR] [POL|ZER|PZ],
 *          whose input is the source between the two input nodes.
 */
std::expected<void, std::string> ReadPoleZero(DeckContext &context, const DeckLine &line) {
    constexpr std::size_t TOKENS_WITH_NODES = 6;
    constexpr std::size_t KIND_AFTER_NODES = 6;
    constexpr std::size_t KIND_AFTER_SOURCE = 3;
    const std::vector<std::string> &tokens = line.Tokens;
    if (tokens.size() < 3) {
        return std::unexpected(std::format("Malformed .pz directive: '{}'", line.Text));
    }
    PoleZeroConfig config;
    std::size_t kind_token = KIND_AFTER_SOURCE;
    if (tokens.size() >= TOKENS_WITH_NODES) {
        config.OutputNode = context.Nodes.Resolve(tokens[3]);
        const std::optional<std::string> source = FindSourceBetween(context, tokens[1], tokens[2]);
        if (!source) {
            return std::unexpected(
                std::format("Could not find source between nodes '{}' and '{}' for .pz", tokens[1], tokens[2]));
        }
        config.InputSource = *source;
        kind_token = KIND_AFTER_NODES;
    } else {
        config.OutputNode = context.Nodes.Resolve(ReadOutputNodes(tokens[1]).Positive);
        config.InputSource = tokens[2];
    }
    if (tokens.size() > kind_token) {
        ReadPoleZeroKind(tokens[kind_token], config);
    }
    context.Result.Analyses.push_back({AnalysisKind::POLE_ZERO, config});
    return {};
}

/**
 * @brief   Reads the rest of ".sens <out_var> AC [DEC|OCT|LIN] <np> <fstart> <fstop>" after the output nodes, and
 *          picks the input source.
 */
std::expected<AcSensitivityConfig, std::string>
ReadAcSensitivity(const DeckContext &context, const DeckLine &line, const NodeId positive, const NodeId negative) {
    constexpr std::size_t TOKENS_WITH_SWEEP_TYPE = 7;
    constexpr std::size_t FIRST_SWEEP_TOKEN = 3;
    if (line.Tokens.size() != TOKENS_WITH_SWEEP_TYPE) {
        return std::unexpected("Malformed .sens ac directive, expected '.sens <out_var> ac dec|oct|lin <np> <fstart> "
                               "<fstop>'");
    }
    const auto sweep = ReadFrequencySweep(line.Tokens, FIRST_SWEEP_TOKEN, true, ".sens ac", line.Text);
    if (!sweep) {
        return std::unexpected(sweep.error());
    }
    if (positive == GROUND_NODE) {
        return std::unexpected("The output of .sens ac must have a node other than ground as its positive one");
    }
    if (positive == negative) {
        return std::unexpected("The two output nodes of .sens ac are the same node");
    }
    const std::expected<std::string, std::string> input = FindAcSensitivityInput(context.Lines.CircuitLines);
    if (!input) {
        return std::unexpected(input.error());
    }
    AcSensitivityConfig config;
    config.SweepType = sweep->Type;
    config.PointsPerDecade = sweep->Points;
    config.StartFrequency = sweep->StartFrequency;
    config.StopFrequency = sweep->StopFrequency;
    config.OutputPositiveNode = positive;
    config.OutputNegativeNode = negative;
    config.InputSource = *input;
    return config;
}

/**
 * @brief   .sens <out_var>, for the DC sensitivity, or .sens <out_var> AC ..., for the AC one.
 */
std::expected<void, std::string> ReadSensitivity(DeckContext &context, const DeckLine &line) {
    const std::vector<std::string> &tokens = line.Tokens;
    if (tokens.size() < 2) {
        return std::unexpected(std::format("Malformed .sens directive: '{}'", line.Text));
    }
    const OutputNodes output = ReadOutputNodes(tokens[1]);
    const NodeId positive = context.Nodes.Resolve(output.Positive);
    const NodeId negative = context.Nodes.Resolve(output.Negative);
    if (tokens.size() < 3 || ToUpper(tokens[2]) != "AC") {
        SensitivityConfig config;
        config.OutputPositiveNode = positive;
        config.OutputNegativeNode = negative;
        context.Result.Analyses.push_back({AnalysisKind::SENSITIVITY, config});
        return {};
    }
    const auto config = ReadAcSensitivity(context, line, positive, negative);
    if (!config) {
        return std::unexpected(std::format("{}: '{}'", config.error(), line.Text));
    }
    context.Result.Analyses.push_back({AnalysisKind::AC_SENSITIVITY, *config});
    return {};
}

/**
 * @brief   .hb <f0> <harmonics> [samples=<M>].
 */
std::expected<void, std::string> ReadHarmonicBalance(DeckContext &context, const DeckLine &line) {
    constexpr std::string_view SAMPLES_KEY = "SAMPLES=";
    constexpr std::size_t FIRST_OPTION = 3;
    const std::vector<std::string> &tokens = line.Tokens;
    if (tokens.size() < 3) {
        return std::unexpected(std::format("Malformed .hb directive: '{}'", line.Text));
    }
    const std::optional<double> fundamental = ParseSpiceNumber(tokens[1]);
    if (!fundamental || *fundamental <= 0.0) {
        return std::unexpected(std::format("Invalid fundamental frequency in .hb directive: '{}'", line.Text));
    }
    const std::optional<double> harmonics = ParseSpiceNumber(tokens[2]);
    if (!harmonics || *harmonics < 0.0 || std::floor(*harmonics) != *harmonics) {
        return std::unexpected(std::format("Invalid harmonic count in .hb directive: '{}'", line.Text));
    }
    HarmonicBalanceConfig config;
    config.FundamentalFrequency = *fundamental;
    config.Harmonics = static_cast<int>(*harmonics);
    for (std::size_t index = FIRST_OPTION; index < tokens.size(); ++index) {
        if (!ToUpper(tokens[index]).starts_with(SAMPLES_KEY)) {
            return std::unexpected(
                std::format("Unexpected token '{}' in .hb directive: '{}'", tokens[index], line.Text));
        }
        const std::optional<double> samples =
            ParseSpiceNumber(std::string_view(tokens[index]).substr(SAMPLES_KEY.size()));
        if (!samples || *samples <= 0.0 || std::floor(*samples) != *samples) {
            return std::unexpected(std::format("Invalid samples parameter in .hb directive: '{}'", line.Text));
        }
        config.Samples = static_cast<int>(*samples);
    }
    context.Result.Analyses.push_back({AnalysisKind::HARMONIC_BALANCE, config});
    return {};
}

/**
 * @brief   .stb <probe_source> [DEC|OCT|LIN] <np> <fstart> <fstop>, or .stb DEC|OCT|LIN <np> <fstart> <fstop>
 *          <probe_source>.
 */
std::expected<void, std::string> ReadLoopStability(DeckContext &context, const DeckLine &line) {
    constexpr std::size_t MIN_STB_TOKENS = 5;
    constexpr std::size_t TRAILING_PROBE_TOKENS = 6;
    const std::vector<std::string> &tokens = line.Tokens;
    if (tokens.size() < MIN_STB_TOKENS) {
        return std::unexpected(std::format("Malformed .stb directive: '{}'", line.Text));
    }
    LoopStabilityConfig config;
    if (FindSweepType(tokens[1]).has_value()) {
        if (tokens.size() < TRAILING_PROBE_TOKENS) {
            return std::unexpected(std::format("Malformed .stb directive: '{}'", line.Text));
        }
        const auto sweep = ReadFrequencySweep(tokens, 1, true, ".stb", line.Text);
        if (!sweep) {
            return std::unexpected(sweep.error());
        }
        if (tokens.size() > TRAILING_PROBE_TOKENS) {
            return std::unexpected(std::format("Malformed .stb directive: '{}'", line.Text));
        }
        config.ProbeSource = tokens[5];
        config.SweepType = sweep->Type;
        config.PointsPerDecade = sweep->Points;
        config.StartFrequency = sweep->StartFrequency;
        config.StopFrequency = sweep->StopFrequency;
    } else {
        const auto sweep = ReadFrequencySweep(tokens, 2, false, ".stb", line.Text);
        if (!sweep) {
            return std::unexpected(sweep.error());
        }
        config.ProbeSource = tokens[1];
        config.SweepType = sweep->Type;
        config.PointsPerDecade = sweep->Points;
        config.StartFrequency = sweep->StartFrequency;
        config.StopFrequency = sweep->StopFrequency;
    }
    context.Result.Analyses.push_back({AnalysisKind::LOOP_STABILITY, std::move(config)});
    return {};
}

} // namespace

/**
 * @brief   The nodes a directive names, which are circuit nodes even when no element touches them.
 * @param[in] line  A directive line.
 * @return  The output nodes of .tf and .noise, and the nodes of .pz; none for the other directives.
 */
std::vector<std::string> ListDirectiveNodes(const DeckLine &line) {
    constexpr std::size_t PZ_TOKENS_WITH_NODES = 5;
    const std::vector<std::string> &tokens = line.Tokens;
    const std::string directive = ToUpper(tokens.front());
    if (directive == ".PZ" && tokens.size() >= PZ_TOKENS_WITH_NODES) {
        return {tokens[1], tokens[2], tokens[3], tokens[4]};
    }
    if ((directive == ".TF" || directive == ".NOISE" || directive == ".PZ") && tokens.size() >= 2) {
        OutputNodes output = ReadOutputNodes(tokens[1]);
        return {std::move(output.Positive), std::move(output.Negative)};
    }
    return {};
}

/**
 * @brief   Reads one directive into the analyses, the options or the settings of the netlist.
 * @param[in,out] context  The netlist being parsed.
 * @param[in]     line     A line whose first token starts with a dot.
 * @return  Nothing once read, also for a directive the engine does not know, which is left alone; the reason a known
 *          directive cannot be read otherwise.
 */
std::expected<void, std::string> ReadDirective(DeckContext &context, const DeckLine &line) {
    static constexpr auto DIRECTIVE_READERS = std::to_array<DirectiveReader>({
        {".OP", ReadOperatingPoint},
        {".TRAN", ReadTransient},
        {".DC", ReadDcSweep},
        {".AC", ReadAcSweep},
        {".TF", ReadTransferFunction},
        {".NOISE", ReadNoise},
        {".SP", ReadSParameters},
        {".PZ", ReadPoleZero},
        {".SENS", ReadSensitivity},
        {".HB", ReadHarmonicBalance},
        {".STB", ReadLoopStability},
        {".OPTIONS", ReadOptions},
        {".TEMP", ReadTemperature},
        {".IC", ReadInitialConditions},
        {".NODESET", ReadNodesets},
    });
    const std::string name = ToUpper(line.Tokens.front());
    const auto reader = std::ranges::find(DIRECTIVE_READERS, name, &DirectiveReader::Name);
    if (reader == DIRECTIVE_READERS.end()) {
        return {};
    }
    return reader->Read(context, line);
}

/**
 * @brief   Applies the settings that .options and .temp gave, once the whole netlist is read.
 * @param[in]     settings  The settings read.
 * @param[in,out] builder   Circuit being built, which takes the temperatures.
 * @param[in,out] analyses  Analyses of the netlist; the transients take the integration method and the seed.
 */
void ApplyDeckSettings(const DeckSettings &settings, CircuitBuilder &builder, std::vector<ParsedAnalysis> &analyses) {
    builder.SetTemperature(settings.TemperatureCelsius, settings.NominalCelsius);
    for (ParsedAnalysis &analysis : analyses) {
        auto *transient = std::get_if<TransientConfig>(&analysis.Config);
        if (transient == nullptr) {
            continue;
        }
        if (settings.Method) {
            transient->Method = *settings.Method;
        }
        if (settings.Seed) {
            transient->Seed = *settings.Seed;
        }
    }
}

} // namespace Nodalys
