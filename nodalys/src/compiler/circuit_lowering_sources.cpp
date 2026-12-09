/**
 * @file    circuit_lowering_sources.cpp
 * @brief   Lowers transfer-function and behavioral RF source CircuitElementSpec variants inside CircuitCompiler.
 */

#include "compiler/circuit_compiler.h"

#include "devices/sources/laplace_device.h"
#include "devices/sources/rf_block_device.h"
#include "devices/sources/z_domain_device.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <format>
#include <memory>
#include <numeric>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Nodalys {

namespace {

bool IsFinitePositive(const double value) {
    return std::isfinite(value) && value > 0.0;
}

bool IsFiniteNonNegative(const double value) {
    return std::isfinite(value) && value >= 0.0;
}

bool IsFiniteVector(const std::vector<double> &values) {
    return std::ranges::all_of(values, [](const double value) { return std::isfinite(value); });
}

void TrimTrailingZeros(std::vector<double> &coeffs, const std::size_t min_size = 0) {
    while (coeffs.size() > min_size && coeffs.back() == 0.0) {
        coeffs.pop_back();
    }
}

std::expected<LaplaceSourceParameters, std::string> NormalizeLaplaceParameters(LaplaceSourceParameters params) {
    if (!IsFiniteVector(params.Numerator) || !IsFiniteVector(params.Denominator)) {
        return std::unexpected("transfer function coefficients must be finite numbers");
    }
    TrimTrailingZeros(params.Denominator);
    if (params.Denominator.empty()) {
        return std::unexpected("transfer function denominator must have at least one non-zero coefficient");
    }
    TrimTrailingZeros(params.Numerator);
    if (params.Numerator.size() > params.Denominator.size()) {
        return std::unexpected(
            std::format("transfer function is improper (numerator degree {} exceeds denominator degree {})",
                        params.Numerator.size() - 1,
                        params.Denominator.size() - 1));
    }
    return params;
}

std::expected<ZDomainSourceParameters, std::string> NormalizeZDomainParameters(ZDomainSourceParameters params) {
    if (!IsFinitePositive(params.SampleRateHz)) {
        return std::unexpected("Z-domain sample rate must be finite and positive");
    }
    if (!IsFiniteVector(params.Numerator) || !IsFiniteVector(params.Denominator)) {
        return std::unexpected("Z-domain transfer function coefficients must be finite numbers");
    }
    if (params.Denominator.empty() || params.Denominator.front() == 0.0) {
        return std::unexpected("Z-domain denominator must be non-empty with a non-zero leading coefficient a0");
    }
    TrimTrailingZeros(params.Numerator);
    TrimTrailingZeros(params.Denominator, 1);
    return params;
}

bool IsValidDecibels(const double decibels) {
    return std::isfinite(decibels) && std::isfinite(std::pow(10.0, decibels / 10.0));
}

bool IsValidOptionalDecibels(const std::optional<double> &decibels) {
    return !decibels || IsValidDecibels(*decibels);
}

std::optional<std::string> CheckRfGainAndPorts(const RfBlockParameters &p) {
    if (!IsValidDecibels(p.GainDecibels)) {
        return "gain must be a finite number";
    }
    if (!IsFiniteNonNegative(p.NoiseFigureDecibels) || !IsValidDecibels(p.NoiseFigureDecibels)) {
        return "noise figure must be finite and non-negative";
    }
    if (!IsFinitePositive(p.InputImpedanceOhms)) {
        return "input impedance must be positive";
    }
    if (!IsFinitePositive(p.OutputImpedanceOhms)) {
        return "output impedance must be positive";
    }
    return std::nullopt;
}

std::optional<std::string> CheckRfLinearityAndBias(const RfBlockParameters &p) {
    if (!IsValidOptionalDecibels(p.InputP1dBDbm)) {
        return "input P1dB must be finite when set";
    }
    if (!IsValidOptionalDecibels(p.InputIip3Dbm)) {
        return "input IIP3 must be finite when set";
    }
    if (p.LoPhaseNoiseDbcHz && !std::isfinite(*p.LoPhaseNoiseDbcHz)) {
        return "LO phase noise must be finite when set";
    }
    if (!IsFinitePositive(p.LoPhaseNoiseOffsetHz)) {
        return "LO phase noise offset frequency must be positive";
    }
    if (!IsFiniteNonNegative(p.SupplyCurrentAmps)) {
        return "supply current must be non-negative";
    }
    return std::nullopt;
}

/**
 * @brief   Checks the datasheet parameters of an RF IC block before building its device.
 * @param[in] p  Parameters of the RF block.
 * @return  What is wrong, or nothing when the block can be simulated.
 */
std::optional<std::string> CheckRfBlock(const RfBlockParameters &p) {
    if (const std::optional<std::string> problem = CheckRfGainAndPorts(p)) {
        return problem;
    }
    return CheckRfLinearityAndBias(p);
}

} // namespace

