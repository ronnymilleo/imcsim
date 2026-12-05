/**
 * @file    two_tone_measures_panel.cpp
 * @brief   Controls and readouts for single-point two-tone HB metrics: IM3, IIP3/OIP3 and mixer conversion gain.
 */

#include "windows/output_tabs/two_tone_measures_panel.h"

#include "base/theme.h"
#include "circuit/circuit.h"
#include "circuit/components/source.h"
#include "imgui.h"
#include "schematic/probing.h"
#include "simulation/check_harmonic_balance.h"
#include "spice/spice_value.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace GUI {

namespace {

constexpr float COMBO_WIDTH_SCALE = 11.0f;
constexpr float IMPEDANCE_WIDTH_SCALE = 7.0f;
constexpr int GAIN_DECIMALS = 2;

struct SignalOption {
    std::string Id;
    std::string Label;
    std::vector<std::complex<double>> Phasors;
    bool IsMeasured = false;
    bool IsSource = false;
    double SourceAmplitude = 0.0;
    int SourceTone = 0;
};

std::vector<std::complex<double>>
ReadBranchPhasors(const Core::HarmonicBalance &result, const int pos_node, const int neg_node) {
    const std::size_t bins = result.Frequencies.size();
    std::vector<std::complex<double>> phasors(bins, {0.0, 0.0});
    const auto pos = static_cast<std::size_t>(pos_node);
    const auto neg = static_cast<std::size_t>(neg_node);
    for (std::size_t k = 0; k < bins; ++k) {
        const std::complex<double> vp =
            (pos_node > 0 && pos < result.NodePhasors.size()) ? result.NodePhasors[pos][k] : std::complex<double>{};
        const std::complex<double> vn =
            (neg_node > 0 && neg < result.NodePhasors.size()) ? result.NodePhasors[neg][k] : std::complex<double>{};
        phasors[k] = vp - vn;
    }
    return phasors;
}

int DetectSourceTone(const double frequency, const Core::HarmonicBalance &result) {
    if (result.SecondToneFrequency && Core::FindHarmonicNumber(frequency, *result.SecondToneFrequency) == 1) {
        return 1;
    }
    return 0;
}

void AppendSourceSignals(const Core::HarmonicBalance &result,
                         Schematic &schematic,
                         std::vector<SignalOption> &options) {
    for (const Core::CircuitEntry &entry : schematic.GetCircuit().GetEntries()) {
        if (entry.Part == nullptr || entry.Part->GetType() != Core::ComponentType::VOLTAGE_SOURCE
            || entry.Nodes.size() < 2) {
            continue;
        }
        const auto &source = static_cast<const Core::Source &>(*entry.Part);
        if (source.GetSourceType() != Core::Source::SourceType::AC || source.GetAC().Amplitude <= 0.0) {
            continue;
        }
        const int tone = DetectSourceTone(source.GetAC().Frequency, result);
        const std::string name = entry.Part->GetName();
        options.push_back({.Id = "src:" + name,
                           .Label = std::format("{} (Tone {})", name, tone + 1),
                           .Phasors = ReadBranchPhasors(result, entry.Nodes[0], entry.Nodes[1]),
                           .IsMeasured = false,
                           .IsSource = true,
                           .SourceAmplitude = source.GetAC().Amplitude,
                           .SourceTone = tone});
    }
}

std::vector<SignalOption> CollectSignalOptions(const Core::HarmonicBalance &result, Schematic &schematic) {
    std::vector<SignalOption> options;
    for (std::size_t node = 1; node < result.NodePhasors.size(); ++node) {
        if (!schematic.GetMeasurements().IsVoltageMeasured(static_cast<int>(node))) {
            continue;
        }
        const std::string label = GetVoltageLabel(schematic.GetConnectivity(), static_cast<int>(node));
        options.push_back(
            {.Id = "v:" + label, .Label = label, .Phasors = result.NodePhasors[node], .IsMeasured = true});
    }
    AppendSourceSignals(result, schematic, options);
    return options;
}

const SignalOption *FindSignalOption(const std::span<const SignalOption> options, const std::string_view id) {
    for (const SignalOption &option : options) {
        if (option.Id == id) {
            return &option;
        }
    }
    return options.empty() ? nullptr : &options.front();
}

const SignalOption *PickDefaultRfSource(const std::span<const SignalOption> options) {
    const SignalOption *best = nullptr;
    for (const SignalOption &option : options) {
        if (!option.IsSource) {
            continue;
        }
        if (best == nullptr || option.SourceAmplitude < best->SourceAmplitude) {
            best = &option;
        }
    }
    return best != nullptr ? best : (options.empty() ? nullptr : &options.front());
}

const SignalOption *PickDefaultOutputSignal(const std::span<const SignalOption> options) {
    const SignalOption *last_measured = nullptr;
    for (const SignalOption &option : options) {
        if (option.IsMeasured) {
            last_measured = &option;
        }
    }
    return last_measured != nullptr ? last_measured : (options.empty() ? nullptr : &options.front());
}

void DrawSignalCombo(const char *label,
                     const std::span<const SignalOption> options,
                     std::string &selected_id,
                     const float width) {
    const SignalOption *current = FindSignalOption(options, selected_id);
    if (current != nullptr) {
        selected_id = current->Id;
    }
    ImGui::SetNextItemWidth(width);
    const char *preview = current != nullptr ? current->Label.c_str() : "";
    if (ImGui::BeginCombo(label, preview)) {
        for (const SignalOption &option : options) {
            if (ImGui::Selectable(option.Label.c_str(), option.Id == selected_id)) {
                selected_id = option.Id;
            }
        }
        ImGui::EndCombo();
    }
}

bool HasThirdOrderProducts(const std::span<const Core::MixingProduct> products) {
    const Core::MixingProduct low_pos{2, -1};
    const Core::MixingProduct low_neg{-2, 1};
    const Core::MixingProduct high_pos{-1, 2};
    const Core::MixingProduct high_neg{1, -2};
    return std::ranges::any_of(products, [&](const Core::MixingProduct product) {
        return product == low_pos || product == low_neg || product == high_pos || product == high_neg;
    });
}

std::string FormatOptionalDb(const std::optional<double> value, const char *unit) {
    if (!value) {
        return "--";
    }
    return std::format("{} {}", Core::FormatFixed(*value, GAIN_DECIMALS), unit);
}

void DrawConversionSection(const Core::HarmonicBalance &result,
                           const std::span<const SignalOption> options,
                           std::string &input_id,
                           std::string &output_id,
                           int &rf_tone,
                           Core::ConversionSideband &sideband,
                           const float font_size) {
    const float combo_width = font_size * COMBO_WIDTH_SCALE;
    ImGui::TextUnformatted("Mixer conversion gain");
    DrawSignalCombo("RF input##conv_rf", options, input_id, combo_width);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(font_size * 6.5f);
    const char *tone_items[] = {"Tone 1", "Tone 2"};
    ImGui::Combo("RF tone##conv_tone", &rf_tone, tone_items, 2);
    ImGui::SameLine();
    DrawSignalCombo("IF output##conv_if", options, output_id, combo_width);
    ImGui::SameLine();
    int sideband_index = sideband == Core::ConversionSideband::SUM ? 1 : 0;
    ImGui::SetNextItemWidth(font_size * 8.0f);
    const char *sideband_items[] = {"|f1 - f2| (diff)", "f1 + f2 (sum)"};
    if (ImGui::Combo("IF product##conv_side", &sideband_index, sideband_items, 2)) {
        sideband = sideband_index == 1 ? Core::ConversionSideband::SUM : Core::ConversionSideband::DIFFERENCE;
    }

    const SignalOption *conv_rf = FindSignalOption(options, input_id);
    const SignalOption *conv_if = FindSignalOption(options, output_id);
    if (conv_rf == nullptr || conv_if == nullptr) {
        return;
    }
    if (const std::optional<Core::MixerConversionGain> gain = Core::ComputeMixerConversionGain(conv_rf->Phasors,
                                                                                               conv_if->Phasors,
                                                                                               result.Frequencies,
                                                                                               result.Products,
                                                                                               rf_tone,
                                                                                               sideband)) {
        ImGui::TextColored(GetPalette().Accent,
                           "RF %sHz -> IF %sHz: voltage conversion gain %s dB (loss %s dB)",
                           Core::FormatValue(gain->InputFrequencyHertz).c_str(),
                           Core::FormatValue(gain->OutputFrequencyHertz).c_str(),
                           Core::FormatFixed(gain->VoltageGainDecibels, GAIN_DECIMALS).c_str(),
                           Core::FormatFixed(-gain->VoltageGainDecibels, GAIN_DECIMALS).c_str());
        return;
    }
    ImGui::TextDisabled("Conversion gain unavailable for this RF tone and product");
}

void DrawInterceptSection(const Core::HarmonicBalance &result,
                          const std::span<const SignalOption> options,
                          std::string &input_id,
                          std::string &output_id,
                          double &reference_ohms,
                          const float font_size) {
    if (!HasThirdOrderProducts(result.Products)) {
        return;
    }
    const float combo_width = font_size * COMBO_WIDTH_SCALE;
    ImGui::Spacing();
    ImGui::TextUnformatted("Single-point IM3 & IP3");
    DrawSignalCombo("Input##ip3_in", options, input_id, combo_width);
    ImGui::SameLine();
    DrawSignalCombo("Output##ip3_out", options, output_id, combo_width);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(font_size * IMPEDANCE_WIDTH_SCALE);
    if (ImGui::InputDouble("Z0 (ohm)##ip3_z0", &reference_ohms, 0.0, 0.0, "%.1f")) {
        reference_ohms = std::clamp(reference_ohms, 1.0, 1e6);
    }

    const SignalOption *ip3_in = FindSignalOption(options, input_id);
    const SignalOption *ip3_out = FindSignalOption(options, output_id);
    if (ip3_in == nullptr || ip3_out == nullptr) {
        return;
    }
    if (const std::optional<Core::SinglePointIntercept> ip3 = Core::ComputeSinglePointIntercept(ip3_in->Phasors,
                                                                                                ip3_out->Phasors,
                                                                                                result.Products,
                                                                                                reference_ohms,
                                                                                                reference_ohms)) {
        ImGui::TextColored(GetPalette().Accent,
                           "IM3 (2,-1): %s | (-1,2): %s | IIP3: %s | OIP3: %s",
                           FormatOptionalDb(ip3->Im3LowDbc, "dBc").c_str(),
                           FormatOptionalDb(ip3->Im3HighDbc, "dBc").c_str(),
                           FormatOptionalDb(ip3->InputInterceptDbm, "dBm").c_str(),
                           FormatOptionalDb(ip3->OutputInterceptDbm, "dBm").c_str());
        return;
    }
    ImGui::TextDisabled("Single-point IP3 requires non-zero fundamental output on both tones");
}

} // namespace

