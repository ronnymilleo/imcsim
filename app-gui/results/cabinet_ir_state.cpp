/**
 * @file    cabinet_ir_state.cpp
 * @brief   Session state holding the loaded cabinet/amp impulse response and its bypass toggle.
 */

#include "results/cabinet_ir_state.h"

#include <cmath>
#include <format>
#include <utility>

namespace GUI {

namespace {

std::string FormatSampleRateLabel(const int sample_rate_hz) {
    if (sample_rate_hz % 1000 == 0) {
        return std::format("{} kHz", sample_rate_hz / 1000);
    }
    if (sample_rate_hz % 100 == 0) {
        return std::format("{:.1f} kHz", static_cast<double>(sample_rate_hz) / 1000.0);
    }
    return std::format("{} Hz", sample_rate_hz);
}

} // namespace

/**
 * @brief   Constructs the state with the bundled default cabinet IR loaded and bypassed.
 */
CabinetIrState::CabinetIrState() {
    auto default_ir = Core::LoadDefaultCabinetIr();
    if (default_ir) {
        m_Ir = std::move(*default_ir);
    }
}

/**
 * @brief   Reports whether an impulse response is currently loaded.
 * @return  True when either the built-in or a user-loaded IR is present.
 */
bool CabinetIrState::HasIr() const {
    return m_Ir.has_value();
}

/**
 * @brief   Reports whether cabinet IR convolution is currently enabled.
 * @return  True when convolution is switched on and an IR is loaded.
 */
bool CabinetIrState::IsEnabled() const {
    return m_Ir.has_value() && m_IsEnabled;
}

/**
 * @brief   Reports whether the currently loaded IR is the bundled default cabinet asset.
 * @return  True when an IR is loaded and marked `IsBuiltIn`.
 */
bool CabinetIrState::IsBuiltIn() const {
    return m_Ir.has_value() && m_Ir->IsBuiltIn;
}

/**
 * @brief   Returns the loaded impulse response regardless of bypass state.
 * @return  Non-owning pointer to the IR, or null when cleared.
 */
const Core::ImpulseResponse *CabinetIrState::GetIr() const {
    return m_Ir ? &*m_Ir : nullptr;
}

/**
 * @brief   Returns the loaded impulse response only when convolution is enabled.
 * @return  Non-owning pointer to the active IR, or null when bypassed or cleared.
 */
const Core::ImpulseResponse *CabinetIrState::GetActiveIr() const {
    return (m_Ir && m_IsEnabled) ? &*m_Ir : nullptr;
}

/**
 * @brief   Returns the display name of the loaded impulse response.
 * @return  The IR name, or an empty string when no IR is loaded.
 */
const std::string &CabinetIrState::GetDisplayName() const {
    static const std::string empty;
    return m_Ir ? m_Ir->Name : empty;
}

/**
 * @brief   Returns a monotonically increasing counter incremented whenever the loaded IR changes.
 * @return  Current revision counter for cache invalidation.
 */
std::size_t CabinetIrState::GetRevision() const {
    return m_Revision;
}

/**
 * @brief   Enables or bypasses cabinet IR convolution. Ignored (forced false) when no IR is loaded.
 * @param[in] enabled  True to apply convolution, false to bypass.
 */
void CabinetIrState::SetEnabled(const bool enabled) {
    m_IsEnabled = m_Ir.has_value() && enabled;
}

/**
 * @brief   Loads a user WAV impulse response file, enabling convolution and incrementing the revision on success.
 * @details Preserves the previous IR and enabled state if loading or validation fails.
 * @param[in] path  Path to the WAV impulse response file.
 * @return  Empty value on success, or an error message on failure.
 */
std::expected<void, std::string> CabinetIrState::LoadFromFile(const std::filesystem::path &path) {
    auto loaded = Core::LoadImpulseResponseFile(path);
    if (!loaded) {
        return std::unexpected(loaded.error());
    }
    m_Ir = std::move(*loaded);
    m_IsEnabled = true;
    ++m_Revision;
    return {};
}

/**
 * @brief   Restores the bundled default CC0 cabinet IR, enables convolution, and increments the revision.
 * @return  Empty value on success, or an error message if decoding fails.
 */
std::expected<void, std::string> CabinetIrState::LoadDefault() {
    auto loaded = Core::LoadDefaultCabinetIr();
    if (!loaded) {
        return std::unexpected(loaded.error());
    }
    m_Ir = std::move(*loaded);
    m_IsEnabled = true;
    ++m_Revision;
    return {};
}

/**
 * @brief   Unloads the current impulse response, disables convolution, and increments the revision.
 */
void CabinetIrState::Clear() {
    if (!m_Ir && !m_IsEnabled) {
        return;
    }
    m_Ir.reset();
    m_IsEnabled = false;
    ++m_Revision;
}

/**
 * @brief   Formats a compact single-line summary of an impulse response for display in the audio strip.
 * @param[in] ir  Impulse response to summarize.
 * @return  Text such as `"4x12 British (Greenback SM57) (48 kHz, 199 ms)"`.
 */
std::string FormatCabinetIrSummary(const Core::ImpulseResponse &ir) {
    const double duration_ms =
        ir.SampleRateHz > 0 ? 1000.0 * static_cast<double>(ir.Samples.size()) / static_cast<double>(ir.SampleRateHz)
                            : 0.0;
    const long rounded_ms = std::lround(duration_ms);
    return std::format("{} ({}, {} ms)", ir.Name, FormatSampleRateLabel(ir.SampleRateHz), rounded_ms);
}

} // namespace GUI