void CircuitCompiler::Lower(const LaplaceSourceSpec &spec) {
    const std::expected<LaplaceSourceParameters, std::string> normalized = NormalizeLaplaceParameters(spec.Params);
    if (!normalized) {
        m_Errors.push_back(std::format("{}: {}", spec.Name, normalized.error()));
        return;
    }
    const int out_pos = MapNode(spec.OutPos);
    const int out_neg = MapNode(spec.OutNeg);
    const int ctrl_pos = MapNode(spec.CtrlPos);
    const int ctrl_neg = MapNode(spec.CtrlNeg);
    const std::size_t order = normalized->Denominator.size() - 1;
    std::vector<int> state_unknowns;
    state_unknowns.reserve(order);
    if (order > 0) {
        MarkDynamic(out_pos);
        MarkDynamic(out_neg);
    }
    for (std::size_t k = 0; k < order; ++k) {
        const int state = AllocateBranch();
        MarkDynamic(state);
        state_unknowns.push_back(state);
    }
    const int output_branch = spec.IsVoltage ? AllocateBranch() : -1;
    Device *dev = AddDevice(std::make_unique<LaplaceSourceDevice>(out_pos,
                                                                  out_neg,
                                                                  ctrl_pos,
                                                                  ctrl_neg,
                                                                  output_branch,
                                                                  std::move(state_unknowns),
                                                                  spec.IsVoltage,
                                                                  *normalized));
    RegisterElement(spec.Name, dev);
}

void CircuitCompiler::Lower(const RfBlockSpec &spec) {
    if (const std::optional<std::string> problem = CheckRfBlock(spec.Params)) {
        m_Errors.push_back(std::format("{}: {}", spec.Name, *problem));
        return;
    }
    Device *dev = AddDevice(std::make_unique<RfBlockDevice>(MapNode(spec.InNode),
                                                            MapNode(spec.OutNode),
                                                            MapNode(spec.RefNode),
                                                            spec.Params));
    RegisterElementAlias(spec.Name, dev);
    AddCurrentReadout(spec.Name + ".IN", {{dev, 0}});
    AddCurrentReadout(spec.Name + ".OUT", {{dev, 1}});
    AddNoiseGroup(spec.Name, {dev});
}

void CircuitCompiler::Lower(const ZDomainSourceSpec &spec) {
    const std::expected<ZDomainSourceParameters, std::string> normalized = NormalizeZDomainParameters(spec.Params);
    if (!normalized) {
        m_Errors.push_back(std::format("{}: {}", spec.Name, normalized.error()));
        return;
    }
    const double den_sum = std::accumulate(normalized->Denominator.begin(), normalized->Denominator.end(), 0.0);
    const bool needs_branch = spec.IsVoltage || std::fabs(den_sum) == 0.0;
    const int output_branch = needs_branch ? AllocateBranch() : -1;
    Device *dev = AddDevice(std::make_unique<ZDomainSourceDevice>(MapNode(spec.OutPos),
                                                                  MapNode(spec.OutNeg),
                                                                  MapNode(spec.CtrlPos),
                                                                  MapNode(spec.CtrlNeg),
                                                                  output_branch,
                                                                  spec.IsVoltage,
                                                                  *normalized));
    RegisterElement(spec.Name, dev);
}

} // namespace Nodalys
