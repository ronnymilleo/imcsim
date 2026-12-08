/**
 * @file    rf_cascade.cpp
 * @brief   The closed-form figures of a chain of RF stages: its gain, noise figure, intercept and compression points.
 */

#include "circuit/rf_cascade.h"

#include "circuit/decibels.h"
#include <cmath>
#include <cstddef>
#include <format>
#include <utility>

namespace Core {

namespace {

/// The gain a stage has lost at its 1 dB compression point, between its input and output P1dB.
constexpr double COMPRESSION_DECIBELS = 1.0;

/**
 * @brief   A chain from its input, in linear terms, where each stage adds to sums referred to the input.
 */
struct LinearChain {
    double Gain = 1.0;               ///< Power gain from the input to the end of the chain.
    double NoiseFactor = 1.0;        ///< Noise factor F, the linear noise figure.
    double InverseIntercept = 0.0;   ///< 1/IIP3, in 1/mW; 0 while no stage limits it.
    double InverseCompression = 0.0; ///< 1/IP1dB, in 1/mW; 0 while no stage compresses.
};

/**
 * @brief   What one stage adds to the sums of a LinearChain, referred to the input of the chain.
 */
struct StageTerms {
    double Noise = 0.0;
    double Intercept = 0.0;
    double Compression = 0.0;
};

/**
 * @brief   Checks the figures of a stage that no chain could have.
 * @return  Why the stage cannot be used, or none when it can.
 */
std::optional<std::string> FindStageError(const RfStage &stage) {
    if (!std::isfinite(stage.GainDecibels)) {
        return "the gain must be a number";
    }
    if (stage.Kind == RfStageKind::PASSIVE_LOSS) {
        if (stage.GainDecibels > 0.0) {
            return "a passive loss cannot have gain; give its loss as a negative gain";
        }
        return std::nullopt;
    }
    if (!std::isfinite(stage.NoiseFigureDecibels) || stage.NoiseFigureDecibels < 0.0) {
        return "the noise figure cannot be below 0 dB";
    }
    const auto is_bad_power = [](const std::optional<ReferredPower> &power) {
        return power.has_value() && !std::isfinite(power->PowerDbm);
    };
    if (is_bad_power(stage.ThirdOrderIntercept) || is_bad_power(stage.CompressionPoint)) {
        return "the IP3 and P1dB must be numbers";
    }
    return std::nullopt;
}

/**
 * @brief   Refers a datasheet power to the input of its stage.
 * @param[in] power                 The power and the port it is given at, or none.
 * @param[in] gain_decibels         Small-signal gain of the stage.
 * @param[in] gain_drop_decibels    Gain the stage has lost at that power: 1 dB for a P1dB, 0 for an IP3.
 * @return  The input-referred power, or none when the stage has none.
 */
std::optional<double>
ReferToInput(const std::optional<ReferredPower> &power, const double gain_decibels, const double gain_drop_decibels) {
    if (!power) {
        return std::nullopt;
    }
    switch (power->Reference) {
    case PowerReference::INPUT:
        return power->PowerDbm;
    case PowerReference::OUTPUT:
        return power->PowerDbm - gain_decibels + gain_drop_decibels;
    default:
        return std::nullopt;
    }
}

/**
 * @brief   Fills the output-referred powers from the input-referred ones and the gain.
 */
ChainFigures MakeFigures(const double gain_decibels,
                         const double noise_figure_decibels,
                         const std::optional<double> input_intercept_dbm,
                         const std::optional<double> input_compression_dbm) {
    ChainFigures figures{.GainDecibels = gain_decibels,
                         .NoiseFigureDecibels = noise_figure_decibels,
                         .InputInterceptDbm = input_intercept_dbm,
                         .OutputInterceptDbm = std::nullopt,
                         .InputCompressionDbm = input_compression_dbm,
                         .OutputCompressionDbm = std::nullopt};
    if (input_intercept_dbm) {
        figures.OutputInterceptDbm = *input_intercept_dbm + gain_decibels;
    }
    if (input_compression_dbm) {
        figures.OutputCompressionDbm = *input_compression_dbm + gain_decibels - COMPRESSION_DECIBELS;
    }
    return figures;
}

/**
 * @brief   The reciprocal of a power in milliwatts, which is what adds up along a chain; 0 for no limit.
 */
double InverseMilliwatts(const std::optional<double> power_dbm) {
    return power_dbm ? 1.0 / PowerRatioFromDecibels(*power_dbm) : 0.0;
}

/**
 * @brief   The power whose reciprocal in milliwatts is given, in dBm; none for 0, which is no limit.
 */
std::optional<double> DbmFromInverse(const double inverse_milliwatts) {
    if (inverse_milliwatts <= 0.0) {
        return std::nullopt;
    }
    return DecibelsFromPowerRatio(1.0 / inverse_milliwatts);
}

ChainFigures DescribeChain(const LinearChain &chain) {
    return MakeFigures(DecibelsFromPowerRatio(chain.Gain),
                       DecibelsFromPowerRatio(chain.NoiseFactor),
                       DbmFromInverse(chain.InverseIntercept),
                       DbmFromInverse(chain.InverseCompression));
}

/**
 * @brief   Appends a stage to the end of the chain, by Friis for the noise and by adding the reciprocal intercepts.
 * @details The noise factor grows by \f$(F_k - 1) / G_{1..k-1}\f$ and \f$1/IIP3\f$ by \f$G_{1..k-1}/IIP3_k\f$ (Pozar,
 *          Microwave Engineering, sections 10.1 and 10.3); the compression points add the same way as the intercepts,
 *          the usual estimate for P1dB.
 * @return  What the stage added to each sum, for its shares of the whole chain.
 */
StageTerms AppendStage(LinearChain &chain, const ChainFigures &stage) {
    const StageTerms terms{
        .Noise = (PowerRatioFromDecibels(stage.NoiseFigureDecibels) - 1.0) / chain.Gain,
        .Intercept = chain.Gain * InverseMilliwatts(stage.InputInterceptDbm),
        .Compression = chain.Gain * InverseMilliwatts(stage.InputCompressionDbm),
    };
    chain.NoiseFactor += terms.Noise;
    chain.InverseIntercept += terms.Intercept;
    chain.InverseCompression += terms.Compression;
    chain.Gain *= PowerRatioFromDecibels(stage.GainDecibels);
    return terms;
}

double GetShare(const double term, const double total) {
    return total > 0.0 ? term / total : 0.0;
}

StageShares GetShares(const StageTerms &terms, const LinearChain &chain) {
    return {.Noise = GetShare(terms.Noise, chain.NoiseFactor - 1.0),
            .Intercept = GetShare(terms.Intercept, chain.InverseIntercept),
            .Compression = GetShare(terms.Compression, chain.InverseCompression)};
}

} // namespace

/**
 * @brief   Works out the figures of one stage alone, with its powers referred to both ports.
 * @param[in] stage  The stage as its datasheet gives it.
 * @return  Its gain, noise figure, intercept and compression points; a passive loss gets its loss as noise figure and
 *          no limit. The error says what is wrong with the stage.
 * @note    The output P1dB is the input one plus the gain less 1 dB, the gain lost at that point.
 */
std::expected<ChainFigures, std::string> ComputeStageFigures(const RfStage &stage) {
    if (std::optional<std::string> error = FindStageError(stage)) {
        return std::unexpected(std::move(*error));
    }
    if (stage.Kind == RfStageKind::PASSIVE_LOSS) {
        return MakeFigures(stage.GainDecibels, std::abs(stage.GainDecibels), std::nullopt, std::nullopt);
    }
    return MakeFigures(stage.GainDecibels,
                       stage.NoiseFigureDecibels,
                       ReferToInput(stage.ThirdOrderIntercept, stage.GainDecibels, 0.0),
                       ReferToInput(stage.CompressionPoint, stage.GainDecibels, COMPRESSION_DECIBELS));
}

/**
 * @brief   Works out a chain stage by stage: the figures from its input up to each stage, and each stage's shares
 *          of the noise and linearity of the whole.
 * @param[in] stages  The stages in signal order, from the input.
 * @return  A row per stage and the total; a chain with no stage is a plain connection. The error names the first
 *          stage that cannot be used and why.
 * @details Friis gives the noise factor, \f$F = F_1 + (F_2 - 1)/G_1 + (F_3 - 1)/(G_1 G_2) + \dots\f$, and the
 *          intercepts add as \f$1/IIP3 = 1/IIP3_1 + G_1/IIP3_2 + G_1 G_2/IIP3_3 + \dots\f$ in milliwatts, the worst
 *          case where the products of every stage add in phase. Gains are the small-signal ones, and every stage is
 *          taken as matched to the next.
 */
std::expected<Cascade, std::string> ComputeCascade(const std::span<const RfStage> stages) {
    LinearChain chain;
    std::vector<StageTerms> terms;
    Cascade cascade;
    for (std::size_t index = 0; index < stages.size(); ++index) {
        const RfStage &stage = stages[index];
        const std::expected<ChainFigures, std::string> figures = ComputeStageFigures(stage);
        if (!figures) {
            return std::unexpected(std::format("Stage {} ({}): {}", index + 1, stage.Name, figures.error()));
        }
        terms.push_back(AppendStage(chain, *figures));
        cascade.Rows.push_back({.UpToStage = DescribeChain(chain), .Shares = {}});
    }
    for (std::size_t index = 0; index < terms.size(); ++index) {
        cascade.Rows[index].Shares = GetShares(terms[index], chain);
    }
    cascade.Total = DescribeChain(chain);
    return cascade;
}

} // namespace Core