/**
 * @brief   Draws mixer conversion gain and single-point IM3/IIP3/OIP3 controls and readouts.
 * @param[in] result_version  Version token used to reset default signal picks only when a new run arrives.
 * @param[in] result          Solved two-tone harmonic balance result.
 * @param[in] schematic       Schematic providing measured voltage labels and AC sources.
 */
void TwoToneMeasuresPanel::Draw(const std::size_t result_version,
                                const Core::HarmonicBalance &result,
                                Schematic &schematic) {
    const std::vector<SignalOption> options = CollectSignalOptions(result, schematic);
    if (options.empty()) {
        return;
    }
    if (m_SyncedVersion != result_version) {
        m_SyncedVersion = result_version;
        if (const SignalOption *rf = PickDefaultRfSource(options)) {
            m_ConversionInputId = rf->Id;
            m_ConversionRfTone = rf->IsSource ? rf->SourceTone : 1;
        }
        if (const SignalOption *out = PickDefaultOutputSignal(options)) {
            m_ConversionOutputId = out->Id;
            m_InterceptOutputId = out->Id;
        }
        const auto measured_it = std::ranges::find_if(options, &SignalOption::IsMeasured);
        m_InterceptInputId = (measured_it != options.end()) ? measured_it->Id : options.front().Id;
    }

    const float font_size = ImGui::GetFontSize();
    ImGui::Spacing();
    ImGui::SeparatorText("Two-tone measurements");
    DrawConversionSection(result,
                          options,
                          m_ConversionInputId,
                          m_ConversionOutputId,
                          m_ConversionRfTone,
                          m_ConversionSideband,
                          font_size);
    DrawInterceptSection(result, options, m_InterceptInputId, m_InterceptOutputId, m_ReferenceOhms, font_size);
}

} // namespace GUI
