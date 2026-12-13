/**
 * @file    monte_carlo.cpp
 * @brief   Draws the values of the parts within their tolerances and builds the circuit of one Monte Carlo run.
 */

#include "simulation/monte_carlo.h"

#include "circuit/components/source.h"
#include "circuit/components/subcircuit.h"
#include "circuit/subcircuit.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <map>
#include <numbers>
#include <numeric>
#include <utility>

namespace Core {

namespace {

/// Spreads the bits of a counter, so that the seeds of neighboring runs start unrelated streams (SplitMix64).
constexpr std::uint64_t GOLDEN_GAMMA = 0x9E3779B97F4A7C15ULL;
constexpr std::uint64_t MIX_FIRST_MULTIPLIER = 0xBF58476D1CE4E5B9ULL;
constexpr std::uint64_t MIX_SECOND_MULTIPLIER = 0x94D049BB133111EBULL;
constexpr int MIX_FIRST_SHIFT = 30;
constexpr int MIX_SECOND_SHIFT = 27;
constexpr int MIX_FINAL_SHIFT = 31;

/// A double has 53 bits of mantissa; the engine gives 64 bits, so the top 53 make the fraction.
constexpr int MANTISSA_DISCARDED_BITS = 11;
constexpr double MANTISSA_SCALE = 1.0 / 9007199254740992.0;

constexpr double PERCENT = 100.0;

/// Probability below -TOLERANCE_SIGMAS of the standard normal, which the Gaussian draws never pass.
constexpr double GAUSSIAN_TAIL_PROBABILITY = 0.0013498980316300933;

/// Coefficients of Acklam's rational approximation of the inverse normal CDF, relative error below 1.15e-9.
constexpr double ACKLAM_A[] = {-3.969683028665376e+01,
                               2.209460984245205e+02,
                               -2.759285104469687e+02,
                               1.383577518672690e+02,
                               -3.066479806614716e+01,
                               2.506628277459239e+00};
constexpr double ACKLAM_B[] = {-5.447609879822406e+01,
                               1.615858368580409e+02,
                               -1.556989798598866e+02,
                               6.680131188771972e+01,
                               -1.328068155288572e+01};
constexpr double ACKLAM_C[] = {-7.784894002430293e-03,
                               -3.223964580411365e-01,
                               -2.400758277161838e+00,
                               -2.549732539343734e+00,
                               4.374664141464968e+00,
                               2.938163982698783e+00};
constexpr double ACKLAM_D[] = {7.784695709041462e-03,
                               3.224671290700398e-01,
                               2.445134137142996e+00,
                               3.754408661907416e+00};
/// Where the tail approximation takes over from the central one.
constexpr double ACKLAM_TAIL_BOUND = 0.02425;

/**
 * @brief   The standard normal value whose CDF is the probability, by Acklam's rational approximation.
 * @details Only the arithmetic, the square root and the logarithm it uses may differ between platforms in their last
 *          bits, as the Box-Muller draw already does; the rational form itself is fixed.
 */
double InverseNormalCdf(const double probability) {
    const double p = std::clamp(probability, GAUSSIAN_TAIL_PROBABILITY, 1.0 - GAUSSIAN_TAIL_PROBABILITY);
    if (p < ACKLAM_TAIL_BOUND || p > 1.0 - ACKLAM_TAIL_BOUND) {
        const double q = std::sqrt(-2.0 * std::log(p < ACKLAM_TAIL_BOUND ? p : 1.0 - p));
        const double value =
            (((((ACKLAM_C[0] * q + ACKLAM_C[1]) * q + ACKLAM_C[2]) * q + ACKLAM_C[3]) * q + ACKLAM_C[4]) * q
             + ACKLAM_C[5])
            / ((((ACKLAM_D[0] * q + ACKLAM_D[1]) * q + ACKLAM_D[2]) * q + ACKLAM_D[3]) * q + 1.0);
        return p < ACKLAM_TAIL_BOUND ? value : -value;
    }
    const double q = p - 0.5;
    const double r = q * q;
    return (((((ACKLAM_A[0] * r + ACKLAM_A[1]) * r + ACKLAM_A[2]) * r + ACKLAM_A[3]) * r + ACKLAM_A[4]) * r
            + ACKLAM_A[5])
         * q / (((((ACKLAM_B[0] * r + ACKLAM_B[1]) * r + ACKLAM_B[2]) * r + ACKLAM_B[3]) * r + ACKLAM_B[4]) * r + 1.0);
}

/**
 * @struct  Hypercube
 * @brief   The dimensions of a Latin hypercube and the stratum order of each, fixed by the seed and the run count.
 */
struct Hypercube {
    std::vector<std::size_t> PartDimension;     ///< Dimension of each varied part, in FindVariedParts() order.
    std::vector<std::vector<int>> Permutations; ///< Per dimension, the stratum each run takes, a permutation of 0..N-1.
};

/**
 * @brief   Builds the dimensions and the stratum orders of a Latin hypercube over the varied parts.
 * @details Parts of a match group share a dimension, so they share a stratum and draw together; a part without a
 *          group is a dimension of its own. Each dimension's order is a Fisher-Yates shuffle from its own stream
 *          (the seed mixed with a negative run number), so it depends on the seed and the run count alone.
 */
Hypercube MakeHypercube(const Circuit &circuit, const MonteCarloSettings &settings) {
    Hypercube cube;
    std::map<std::string, std::size_t> dimensions;
    for (const Component *part : FindVariedParts(circuit)) {
        const std::string key = part->GetMatchGroup().empty() ? "p:" + part->GetName() : "g:" + part->GetMatchGroup();
        const auto found = dimensions.find(key);
        std::size_t dimension = 0;
        if (found != dimensions.end()) {
            dimension = found->second;
        } else {
            dimension = cube.Permutations.size();
            dimensions.emplace(key, dimension);
            cube.Permutations.emplace_back();
        }
        cube.PartDimension.push_back(dimension);
    }
    for (std::size_t index = 0; index < cube.Permutations.size(); ++index) {
        std::vector<int> &order = cube.Permutations[index];
        order.resize(static_cast<std::size_t>(settings.Runs));
        std::iota(order.begin(), order.end(), 0);
        std::mt19937_64 engine = MakeRunEngine(settings.Seed, -1 - static_cast<int>(index));
        for (int position = settings.Runs - 1; position > 0; --position) {
            const int other = static_cast<int>(DrawUniform(engine) * (position + 1));
            std::swap(order[static_cast<std::size_t>(position)], order[static_cast<std::size_t>(other)]);
        }
    }
    return cube;
}

std::uint64_t MixSeed(const unsigned int seed, const int run) {
    std::uint64_t state = (static_cast<std::uint64_t>(seed) << 32) + static_cast<std::uint64_t>(run) * GOLDEN_GAMMA;
    state = (state ^ (state >> MIX_FIRST_SHIFT)) * MIX_FIRST_MULTIPLIER;
    state = (state ^ (state >> MIX_SECOND_SHIFT)) * MIX_SECOND_MULTIPLIER;
    return state ^ (state >> MIX_FINAL_SHIFT);
}

/**
 * @brief   Adds the toleranced parts of the body of a block and of the blocks it places, which Monte Carlo does not
 *          vary yet.
 */
void CollectBlockTolerances(const Circuit &circuit,
                            const Circuit &body,
                            std::vector<std::string> &names,
                            const int depth) {
    // A block that contains itself is refused elsewhere; the depth keeps a damaged file from looping here
    constexpr int MAX_NESTING = 32;
    if (depth > MAX_NESTING) {
        return;
    }
    for (const CircuitEntry &entry : body.GetEntries()) {
        if (entry.Part->HasTolerance() && entry.Part->SupportsTolerance()) {
            names.push_back(entry.Part->GetName());
        }
        if (entry.Part->GetType() != ComponentType::SUBCIRCUIT) {
            continue;
        }
        const auto &instance = static_cast<const SubcircuitInstance &>(*entry.Part);
        if (const auto definition = circuit.FindSubcircuit(instance.GetDefinitionName())) {
            CollectBlockTolerances(circuit, definition->Body, names, depth + 1);
        }
    }
}

} // namespace

/**
 * @brief   Starts the random numbers of one run.
 * @param[in] seed  Seed of the analysis.
 * @param[in] run   Number of the run, 1 or more.
 * @return  An engine that depends on both and on nothing else, so any run can be made again alone.
 */
std::mt19937_64 MakeRunEngine(const unsigned int seed, const int run) {
    return std::mt19937_64(MixSeed(seed, run));
}

/**
 * @brief   Draws a number between 0 and 1.
 * @param[in,out] engine  Source of the bits.
 * @return  A value from 0 up to but not including 1, made of the top 53 bits of the engine, so every platform agrees.
 */
double DrawUniform(std::mt19937_64 &engine) {
    return static_cast<double>(engine() >> MANTISSA_DISCARDED_BITS) * MANTISSA_SCALE;
}

/**
 * @brief   Draws a number of a normal distribution with a mean of 0 and a standard deviation of 1, within 3 deviations.
 * @param[in,out] engine  Source of the bits.
 * @return  The number, by the Box-Muller transform; one beyond TOLERANCE_SIGMAS is drawn again, so a part never lies
 *          outside the tolerance it was given. The transform uses the math library, so the last digits may differ
 *          between platforms.
 */
double DrawStandardNormal(std::mt19937_64 &engine) {
    while (true) {
        // One minus the uniform number lies in (0, 1], which the logarithm accepts
        const double radius = std::sqrt(-2.0 * std::log(1.0 - DrawUniform(engine)));
        const double angle = 2.0 * std::numbers::pi * DrawUniform(engine);
        const double normal = radius * std::cos(angle);
        if (std::abs(normal) <= TOLERANCE_SIGMAS) {
            return normal;
        }
    }
}

/**
 * @brief   Draws the underlying number of a tolerance, before the tolerance scales it.
 * @param[in,out] engine        Source of the bits.
 * @param[in] distribution      How the values spread.
 * @return  A uniform number in [0, 1) for the uniform distribution, or a standard normal within TOLERANCE_SIGMAS for
 *          the Gaussian one. Parts that draw together share this number, each scaling it by its own tolerance.
 */
double DrawToleranceQuantile(std::mt19937_64 &engine, const ToleranceDistribution distribution) {
    if (distribution == ToleranceDistribution::UNIFORM) {
        return DrawUniform(engine);
    }
    return DrawStandardNormal(engine);
}

/**
 * @brief   Turns an underlying draw into the factor a value is multiplied by.
 * @param[in] quantile            The underlying draw, as DrawToleranceQuantile() gives it.
 * @param[in] distribution        How the values spread.
 * @param[in] tolerance_percent   Tolerance in percent.
 * @return  A factor from 1 - tolerance to 1 + tolerance.
 */
double
FactorFromQuantile(const double quantile, const ToleranceDistribution distribution, const double tolerance_percent) {
    const double fraction = tolerance_percent / PERCENT;
    if (distribution == ToleranceDistribution::UNIFORM) {
        return 1.0 + fraction * (2.0 * quantile - 1.0);
    }
    return 1.0 + fraction * quantile / TOLERANCE_SIGMAS;
}

/**
 * @brief   Draws the factor a value is multiplied by.
 * @param[in,out] engine            Source of the bits.
 * @param[in] distribution          How the values spread.
 * @param[in] tolerance_percent     Tolerance in percent.
 * @return  A factor from 1 - tolerance to 1 + tolerance.
 */
double
DrawToleranceFactor(std::mt19937_64 &engine, const ToleranceDistribution distribution, const double tolerance_percent) {
    return FactorFromQuantile(DrawToleranceQuantile(engine, distribution), distribution, tolerance_percent);
}

/**
 * @brief   Tells whether a part takes another value in each Monte Carlo run.
 * @param[in] part  Part to look at.
 * @return  True for a part with a tolerance; a voltage source only counts while it is a DC one, since the other
 *          waveforms do not use its value.
 */
bool IsVaried(const Component &part) {
    if (!part.HasTolerance() || !part.SupportsTolerance()) {
        return false;
    }
    if (part.GetType() == ComponentType::VOLTAGE_SOURCE) {
        return static_cast<const Source &>(part).GetSourceType() == Source::SourceType::DC;
    }
    return true;
}

/**
 * @brief   Lists the parts the runs vary.
 * @param[in] circuit  Circuit to look in.
 * @return  The parts of the circuit itself with a tolerance, in circuit order.
 */
std::vector<const Component *> FindVariedParts(const Circuit &circuit) {
    std::vector<const Component *> parts;
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        if (IsVaried(*entry.Part)) {
            parts.push_back(entry.Part);
        }
    }
    return parts;
}

