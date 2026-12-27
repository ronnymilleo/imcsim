/**
 * @file    nodalys_unsupported_parts.cpp
 * @brief   The parts each analysis of Nodalys cannot simulate, with the reason shown to the user.
 */

#include "backends/nodalys/nodalys_unsupported_parts.h"

#include "backends/nodalys/compiler.h"
#include "circuit/components/behavioral_source.h"
#include "circuit/components/logic_part.h"
#include "circuit/components/subcircuit.h"
#include "circuit/components/touchstone_block.h"
#include "circuit/components/transfer_function_block.h"
#include "circuit/components/transmission_line.h"
#include <array>
#include <format>
#include <nodalys/nodalys.h>
#include <optional>
#include <string>
#include <string_view>

namespace Core {

namespace {

constexpr std::string_view TOUCHSTONE_TRANSIENT_REASON =
    "A transient cannot run Touchstone blocks: their S-parameters are measured at a list of frequencies and have no "
    "time response; run an AC sweep, S-parameters, noise or harmonic balance instead";
constexpr std::string_view TOUCHSTONE_POLE_ZERO_REASON =
    "Pole-zero analysis does not support Touchstone blocks: a table of measured S-parameters has no poles and zeros "
    "to place";

/**
 * @struct  UnsupportedPart
 * @brief   A part one analysis of Nodalys cannot simulate, with the reason shown to the user.
 */
struct UnsupportedPart {
    AnalysisKind Analysis;
    ComponentType Type;
    std::string_view Reason;
};

/**
 * @struct  LatchingPart
 * @brief   A part whose latch Nodalys simulates in a transient, and that the analyses needing a smooth or frozen
 *          circuit refuse.
 */
struct LatchingPart {
    ComponentType Type;
    std::string_view Noun; ///< How the reasons name the part, such as "TRIAC".
};

constexpr auto LATCHING_PARTS = std::to_array<LatchingPart>({
    {.Type = ComponentType::THYRISTOR, .Noun = "thyristor"},
    {.Type = ComponentType::TRIAC, .Noun = "TRIAC"},
    {.Type = ComponentType::GTO, .Noun = "GTO"},
    {.Type = ComponentType::DIAC, .Noun = "DIAC"},
});

constexpr auto OTHER_UNSUPPORTED_PARTS = std::to_array<UnsupportedPart>({
    {.Analysis = AnalysisKind::HARMONIC_BALANCE,
     .Type = ComponentType::V_SWITCH,
     .Reason = "Nodalys harmonic balance does not support hysteretic switches"},
    {.Analysis = AnalysisKind::HARMONIC_BALANCE,
     .Type = ComponentType::RELAY,
     .Reason = "Nodalys harmonic balance does not support hysteretic relays"},
    {.Analysis = AnalysisKind::POLE_ZERO,
     .Type = ComponentType::TRANSMISSION_LINE,
     .Reason = "Pole-zero analysis does not support transmission lines, which have infinitely many poles and zeros"},
    // What the S-parameters of a file cannot give: a time response, or poles and zeros
    {.Analysis = AnalysisKind::TRANSIENT,
     .Type = ComponentType::TOUCHSTONE_ONE_PORT,
     .Reason = TOUCHSTONE_TRANSIENT_REASON},
    {.Analysis = AnalysisKind::TRANSIENT,
     .Type = ComponentType::TOUCHSTONE_TWO_PORT,
     .Reason = TOUCHSTONE_TRANSIENT_REASON},
    {.Analysis = AnalysisKind::POLE_ZERO,
     .Type = ComponentType::TOUCHSTONE_ONE_PORT,
     .Reason = TOUCHSTONE_POLE_ZERO_REASON},
    {.Analysis = AnalysisKind::POLE_ZERO,
     .Type = ComponentType::TOUCHSTONE_TWO_PORT,
     .Reason = TOUCHSTONE_POLE_ZERO_REASON},
    {.Analysis = AnalysisKind::POLE_ZERO,
     .Type = ComponentType::Z_DOMAIN_BLOCK,
     .Reason = "Pole-zero analysis does not support Z-domain blocks: discrete-time filters live in the z-plane "
               "rather than the continuous s-plane"},
    {.Analysis = AnalysisKind::POLE_ZERO,
     .Type = ComponentType::BBD,
     .Reason = "Pole-zero analysis does not support bucket-brigade delay lines: sampled delay elements have no finite "
               "rational pole-zero form"},
    {.Analysis = AnalysisKind::HARMONIC_BALANCE,
     .Type = ComponentType::BBD,
     .Reason = "Nodalys harmonic balance does not support bucket-brigade delay lines"},
});

/**
 * @brief   Refuses logic gates and flip-flops in the analyses that need a small-signal or differentiable model of
 *          them.
 * @param[in,out] capabilities  Capabilities the refusals are added to.
 */
void RefuseLogicParts(BackendCapabilities &capabilities) {
    for (int index = 0; index <= static_cast<int>(LAST_COMPONENT_TYPE); ++index) {
        const auto type = static_cast<ComponentType>(index);
        if (!IsLogicPart(type)) {
            continue;
        }
        capabilities.UnsupportedPartsByAnalysis[AnalysisKind::SENSITIVITY][type] =
            "Nodalys cannot run a sensitivity analysis on logic gates and flip-flops";
        capabilities.UnsupportedPartsByAnalysis[AnalysisKind::AC_SENSITIVITY][type] =
            "Nodalys cannot run an AC sensitivity analysis on logic gates and flip-flops";
        capabilities.UnsupportedPartsByAnalysis[AnalysisKind::POLE_ZERO][type] =
            "Pole-zero analysis is small-signal, and digital parts have no small-signal model";
        capabilities.UnsupportedPartsByAnalysis[AnalysisKind::S_PARAMETERS][type] =
            "S-parameters are small-signal, and digital parts have no small-signal RF model";
    }
}

/**
 * @brief   Refuses the latching parts in the harmonic balance, which needs a smooth circuit, and in the pole-zero
 *          analysis, whose frozen state through a latch has no roots the solver can place.
 * @param[in,out] capabilities  Capabilities the refusals are added to.
 */
void RefuseLatchingParts(BackendCapabilities &capabilities) {
    for (const LatchingPart &part : LATCHING_PARTS) {
        capabilities.UnsupportedPartsByAnalysis[AnalysisKind::HARMONIC_BALANCE][part.Type] =
            std::format("Nodalys harmonic balance does not support the latching {}", part.Noun);
        capabilities.UnsupportedPartsByAnalysis[AnalysisKind::POLE_ZERO][part.Type] =
            std::format("Pole-zero analysis is small-signal, and a {} blocks nearly open or conducts as a switch, "
                        "whichever the circuit last drove, so its frozen state has no roots the solver can place",
                        part.Noun);
    }
}

/**
 * @brief   Tells why Nodalys cannot run the expression of a behavioral source: a function or a variable it has not, or
 *          a time-dependent expression in the harmonic balance, which evaluates the circuit at samples without the
 *          instant.
 * @details The engine reads the same text as ngspice, so this is only what ngspice reads and Nodalys does not.
 */
std::optional<std::string> FindBehavioralProblem(const Component &part, const AnalysisKind kind) {
    if (!IsBehavioralSource(part.GetType())) {
        return std::nullopt;
    }
    const auto expression = Nodalys::Expression::Parse(static_cast<const BehavioralSource &>(part).GetExpression());
    if (!expression) {
        return std::format("Nodalys cannot read the expression of {}: {}", part.GetName(), expression.error());
    }
    if (kind == AnalysisKind::HARMONIC_BALANCE && expression->IsTimeDependent()) {
        return std::format("Nodalys harmonic balance cannot run {}: its expression reads time", part.GetName());
    }
    return std::nullopt;
}

/**
 * @brief   Tells why a Touchstone block cannot run: it has not been given a file yet.
 */
std::optional<std::string> FindTouchstoneProblem(const Component &part) {
    if (!IsTouchstoneBlock(part.GetType()) || static_cast<const TouchstoneBlock &>(part).HasData()) {
        return std::nullopt;
    }
    const int ports = static_cast<const TouchstoneBlock &>(part).GetPortCount();
    return std::format("{} has no S-parameters yet: load a .s{}p file in its properties", part.GetName(), ports);
}

/**
 * @brief   Tells why Nodalys cannot run a part whose limit depends on what it holds: the expression of a behavioral
 *          source, the text of a block kept as SPICE text, or the file of a Touchstone block.
 */
std::optional<std::string> FindPartProblem(const Circuit &circuit, const Component &part, const AnalysisKind kind) {
    if (part.GetType() == ComponentType::SUBCIRCUIT) {
        return FindSpiceBlockProblem(circuit, static_cast<const SubcircuitInstance &>(part));
    }
    if (part.GetType() == ComponentType::TRANSMISSION_LINE && kind == AnalysisKind::TRANSIENT
        && static_cast<const TransmissionLine &>(part).GetParameters().IsLossy()) {
        return std::format("Nodalys transient analysis supports lossless transmission lines only; {} has conductor or "
                           "dielectric loss, which is simulated in frequency-domain and Harmonic Balance analyses",
                           part.GetName());
    }
    if (const std::optional<std::string> problem = FindTouchstoneProblem(part)) {
        return problem;
    }
    return FindBehavioralProblem(part, kind);
}

} // namespace

/**
 * @brief   Adds to the capabilities of Nodalys the parts that some of its analyses cannot simulate, each with the
 *          reason shown to the user: logic parts in the small-signal and sensitivity analyses, latching parts in the
 *          harmonic balance and the pole-zero analysis, Touchstone blocks in the transient and the pole-zero analysis,
 *          and a few others; and the check of the parts whose limit depends on what they hold.
 * @param[in,out] capabilities  Capabilities the refusals and the part check are added to.
 */
void AddNodalysUnsupportedParts(BackendCapabilities &capabilities) {
    RefuseLogicParts(capabilities);
    RefuseLatchingParts(capabilities);
    for (const UnsupportedPart &part : OTHER_UNSUPPORTED_PARTS) {
        capabilities.UnsupportedPartsByAnalysis[part.Analysis][part.Type] = part.Reason;
    }
    capabilities.FindPartProblem = FindPartProblem;
}

} // namespace Core
