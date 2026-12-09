/**
 * @file    rf_cascade.h
 * @brief   The closed-form figures of a chain of RF stages: its gain, noise figure, intercept and compression points.
 */

#ifndef IMCSIM_RF_CASCADE_H
#define IMCSIM_RF_CASCADE_H

#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Core {

class Circuit;
class RfBlock;

/**
 * @enum    PowerReference
 * @brief   The port a datasheet power such as IP3 or P1dB is given at.
 */
enum class PowerReference {
    INPUT,
    OUTPUT
};

/**
 * @enum    RfStageKind
 * @brief   What a stage of a chain is, which sets where its noise figure and linearity come from.
 */
enum class RfStageKind {
    AMPLIFIER,   ///< Any active stage, a mixer included: its gain, noise figure, IP3 and P1dB come from its datasheet.
    PASSIVE_LOSS ///< A cable, filter or attenuator at 290 K: its noise figure is its loss and it never compresses.
};

/**
 * @struct  ReferredPower
 * @brief   A power figure of a stage and the port it is given at, such as an OIP3 of +30 dBm.
 */
struct ReferredPower {
    double PowerDbm = 0.0;
    PowerReference Reference = PowerReference::OUTPUT;

    /**
     * @brief   Checks whether two ReferredPower instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const ReferredPower &) const = default;
};

/**
 * @struct  RfStage
 * @brief   One stage of a chain as a datasheet gives it.
 */
struct RfStage {
    std::string Name = "Stage";
    RfStageKind Kind = RfStageKind::AMPLIFIER;
    /// Small-signal power gain; a passive loss has the negative of its loss, such as -3 dB.
    double GainDecibels = 10.0;
    double NoiseFigureDecibels = 3.0; ///< Ignored for a passive loss, whose noise figure is its loss.
    /// Third-order intercept; none for a stage linear enough not to count. Ignored for a passive loss.
    std::optional<ReferredPower> ThirdOrderIntercept;
    /// 1 dB compression point; none for a stage that does not compress first. Ignored for a passive loss.
    std::optional<ReferredPower> CompressionPoint;

    /**
     * @brief   Checks whether two RfStage instances hold equal values.
     * @return  True when every field is equal.
     */
    bool operator==(const RfStage &) const = default;
};

/**
 * @struct  ChainFigures
 * @brief   The figures of a chain, or of one stage alone, with the powers given at both ports.
 * @details An intercept or compression point is none when no stage of the chain limits it.
 */
struct ChainFigures {
    double GainDecibels = 0.0;
    double NoiseFigureDecibels = 0.0;
    std::optional<double> InputInterceptDbm;    ///< IIP3.
    std::optional<double> OutputInterceptDbm;   ///< OIP3, the IIP3 plus the gain.
    std::optional<double> InputCompressionDbm;  ///< Input P1dB.
    std::optional<double> OutputCompressionDbm; ///< Output P1dB, the input one plus the gain less the 1 dB lost there.
};

/**
 * @struct  StageShares
 * @brief   How much of a figure of the whole chain one stage sets, from 0 to 1; the shares of a figure add up to 1.
 * @details The noise share is the stage's part of the excess noise factor F - 1 of the chain, referred to its
 *          input; the intercept and compression shares are its parts of 1/IIP3 and 1/IP1dB of the chain.
 */
struct StageShares {
    double Noise = 0.0;
    double Intercept = 0.0;
    double Compression = 0.0;
};

/**
 * @struct  CascadeRow
 * @brief   One stage of a cascade: the chain from the input up to and including it, and its shares of the whole.
 */
struct CascadeRow {
    ChainFigures UpToStage;
    StageShares Shares;
};

/**
 * @struct  Cascade
 * @brief   A row per stage and the figures of the whole chain, which are those of the last row.
 * @details A chain with no stage is a plain connection: 0 dB of gain, a noise figure of 0 dB and nothing that limits.
 */
struct Cascade {
    std::vector<CascadeRow> Rows;
    ChainFigures Total;
};

/**
 * @struct  SchematicRfChain
 * @brief   RF IC blocks extracted from a circuit in signal order, together with their supply and LO noise totals.
 */
struct SchematicRfChain {
    std::vector<RfStage> Stages;
    double TotalSupplyCurrentAmps = 0.0;
    std::optional<double> WorstLoPhaseNoiseDbcHz;
    std::optional<double> WorstLoPhaseNoiseOffsetHz;
};

// Figures
[[nodiscard]] std::expected<ChainFigures, std::string> ComputeStageFigures(const RfStage &stage);
[[nodiscard]] std::expected<Cascade, std::string> ComputeCascade(std::span<const RfStage> stages);

// Schematic conversion
[[nodiscard]] RfStage ToRfStage(const RfBlock &block);
[[nodiscard]] SchematicRfChain CollectRfChain(const Circuit &circuit);

} // namespace Core

#endif // IMCSIM_RF_CASCADE_H