/**
 * @brief   Looks for parts with a tolerance inside the blocks of the circuit.
 * @param[in] circuit  Circuit to look in.
 * @return  The reason a run is refused, naming the block and the parts, or no value when no block holds one.
 */
std::optional<std::string> FindBlockTolerance(const Circuit &circuit) {
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        if (entry.Part->GetType() != ComponentType::SUBCIRCUIT) {
            continue;
        }
        const auto &instance = static_cast<const SubcircuitInstance &>(*entry.Part);
        const auto definition = circuit.FindSubcircuit(instance.GetDefinitionName());
        if (!definition) {
            continue;
        }
        std::vector<std::string> names;
        CollectBlockTolerances(circuit, definition->Body, names, 0);
        if (names.empty()) {
            continue;
        }
        std::string list = names.front();
        for (std::size_t index = 1; index < names.size(); ++index) {
            list += ", " + names[index];
        }
        return std::format("The block {} holds parts with a tolerance ({}), which Monte Carlo does not vary yet; clear "
                           "their tolerance or take the parts out of the block",
                           entry.Part->GetName(),
                           list);
    }
    return std::nullopt;
}

/**
 * @brief   Gives every part of one kind the same tolerance, or takes it from them all.
 * @param[in] parts    Parts to look through.
 * @param[in] type     Kind of part to change.
 * @param[in] percent  The tolerance, or no value to clear it.
 * @return  How many parts were set, which are those of that kind.
 */
