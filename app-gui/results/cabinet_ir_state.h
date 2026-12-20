/**
 * @file    cabinet_ir_state.h
 * @brief   Session state holding the loaded cabinet/amp impulse response and its bypass toggle.
 */

#ifndef IMCSIM_CABINET_IR_STATE_H
#define IMCSIM_CABINET_IR_STATE_H

#include "simulation/impulse_response.h"
#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>

namespace GUI {

/**
 * @class   CabinetIrState
 * @brief   Owns the optional cabinet/amp impulse response shared between audio audition and WAV export.
 * @details Initializes with the bundled CC0 4x12 British cabinet IR loaded but bypassed so default circuits sound
 *          uncolored until the user enables convolution.
 */
class CabinetIrState {
public:
    CabinetIrState();

    // Inspection
    bool HasIr() const;
    bool IsEnabled() const;
    bool IsBuiltIn() const;
    const Core::ImpulseResponse *GetIr() const;
    const Core::ImpulseResponse *GetActiveIr() const;
    const std::string &GetDisplayName() const;
    std::size_t GetRevision() const;

    // Mutation
    void SetEnabled(bool enabled);
    [[nodiscard]] std::expected<void, std::string> LoadFromFile(const std::filesystem::path &path);
    [[nodiscard]] std::expected<void, std::string> LoadDefault();
    void Clear();

private:
    std::optional<Core::ImpulseResponse> m_Ir;
    bool m_IsEnabled = false;
    std::size_t m_Revision = 1;
};

// Formatting
std::string FormatCabinetIrSummary(const Core::ImpulseResponse &ir);

} // namespace GUI

#endif // IMCSIM_CABINET_IR_STATE_H
