/**
 * @file    link_budget_window.h
 * @brief   Window that works out an RF chain and a radio link in closed form while the user types, with no simulation.
 */

#ifndef IMCSIM_LINK_BUDGET_WINDOW_H
#define IMCSIM_LINK_BUDGET_WINDOW_H

#include "base/value_field.h"
#include "circuit/link_budget.h"
#include "circuit/rf_cascade.h"
#include "windows/app_window.h"
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace GUI {

class Schematic;

/**
 * @class   LinkBudgetWindow
 * @brief   Edits a chain of RF stages and shows its cascade, then the budget of a link received through it.
 * @details The chain and the link live in the window for the session: they belong to no schematic and are not
 *          saved. The receiver takes the noise figure of the chain unless the user types one. The window starts
 *          closed and floats; Tools > Link Budget opens it.
 */
class LinkBudgetWindow : public AppWindow {
public:
    explicit LinkBudgetWindow(Schematic *schematic = nullptr);
    ~LinkBudgetWindow() override = default;

    // Chain
    std::span<const Core::RfStage> GetStages() const;
    void SetStages(std::vector<Core::RfStage> stages);
    bool ImportFromSchematic();
    std::optional<double> GetImportedSupplyCurrentAmps() const;
    std::optional<double> GetImportedLoPhaseNoiseDbcHz() const;

private:
    Schematic *m_Schematic = nullptr;
    std::vector<Core::RfStage> m_Stages;
    std::optional<double> m_ImportedSupplyCurrentAmps;
    std::optional<double> m_ImportedLoPhaseNoiseDbcHz;
    std::optional<double> m_ImportedLoPhaseNoiseOffsetHz;
    std::string m_ImportMessage;
    Core::LinkSettings m_Link;
    bool m_IsNoiseFigureFromChain = true; ///< Whether the receiver takes the noise figure of the chain.
    ValueField m_Distance;
    ValueField m_Frequency;
    ValueField m_Bandwidth;

    void Draw() override;
    void DrawLink(const std::expected<Core::Cascade, std::string> &cascade);
    void DrawPath();
    void DrawReceiver(const std::expected<Core::Cascade, std::string> &cascade);
    void DrawTransmitter();
    void LoadPathFields();
};

} // namespace GUI

#endif // IMCSIM_LINK_BUDGET_WINDOW_H