std::size_t
SetTolerances(std::span<Component *const> parts, const ComponentType type, const std::optional<double> percent) {
    std::size_t changed = 0;
    for (Component *part : parts) {
        if (part->GetType() != type || !part->SupportsTolerance()) {
            continue;
        }
        if (percent) {
            part->SetTolerance(*percent);
        } else {
            part->ClearTolerance();
        }
        ++changed;
    }
    return changed;
}

/**
 * @brief   Checks what a Monte Carlo run needs before it starts.
 * @param[in] circuit   Circuit to run.
 * @param[in] settings  Number of runs and the distribution.
 * @return  The reason it cannot run, or no value: a number of runs out of range, a block with toleranced parts, or no
 *          part with a tolerance at all.
 */
std::optional<std::string> CheckMonteCarlo(const Circuit &circuit, const MonteCarloSettings &settings) {
    if (settings.Runs < MIN_MONTE_CARLO_RUNS || settings.Runs > MAX_MONTE_CARLO_RUNS) {
        return std::format("Monte Carlo makes {} to {} runs", MIN_MONTE_CARLO_RUNS, MAX_MONTE_CARLO_RUNS);
    }
    if (const std::optional<std::string> block = FindBlockTolerance(circuit)) {
        return block;
    }
    if (FindVariedParts(circuit).empty()) {
        return "No part has a tolerance; set one in the properties of a resistor, capacitor, inductor or DC voltage "
               "source, or with Set tolerance of all in the Monte Carlo settings";
    }
    return std::nullopt;
}

/**
 * @brief   Builds the circuit of one run.
 * @param[in] circuit   Circuit to vary.
 * @param[in] settings  The seed and the distribution.
 * @param[in] run       Number of the run: 0 is the nominal one, which keeps every value, and 1 or more draw them.
 * @return  The circuit with a copy of each toleranced part at its drawn value in place of the original, so every
 *          reading that uses the value of a part sees the value the run had, and those values in the order of
 *          FindVariedParts().
 */
MonteCarloCircuit BuildMonteCarloCircuit(const Circuit &circuit, const MonteCarloSettings &settings, const int run) {
    MonteCarloCircuit built;
    std::mt19937_64 engine = MakeRunEngine(settings.Seed, run);
    // A Latin hypercube places one draw of this run in each dimension's stratum; the dimensions are the match groups
    std::vector<double> dimension_quantiles;
    std::vector<std::size_t> part_dimension;
    if (settings.Sampling == MonteCarloSampling::LATIN_HYPERCUBE && run > 0) {
        const Hypercube cube = MakeHypercube(circuit, settings);
        part_dimension = cube.PartDimension;
        const double strata = static_cast<double>(settings.Runs);
        for (const std::vector<int> &order : cube.Permutations) {
            const double uniform =
                (static_cast<double>(order[static_cast<std::size_t>(run - 1)]) + DrawUniform(engine)) / strata;
            dimension_quantiles.push_back(
                settings.Distribution == ToleranceDistribution::UNIFORM
                    ? uniform
                    : std::clamp(InverseNormalCdf(uniform), -TOLERANCE_SIGMAS, TOLERANCE_SIGMAS));
        }
    }
    // Parts of a match group share the draw of the first of them, so they move together, each within its own tolerance
    std::map<std::string, double> group_quantiles;
    std::size_t varied_index = 0;
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        if (!IsVaried(*entry.Part)) {
            built.Simulated.Add(*entry.Part, entry.Nodes);
            continue;
        }
        std::unique_ptr<Component> copy = entry.Part->Clone();
        if (run > 0) {
            double quantile = 0.0;
            if (settings.Sampling == MonteCarloSampling::LATIN_HYPERCUBE) {
                quantile = dimension_quantiles[part_dimension[varied_index]];
            } else {
                const std::string &group = entry.Part->GetMatchGroup();
                const auto shared = group_quantiles.find(group);
                if (!group.empty() && shared != group_quantiles.end()) {
                    quantile = shared->second;
                } else {
                    quantile = DrawToleranceQuantile(engine, settings.Distribution);
                    if (!group.empty()) {
                        group_quantiles.emplace(group, quantile);
                    }
                }
            }
            const double factor =
                FactorFromQuantile(quantile, settings.Distribution, entry.Part->GetTolerance().value_or(0.0));
            copy->SetValue(entry.Part->GetValue() * factor);
        }
        ++varied_index;
        built.Values.push_back(copy->GetValue());
        built.Simulated.Add(*copy, entry.Nodes);
        built.Parts.push_back(std::move(copy));
    }
    built.Simulated.AddDefinitionsOf(circuit);
    return built;
}

/**
 * @brief   Names a distribution as the settings panel and the file show it.
 * @param[in] distribution  Distribution to name.
 * @return  "Gaussian" or "Uniform".
 */
const char *GetDistributionName(const ToleranceDistribution distribution) {
    switch (distribution) {
    case ToleranceDistribution::GAUSSIAN:
        return "Gaussian";
    case ToleranceDistribution::UNIFORM:
        return "Uniform";
    default:
        return "";
    }
}

/**
 * @brief   Names a sampling as the settings panel shows it.
 * @param[in] sampling  Sampling to name.
 * @return  "Random" or "Latin hypercube".
 */
const char *GetSamplingName(const MonteCarloSampling sampling) {
    switch (sampling) {
    case MonteCarloSampling::RANDOM:
        return "Random";
    case MonteCarloSampling::LATIN_HYPERCUBE:
        return "Latin hypercube";
    default:
        return "";
    }
}

} // namespace Core
