/**
 * @file    changeover_switch_tests.cpp
 * @brief   Tests for SPDT, DPDT and 3PDT changeover switches: model, netlist, persistence, symbol drawing,
 *          OP/AC/transient routing on Nodalys and ngspice, session cache reuse, and live toggling.
 */

#include "backends/ngspice/ngspice_backend.h"
#include "backends/nodalys/nodalys_backend.h"
#include "backends/nodalys/nodalys_monitors.h"
#include "backends/nodalys/session_cache.h"
#include "canvas/schematic_canvas.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/circuit_netlist.h"
#include "circuit/components/changeover_switch.h"
#include "circuit/components/ground.h"
#include "circuit/components/resistor.h"
#include "circuit/components/rf_block.h"
#include "circuit/components/source.h"
#include "circuit/components/switch.h"
#include "circuit/components/voltage_source.h"
#include "circuit/rf_cascade.h"
#include "headless_imgui.h"
#include "imgui_internal.h"
#include "schematic/bom.h"
#include "schematic/element_factory.h"
#include "schematic/live_input.h"
#include "schematic/part_properties.h"
#include "schematic/schematic.h"
#include "schematic/schematic_file.h"
#include "simulation/live_change.h"
#include "simulation/run_control.h"
#include "simulation/structural_diagnostics.h"
#include "spice/spice_value.h"
#include "ui_elements/ui_changeover_switch.h"
#include "windows/part_editor_electromechanical.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <cstddef>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

/**
 * @struct  RecordedLine
 * @brief   Endpoints of one line segment emitted by a switch symbol.
 */
struct RecordedLine {
    ImVec2 Start;
    ImVec2 End;
};

/**
 * @class   RecordingCanvas
 * @brief   Test canvas that records emitted line segments, circles and labels for geometry assertions.
 */
class RecordingCanvas final : public GUI::SchematicCanvas {
public:
    std::vector<RecordedLine> Lines;
    int Circles = 0;
    std::vector<std::string> Texts;

    void AddLine(ImVec2 from, ImVec2 to, ImU32, float) override { Lines.push_back({from, to}); }

    void AddPolyline(const ImVec2 *, int, ImU32, ImDrawFlags, float) override {}

    void AddTriangle(ImVec2, ImVec2, ImVec2, ImU32, float) override {}

    void AddTriangleFilled(ImVec2, ImVec2, ImVec2, ImU32) override {}

    void AddRectFilled(ImVec2, ImVec2, ImU32) override {}

    void AddCircle(ImVec2, float, ImU32, int, float) override { ++Circles; }

    void AddCircleFilled(ImVec2, float, ImU32) override {}

    void AddText(ImFont *, float, ImVec2, ImU32, const char *text) override { Texts.emplace_back(text); }

    void AddText(ImVec2, ImU32, const char *text) override { Texts.emplace_back(text); }
};

bool NetlistContainsLine(const std::string &netlist, const std::string &expected) {
    return netlist.find(expected) != std::string::npos;
}

bool NetlistAgreesWithChange(const Core::Circuit &circuit, const Core::LiveChange &change) {
    const std::string netlist = circuit.ToSpiceNetlist();
    const std::string value = Core::FormatSpiceValue(change.Value);
    std::size_t line_start = 0;
    while (line_start < netlist.size()) {
        const std::size_t line_end = netlist.find('\n', line_start);
        const std::string line = netlist.substr(line_start, line_end - line_start);
        if (line.starts_with(change.Element + " ")) {
            return line.ends_with(" " + value);
        }
        line_start = line_end == std::string::npos ? netlist.size() : line_end + 1;
    }
    return false;
}

const Core::ComponentTrace *FindTrace(const std::vector<Core::ComponentTrace> &traces, const std::string &name) {
    const auto found = std::ranges::find(traces, name, &Core::ComponentTrace::Name);
    return found != traces.end() ? &(*found) : nullptr;
}

double WrappedPhaseDeltaDegrees(const double actual, const double expected) {
    double diff = std::fmod(actual - expected, 360.0);
    if (diff > 180.0) {
        diff -= 360.0;
    } else if (diff < -180.0) {
        diff += 360.0;
    }
    return diff;
}

void CheckComCurrentsParity(const Core::Circuit &dc_circuit,
                            const Core::Circuit &ac_circuit,
                            const std::vector<std::string> &expected_names) {
    Core::NodalysBackend nodalys;
    Core::NgspiceBackend ngspice;
    const Core::DCSweepSettings dc_settings{
        .Swept = {.Source = "V1", .Start = 2.0, .Stop = 10.0, .Step = 2.0},
    };
    const Core::ACSweepSettings ac_settings{
        .StartFrequency = 100.0,
        .StopFrequency = 10e3,
        .PointsPerDecade = 3,
    };

    const Core::DCSweepRun nod_dc =
        nodalys.RunDCSweep(dc_circuit, dc_settings, std::nullopt, Core::RunMonitor{}, false);
    const Core::DCSweepRun ngs_dc =
        ngspice.RunDCSweep(dc_circuit, dc_settings, std::nullopt, Core::RunMonitor{}, false);
    REQUIRE(nod_dc.Result.has_value());
    REQUIRE(ngs_dc.Result.has_value());
    REQUIRE(nod_dc.Result->Curves.size() == 1);
    REQUIRE(ngs_dc.Result->Curves.size() == 1);
    for (const std::string &name : expected_names) {
        const Core::ComponentTrace *nod_trace = FindTrace(nod_dc.Result->Curves.front().Currents, name);
        const Core::ComponentTrace *ngs_trace = FindTrace(ngs_dc.Result->Curves.front().Currents, name);
        REQUIRE(nod_trace != nullptr);
        REQUIRE(ngs_trace != nullptr);
        REQUIRE(nod_trace->Values.size() == ngs_trace->Values.size());
        for (std::size_t i = 0; i < nod_trace->Values.size(); ++i) {
            CHECK_THAT(nod_trace->Values[i], WithinRel(ngs_trace->Values[i], 1e-3));
        }
    }

    const Core::ACSweepRun nod_ac =
        nodalys.RunACSweep(ac_circuit, ac_settings, std::nullopt, Core::RunMonitor{}, false);
    const Core::ACSweepRun ngs_ac =
        ngspice.RunACSweep(ac_circuit, ac_settings, std::nullopt, Core::RunMonitor{}, false);
    REQUIRE(nod_ac.Result.has_value());
    REQUIRE(ngs_ac.Result.has_value());
    for (const std::string &name : expected_names) {
        const Core::ComponentTrace *nod_mag = FindTrace(nod_ac.Result->CurrentMagnitudesDecibels, name);
        const Core::ComponentTrace *ngs_mag = FindTrace(ngs_ac.Result->CurrentMagnitudesDecibels, name);
        const Core::ComponentTrace *nod_phase = FindTrace(nod_ac.Result->CurrentPhasesDegrees, name);
        const Core::ComponentTrace *ngs_phase = FindTrace(ngs_ac.Result->CurrentPhasesDegrees, name);
        REQUIRE(nod_mag != nullptr);
        REQUIRE(ngs_mag != nullptr);
        REQUIRE(nod_phase != nullptr);
        REQUIRE(ngs_phase != nullptr);
        REQUIRE(nod_mag->Values.size() == ngs_mag->Values.size());
        REQUIRE(nod_phase->Values.size() == ngs_phase->Values.size());
        for (std::size_t i = 0; i < nod_mag->Values.size(); ++i) {
            CHECK_THAT(nod_mag->Values[i], WithinAbs(ngs_mag->Values[i], 0.05));
            CHECK_THAT(WrappedPhaseDeltaDegrees(nod_phase->Values[i], ngs_phase->Values[i]), WithinAbs(0.0, 0.5));
        }
    }
}

/**
 * @struct  SpdtFixture
 * @brief   SPDT routing circuit: 10 V DC / 1 V AC source feeds COM (1), Throw A (2) and Throw B (3) drive 1k loads.
 */
struct SpdtFixture {
    Core::VoltageSource Source;
    Core::VoltageSource AcSource;
    Core::ChangeoverSwitch Switch{Core::ComponentType::SPDT};
    Core::Resistor LoadA;
    Core::Resistor LoadB;
    Core::Ground Ground;

    /**
     * @brief   Initializes names, values and default Throw A state.
     */
    SpdtFixture() {
        Source.SetName("V1");
        Source.SetValue(10.0);
        AcSource.SetName("V1");
        AcSource.SetSourceType(Core::Source::SourceType::AC);
        Core::ACParameters ac = AcSource.GetAC();
        ac.Magnitude = 1.0;
        AcSource.SetAC(ac);
        Switch.SetName("SW1");
        LoadA.SetName("RA");
        LoadA.SetValue(1e3);
        LoadB.SetName("RB");
        LoadB.SetValue(1e3);
    }

    /**
     * @brief   Builds a circuit snapshot reflecting the fixture's current throw state and source mode.
     */
    Core::Circuit BuildCircuit(const bool is_ac = false) const {
        Core::Circuit circuit;
        circuit.Add(is_ac ? AcSource : Source, {1, 0});
        circuit.Add(Switch, {1, 2, 3});
        circuit.Add(LoadA, {2, 0});
        circuit.Add(LoadB, {3, 0});
        circuit.Add(Ground, {0});
        return circuit;
    }
};

/**
 * @struct  DpdtBypassFixture
 * @brief   True-bypass DPDT circuit: Throw A routes node 1 directly to load node 4; Throw B routes 1 -> 2 -> 0.5x
 *          divider -> 3 -> 4.
 */
struct DpdtBypassFixture {
    Core::VoltageSource Source;
    Core::VoltageSource AcSource;
    Core::ChangeoverSwitch Switch{Core::ComponentType::DPDT};
    Core::Resistor Series;
    Core::Resistor Shunt;
    Core::Resistor Load;
    Core::Ground Ground;

    /**
     * @brief   Initializes a 10 V DC / 1 V AC source and a 1k/1k half-gain divider inside the effect loop.
     */
    DpdtBypassFixture() {
        Source.SetName("V1");
        Source.SetValue(10.0);
        AcSource.SetName("V1");
        AcSource.SetSourceType(Core::Source::SourceType::AC);
        Core::ACParameters ac = AcSource.GetAC();
        ac.Magnitude = 1.0;
        AcSource.SetAC(ac);
        Switch.SetName("SW1");
        Series.SetName("R1");
        Series.SetValue(1e3);
        Shunt.SetName("R2");
        Shunt.SetValue(1e3);
        Load.SetName("RL");
        Load.SetValue(1e6);
    }

    /**
     * @brief   Builds a circuit snapshot reflecting the fixture's current bypass/effect state and source mode.
     */
    Core::Circuit BuildCircuit(const bool is_ac = false) const {
        Core::Circuit circuit;
        circuit.Add(is_ac ? AcSource : Source, {1, 0});
        // Pole 1: COM1 = in (1), A1 = bypass wire (4), B1 = effect in (2)
        // Pole 2: COM2 = out (4), A2 = bypass wire (1), B2 = effect out (3)
        circuit.Add(Switch, {1, 4, 2, 4, 1, 3});
        circuit.Add(Series, {2, 3});
        circuit.Add(Shunt, {3, 0});
        circuit.Add(Load, {4, 0});
        circuit.Add(Ground, {0});
        return circuit;
    }
};

/**
 * @struct  TpdtBypassFixture
 * @brief   True-bypass 3PDT circuit: poles 1 & 2 match DPDT bypass; pole 3 drives a status load on node 6 when
 *          Throw B (effect engaged) is active.
 */
struct TpdtBypassFixture {
    Core::VoltageSource Source;
    Core::VoltageSource AcSource;
    Core::ChangeoverSwitch Switch{Core::ComponentType::TPDT};
    Core::Resistor Series;
    Core::Resistor Shunt;
    Core::Resistor Load;
    Core::Resistor LedLoad;
    Core::Resistor OffLoad;
    Core::Ground Ground;

    TpdtBypassFixture() {
        Source.SetName("V1");
        Source.SetValue(10.0);
        AcSource.SetName("V1");
        AcSource.SetSourceType(Core::Source::SourceType::AC);
        Core::ACParameters ac = AcSource.GetAC();
        ac.Magnitude = 1.0;
        AcSource.SetAC(ac);
        Switch.SetName("SW1");
        Series.SetName("R1");
        Series.SetValue(1e3);
        Shunt.SetName("R2");
        Shunt.SetValue(1e3);
        Load.SetName("RL");
        Load.SetValue(1e6);
        LedLoad.SetName("RLED");
        LedLoad.SetValue(1e3);
        OffLoad.SetName("ROFF");
        OffLoad.SetValue(1e3);
    }

    Core::Circuit BuildCircuit(const bool is_ac = false) const {
        Core::Circuit circuit;
        circuit.Add(is_ac ? AcSource : Source, {1, 0});
        // Pole 1: COM1 = in (1), A1 = bypass (4), B1 = effect in (2)
        // Pole 2: COM2 = out (4), A2 = bypass (1), B2 = effect out (3)
        // Pole 3: COM3 = supply (1), A3 = off load (5), B3 = LED load (6)
        circuit.Add(Switch, {1, 4, 2, 4, 1, 3, 1, 5, 6});
        circuit.Add(Series, {2, 3});
        circuit.Add(Shunt, {3, 0});
        circuit.Add(Load, {4, 0});
        circuit.Add(OffLoad, {5, 0});
        circuit.Add(LedLoad, {6, 0});
        circuit.Add(Ground, {0});
        return circuit;
    }
};

} // namespace

TEST_CASE("SPDT and DPDT changeover switches keep throw invariants, clone cleanly and format exact netlist lines",
          "[changeover_switch]") {
    Core::ChangeoverSwitch spdt(Core::ComponentType::SPDT);
    spdt.SetName("SW1");
    CHECK(Core::IsChangeoverSwitch(Core::ComponentType::SPDT));
    CHECK_FALSE(Core::IsSwitch(Core::ComponentType::SPDT));
    CHECK(std::string(spdt.GetTypeName()) == "SPDT");
    CHECK(std::string(spdt.GetNamePrefix()) == "SW");
    CHECK_FALSE(spdt.HasValue());
    CHECK_FALSE(spdt.IsThrowB());
    CHECK(spdt.GetThrowAResistance() == Core::SWITCH_CLOSED_RESISTANCE);
    CHECK(spdt.GetThrowBResistance() == Core::SWITCH_OPEN_RESISTANCE);

    spdt.Toggle();
    CHECK(spdt.IsThrowB());
    CHECK(spdt.GetThrowAResistance() == Core::SWITCH_OPEN_RESISTANCE);
    CHECK(spdt.GetThrowBResistance() == Core::SWITCH_CLOSED_RESISTANCE);

    const std::unique_ptr<Core::Component> cloned = spdt.Clone();
    REQUIRE(cloned != nullptr);
    CHECK(static_cast<const Core::ChangeoverSwitch &>(*cloned).IsThrowB());
    CHECK(Core::GetElementNames(spdt) == std::vector<std::string>{"R-SW1a", "R-SW1b"});
    CHECK(Core::GetCurrentNames(spdt) == std::vector<std::string>{"SW1.COM"});

    const std::string open_value = Core::FormatSpiceValue(Core::SWITCH_OPEN_RESISTANCE);
    const std::string closed_value = Core::FormatSpiceValue(Core::SWITCH_CLOSED_RESISTANCE);
    Core::Circuit spdt_circuit;
    spdt_circuit.Add(spdt, {1, 2, 3});
    const std::string spdt_netlist = spdt_circuit.ToSpiceNetlist();
    CHECK(NetlistContainsLine(spdt_netlist, "R-SW1a 1 2 " + open_value + "\n"));
    CHECK(NetlistContainsLine(spdt_netlist, "R-SW1b 1 3 " + closed_value + "\n"));

    Core::ChangeoverSwitch dpdt(Core::ComponentType::DPDT);
    dpdt.SetName("SW2");
    CHECK(Core::IsChangeoverSwitch(Core::ComponentType::DPDT));
    CHECK_FALSE(Core::IsSwitch(Core::ComponentType::DPDT));
    CHECK(std::string(dpdt.GetTypeName()) == "DPDT");
    CHECK(Core::GetElementNames(dpdt) == std::vector<std::string>{"R-SW21a", "R-SW21b", "R-SW22a", "R-SW22b"});
    CHECK(Core::GetCurrentNames(dpdt) == std::vector<std::string>{"SW2.COM1", "SW2.COM2"});

    Core::Circuit dpdt_circuit;
    dpdt_circuit.Add(dpdt, {1, 2, 3, 4, 5, 6});
    const std::string dpdt_netlist = dpdt_circuit.ToSpiceNetlist();
    CHECK(NetlistContainsLine(dpdt_netlist, "R-SW21a 1 2 " + closed_value + "\n"));
    CHECK(NetlistContainsLine(dpdt_netlist, "R-SW21b 1 3 " + open_value + "\n"));
    CHECK(NetlistContainsLine(dpdt_netlist, "R-SW22a 4 5 " + closed_value + "\n"));
    CHECK(NetlistContainsLine(dpdt_netlist, "R-SW22b 4 6 " + open_value + "\n"));

    Core::ChangeoverSwitch tpdt(Core::ComponentType::TPDT);
    tpdt.SetName("SW3");
    CHECK(Core::IsChangeoverSwitch(Core::ComponentType::TPDT));
    CHECK_FALSE(Core::IsSwitch(Core::ComponentType::TPDT));
    CHECK(std::string(tpdt.GetTypeName()) == "3PDT");
    CHECK(std::string(tpdt.GetNamePrefix()) == "SW");
    CHECK(Core::GetElementNames(tpdt)
          == std::vector<std::string>{"R-SW31a", "R-SW31b", "R-SW32a", "R-SW32b", "R-SW33a", "R-SW33b"});
    CHECK(Core::GetCurrentNames(tpdt) == std::vector<std::string>{"SW3.COM1", "SW3.COM2", "SW3.COM3"});

    Core::Circuit tpdt_circuit;
    tpdt_circuit.Add(tpdt, {1, 2, 3, 4, 5, 6, 7, 8, 9});
    const std::string tpdt_netlist = tpdt_circuit.ToSpiceNetlist();
    CHECK(NetlistContainsLine(tpdt_netlist, "R-SW31a 1 2 " + closed_value + "\n"));
    CHECK(NetlistContainsLine(tpdt_netlist, "R-SW31b 1 3 " + open_value + "\n"));
    CHECK(NetlistContainsLine(tpdt_netlist, "R-SW32a 4 5 " + closed_value + "\n"));
    CHECK(NetlistContainsLine(tpdt_netlist, "R-SW32b 4 6 " + open_value + "\n"));
    CHECK(NetlistContainsLine(tpdt_netlist, "R-SW33a 7 8 " + closed_value + "\n"));
    CHECK(NetlistContainsLine(tpdt_netlist, "R-SW33b 7 9 " + open_value + "\n"));
}

TEST_CASE("SPDT and DPDT persist throw state in JSON and integrate with live input and part properties",
          "[changeover_switch]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;
    elements.push_back(GUI::CreateElement(Core::ComponentType::SPDT, {0, 0}, GUI::Rotation::R0));
    auto &spdt = static_cast<Core::ChangeoverSwitch &>(elements.back()->GetComponent());
    spdt.SetName("SW1");
    spdt.SetThrowB(true);

    elements.push_back(GUI::CreateElement(Core::ComponentType::DPDT, {10, 0}, GUI::Rotation::R90));
    auto &dpdt = static_cast<Core::ChangeoverSwitch &>(elements.back()->GetComponent());
    dpdt.SetName("SW2");

    elements.push_back(GUI::CreateElement(Core::ComponentType::TPDT, {20, 0}, GUI::Rotation::R0));
    auto &tpdt = static_cast<Core::ChangeoverSwitch &>(elements.back()->GetComponent());
    tpdt.SetName("SW3");
    tpdt.SetThrowB(true);

    CHECK(GUI::GetLiveAction(Core::ComponentType::SPDT) == GUI::LiveAction::FLIP);
    CHECK(GUI::GetLiveAction(Core::ComponentType::DPDT) == GUI::LiveAction::FLIP);
    CHECK(GUI::GetLiveAction(Core::ComponentType::TPDT) == GUI::LiveAction::FLIP);
    CHECK(GUI::GetLiveEditNote(Core::ComponentType::SPDT) == nullptr);
    CHECK(GUI::GetLiveEditNote(Core::ComponentType::DPDT) == nullptr);
    CHECK(GUI::GetLiveEditNote(Core::ComponentType::TPDT) == nullptr);
    CHECK(GUI::HasPropertyFields(spdt));
    CHECK(GUI::HasPropertyFields(dpdt));
    CHECK(GUI::HasPropertyFields(tpdt));

    GUI::Flip(dpdt);
    CHECK(dpdt.IsThrowB());
    GUI::Flip(dpdt);
    CHECK_FALSE(dpdt.IsThrowB());

    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    const auto loaded = GUI::LoadSchematic(saved);
    REQUIRE(loaded.has_value());
    CHECK(loaded->Warnings.empty());
    REQUIRE(loaded->Elements.size() == 3);
    CHECK(static_cast<const Core::ChangeoverSwitch &>(loaded->Elements[0]->GetComponent()).IsThrowB());
    CHECK_FALSE(static_cast<const Core::ChangeoverSwitch &>(loaded->Elements[1]->GetComponent()).IsThrowB());
    CHECK(static_cast<const Core::ChangeoverSwitch &>(loaded->Elements[2]->GetComponent()).IsThrowB());

    // Omitting throw_b defaults cleanly to Throw A
    std::string without_throw = saved;
    const std::size_t pos = without_throw.find("\"throw_b\": true");
    REQUIRE(pos != std::string::npos);
    without_throw.replace(pos, std::string("\"throw_b\": true,").size(), "");
    const auto defaulted = GUI::LoadSchematic(without_throw);
    REQUIRE(defaulted.has_value());
    CHECK_FALSE(static_cast<const Core::ChangeoverSwitch &>(defaulted->Elements[0]->GetComponent()).IsThrowB());
}

TEST_CASE("SPDT routes OP, AC and transient signals cleanly between Throw A and Throw B on Nodalys and ngspice",
          "[changeover_switch]") {
    Core::NodalysBackend nodalys;
    Core::NgspiceBackend ngspice;
    SpdtFixture fixture;

    for (const bool throw_b : {false, true}) {
        fixture.Switch.SetThrowB(throw_b);
        const Core::Circuit circuit = fixture.BuildCircuit();
        const Core::Circuit ac_circuit = fixture.BuildCircuit(true);
        const double expected_a = throw_b ? 0.0 : 10.0;
        const double expected_b = throw_b ? 10.0 : 0.0;

        for (Core::SimulationBackend *backend :
             {static_cast<Core::SimulationBackend *>(&nodalys), static_cast<Core::SimulationBackend *>(&ngspice)}) {
            const Core::OperatingPointRun op = backend->RunOperatingPoint(circuit, std::nullopt, false);
            REQUIRE(op.Result.has_value());
            CHECK_THAT(op.Result->NodeVoltages[2], WithinAbs(expected_a, 1e-3));
            CHECK_THAT(op.Result->NodeVoltages[3], WithinAbs(expected_b, 1e-3));

            const Core::ACSweepRun ac =
                backend->RunACSweep(ac_circuit,
                                    {.StartFrequency = 100.0, .StopFrequency = 1000.0, .PointsPerDecade = 2},
                                    std::nullopt,
                                    Core::RunMonitor{},
                                    false);
            REQUIRE(ac.Result.has_value());
            if (throw_b) {
                CHECK(ac.Result->NodeMagnitudesDecibels[2].front() < -100.0);
                CHECK_THAT(ac.Result->NodeMagnitudesDecibels[3].front(), WithinAbs(0.0, 0.01));
            } else {
                CHECK_THAT(ac.Result->NodeMagnitudesDecibels[2].front(), WithinAbs(0.0, 0.01));
                CHECK(ac.Result->NodeMagnitudesDecibels[3].front() < -100.0);
            }

            const Core::TransientRun tr = backend->RunTransient(circuit,
                                                                {.StopTime = 1e-3, .TimeStep = 1e-4},
                                                                std::nullopt,
                                                                Core::RunMonitor{},
                                                                false);
            REQUIRE(tr.Result.has_value());
            CHECK_THAT(tr.Result->NodeVoltages[2].back(), WithinAbs(expected_a, 1e-3));
            CHECK_THAT(tr.Result->NodeVoltages[3].back(), WithinAbs(expected_b, 1e-3));
        }
    }
}

TEST_CASE("DPDT true-bypass routes OP, AC and transient signals identically on Nodalys and ngspice",
          "[changeover_switch]") {
    Core::NodalysBackend nodalys;
    Core::NgspiceBackend ngspice;
    DpdtBypassFixture fixture;

    for (const bool effect_engaged : {false, true}) {
        fixture.Switch.SetThrowB(effect_engaged);
        const Core::Circuit circuit = fixture.BuildCircuit();
        const Core::Circuit ac_circuit = fixture.BuildCircuit(true);
        const double expected_dc_out = effect_engaged ? 5.0 : 10.0;
        const double expected_ac_db = effect_engaged ? 20.0 * std::log10(0.5) : 0.0;

        for (Core::SimulationBackend *backend :
             {static_cast<Core::SimulationBackend *>(&nodalys), static_cast<Core::SimulationBackend *>(&ngspice)}) {
            const Core::OperatingPointRun op = backend->RunOperatingPoint(circuit, std::nullopt, false);
            REQUIRE(op.Result.has_value());
            CHECK_THAT(op.Result->NodeVoltages[4], WithinAbs(expected_dc_out, 1e-2));

            const Core::ACSweepRun ac =
                backend->RunACSweep(ac_circuit,
                                    {.StartFrequency = 100.0, .StopFrequency = 1000.0, .PointsPerDecade = 2},
                                    std::nullopt,
                                    Core::RunMonitor{},
                                    false);
            REQUIRE(ac.Result.has_value());
            CHECK_THAT(ac.Result->NodeMagnitudesDecibels[4].front(), WithinAbs(expected_ac_db, 0.05));

            const Core::TransientRun tr = backend->RunTransient(circuit,
                                                                {.StopTime = 1e-3, .TimeStep = 1e-4},
                                                                std::nullopt,
                                                                Core::RunMonitor{},
                                                                false);
            REQUIRE(tr.Result.has_value());
            CHECK_THAT(tr.Result->NodeVoltages[4].back(), WithinAbs(expected_dc_out, 1e-2));
        }
    }
}

TEST_CASE("DescribeLiveChange emits all changeover branches atomically matching the netlist",
          "[changeover_switch][live_change]") {
    CHECK(Core::IsLiveChangeable(Core::ComponentType::SPDT));
    CHECK(Core::IsLiveChangeable(Core::ComponentType::DPDT));

    SpdtFixture spdt_fixture;
    for (const bool throw_b : {false, true}) {
        spdt_fixture.Switch.SetThrowB(throw_b);
        const Core::Circuit circuit = spdt_fixture.BuildCircuit();
        const std::vector<Core::LiveChange> changes = Core::DescribeLiveChange(spdt_fixture.Switch);
        REQUIRE(changes.size() == 2);
        CHECK(changes[0].Element == "R-SW1a");
        CHECK(changes[1].Element == "R-SW1b");
        for (const Core::LiveChange &change : changes) {
            CHECK(change.Quantity == Core::LiveQuantity::RESISTANCE);
            CHECK(NetlistAgreesWithChange(circuit, change));
        }
    }

    DpdtBypassFixture dpdt_fixture;
    for (const bool throw_b : {false, true}) {
        dpdt_fixture.Switch.SetThrowB(throw_b);
        const Core::Circuit circuit = dpdt_fixture.BuildCircuit();
        const std::vector<Core::LiveChange> changes = Core::DescribeLiveChange(dpdt_fixture.Switch);
        REQUIRE(changes.size() == 4);
        CHECK(changes[0].Element == "R-SW11a");
        CHECK(changes[1].Element == "R-SW11b");
        CHECK(changes[2].Element == "R-SW12a");
        CHECK(changes[3].Element == "R-SW12b");
        for (const Core::LiveChange &change : changes) {
            CHECK(change.Quantity == Core::LiveQuantity::RESISTANCE);
            CHECK(NetlistAgreesWithChange(circuit, change));
        }
    }
}

TEST_CASE("Nodalys session cache reuses the compiled model when SPDT or DPDT flips",
          "[changeover_switch][session_cache]") {
    SECTION("SPDT flip reuses with zero rebuilds and matches cold compile") {
        SpdtFixture fixture;
        Core::Circuit circuit = fixture.BuildCircuit();
        Core::NodalysSessionCache cache;
        const auto first = cache.Acquire(circuit, std::nullopt);
        REQUIRE(first.has_value());

        fixture.Switch.SetThrowB(true);
        circuit = fixture.BuildCircuit();
        const auto second = cache.Acquire(circuit, std::nullopt);
        REQUIRE(second.has_value());
        CHECK(*second == *first);
        CHECK(cache.GetRebuildCount() == 1);
        CHECK(cache.GetReuseCount() == 1);

        const auto reused_op = (*second)->ComputeOperatingPoint();
        REQUIRE(reused_op.has_value());
        CHECK_THAT(reused_op->NodeVoltages[2], WithinAbs(0.0, 1e-3));
        CHECK_THAT(reused_op->NodeVoltages[3], WithinAbs(10.0, 1e-3));
    }

    SECTION("DPDT flip reuses with zero rebuilds and matches cold compile") {
        DpdtBypassFixture fixture;
        Core::Circuit circuit = fixture.BuildCircuit();
        Core::NodalysSessionCache cache;
        const auto first = cache.Acquire(circuit, std::nullopt);
        REQUIRE(first.has_value());

        fixture.Switch.SetThrowB(true);
        circuit = fixture.BuildCircuit();
        const auto second = cache.Acquire(circuit, std::nullopt);
        REQUIRE(second.has_value());
        CHECK(*second == *first);
        CHECK(cache.GetRebuildCount() == 1);
        CHECK(cache.GetReuseCount() == 1);

        const auto reused_op = (*second)->ComputeOperatingPoint();
        REQUIRE(reused_op.has_value());
        CHECK_THAT(reused_op->NodeVoltages[4], WithinAbs(5.0, 1e-2));
    }
}

TEST_CASE("Live transient toggling on Nodalys switches SPDT and DPDT paths mid-run", "[changeover_switch][live]") {
    Core::NodalysBackend backend;

    SECTION("SPDT switches load from Throw A to Throw B mid-run") {
        SpdtFixture fixture;
        const Core::Circuit circuit = fixture.BuildCircuit();
        Core::ChangeoverSwitch flipped = fixture.Switch;
        flipped.SetThrowB(true);

        Core::RunControl control;
        control.SendChanges(Core::DescribeLiveChange(flipped));

        const Core::RunMonitor monitor{.Control = &control, .OnChunk = {}, .LivePace = 1e-2};
        const Core::TransientRun run =
            backend.RunTransient(circuit, {.StopTime = 1e-3, .TimeStep = 1e-5}, std::nullopt, monitor);
        REQUIRE(run.Result.has_value());
        CHECK_THAT(run.Result->NodeVoltages[2].front(), WithinRel(10.0, 1e-3));
        CHECK_THAT(run.Result->NodeVoltages[3].front(), WithinAbs(0.0, 1e-3));
        CHECK_THAT(run.Result->NodeVoltages[2].back(), WithinAbs(0.0, 1e-3));
        CHECK_THAT(run.Result->NodeVoltages[3].back(), WithinRel(10.0, 1e-3));
    }

    SECTION("DPDT switches from true bypass to half-gain divider mid-run") {
        DpdtBypassFixture fixture;
        const Core::Circuit circuit = fixture.BuildCircuit();
        Core::ChangeoverSwitch flipped = fixture.Switch;
        flipped.SetThrowB(true);

        Core::RunControl control;
        control.SendChanges(Core::DescribeLiveChange(flipped));

        const Core::RunMonitor monitor{.Control = &control, .OnChunk = {}, .LivePace = 1e-2};
        const Core::TransientRun run =
            backend.RunTransient(circuit, {.StopTime = 1e-3, .TimeStep = 1e-5}, std::nullopt, monitor);
        REQUIRE(run.Result.has_value());
        CHECK_THAT(run.Result->NodeVoltages[4].front(), WithinRel(10.0, 1e-2));
        CHECK_THAT(run.Result->NodeVoltages[4].back(), WithinRel(5.0, 1e-2));
    }
}

TEST_CASE("UIChangeoverSwitch renders distinct Throw A and Throw B arms in both ANSI and IEC styles",
          "[changeover_switch]") {
    TestSupport::HeadlessImGui gui;
    const GUI::ViewTransform view({0.0f, 0.0f}, {100.0f, 100.0f}, 20.0f);
    ImGui::NewFrame();

    for (const Core::ComponentType type :
         {Core::ComponentType::SPDT, Core::ComponentType::DPDT, Core::ComponentType::TPDT}) {
        GUI::UIChangeoverSwitch ui_switch(type, {0, 0}, GUI::Rotation::R0);
        auto &model = static_cast<Core::ChangeoverSwitch &>(ui_switch.GetComponent());
        model.SetName("SW1");

        const std::vector<GUI::GridPoint> terminals = ui_switch.GetTerminals();
        const std::size_t expected_terminals = type == Core::ComponentType::TPDT ? 9
                                             : type == Core::ComponentType::DPDT ? 6
                                                                                 : 3;
        REQUIRE(terminals.size() == expected_terminals);
        std::set<std::pair<int, int>> unique_points;
        for (const GUI::GridPoint &point : terminals) {
            unique_points.emplace(point.X, point.Y);
        }
        CHECK(unique_points.size() == expected_terminals);

        for (const GUI::SymbolStyle style : {GUI::SymbolStyle::ANSI, GUI::SymbolStyle::IEC}) {
            RecordingCanvas throw_a;
            RecordingCanvas throw_b;
            model.SetThrowB(false);
            ui_switch.Draw(throw_a, view, 0xFFFFFFFF, style);
            model.SetThrowB(true);
            ui_switch.Draw(throw_b, view, 0xFFFFFFFF, style);

            CHECK(std::ranges::contains(throw_a.Texts, "throw A"));
            CHECK(std::ranges::contains(throw_b.Texts, "throw B"));
            REQUIRE(throw_a.Lines.size() >= expected_terminals + 1);
            REQUIRE(throw_b.Lines.size() >= expected_terminals + 1);
            const bool arm_moved = std::ranges::any_of(throw_a.Lines, [&](const RecordedLine &line) {
                return std::ranges::none_of(throw_b.Lines, [&](const RecordedLine &other) {
                    return line.Start.x == other.Start.x && line.Start.y == other.Start.y && line.End.x == other.End.x
                        && line.End.y == other.End.y;
                });
            });
            CHECK(arm_moved);
            if (style == GUI::SymbolStyle::ANSI) {
                CHECK(throw_a.Circles == static_cast<int>(expected_terminals));
            } else {
                // IEC uses one pivot dot per pole and perpendicular fixed contact blades
                const int expected_poles = type == Core::ComponentType::TPDT ? 3
                                         : type == Core::ComponentType::DPDT ? 2
                                                                             : 1;
                CHECK(throw_a.Circles == expected_poles);
            }
        }
    }
    gui.FinishFrame();
}

TEST_CASE("Nodalys synthesizes SPDT COM and DPDT COM1/COM2 currents matching ngspice in DC and AC sweeps",
          "[changeover_switch]") {
    SECTION("SPDT SW1.COM matches ngspice in both Throw A and Throw B") {
        SpdtFixture fixture;
        for (const bool throw_b : {false, true}) {
            CAPTURE(throw_b);
            fixture.Switch.SetThrowB(throw_b);
            CheckComCurrentsParity(fixture.BuildCircuit(false), fixture.BuildCircuit(true), {"SW1.COM"});
        }
    }

    SECTION("DPDT SW1.COM1 and SW1.COM2 match ngspice in both Throw A and Throw B") {
        DpdtBypassFixture fixture;
        for (const bool throw_b : {false, true}) {
            CAPTURE(throw_b);
            fixture.Switch.SetThrowB(throw_b);
            CheckComCurrentsParity(fixture.BuildCircuit(false), fixture.BuildCircuit(true), {"SW1.COM1", "SW1.COM2"});
        }
    }

    SECTION("Streamed partial DC and AC sweep chunks include synthesized COM currents") {
        SpdtFixture fixture;
        const Core::Circuit circuit = fixture.BuildCircuit(false);
        bool saw_dc_com = false;
        bool saw_ac_com = false;
        Core::RunMonitor monitor;
        monitor.OnDcChunk = [&](const Core::DCSweep &partial) {
            REQUIRE(partial.Curves.size() == 1);
            const Core::ComponentTrace *com = FindTrace(partial.Curves.front().Currents, "SW1.COM");
            REQUIRE(com != nullptr);
            REQUIRE(com->Values.size() == 2);
            CHECK_THAT(com->Values[0], WithinAbs(0.003, 1e-9));
            CHECK_THAT(com->Values[1], WithinAbs(0.005, 1e-9));
            saw_dc_com = true;
        };
        monitor.OnAcChunk = [&](const Core::ACSweep &partial) {
            const Core::ComponentTrace *mag = FindTrace(partial.CurrentMagnitudesDecibels, "SW1.COM");
            const Core::ComponentTrace *phase = FindTrace(partial.CurrentPhasesDegrees, "SW1.COM");
            REQUIRE(mag != nullptr);
            REQUIRE(phase != nullptr);
            REQUIRE(mag->Values.size() == 1);
            REQUIRE(phase->Values.size() == 1);
            // 1 mA at 0 deg + 1 mA at 90 deg = sqrt(2) mA at 45 deg
            CHECK_THAT(mag->Values[0], WithinAbs(20.0 * std::log10(std::sqrt(2.0) * 1e-3), 1e-6));
            CHECK_THAT(phase->Values[0], WithinAbs(45.0, 1e-6));
            saw_ac_com = true;
        };
        const Nodalys::RunMonitor bridged = Core::ToSweepMonitor(monitor, circuit);
        Nodalys::DcSweepResult dc_partial;
        dc_partial.SweptValues = {1.0, 2.0};
        dc_partial.Curves.push_back(
            {.StepValue = 0.0,
             .NodeVoltages = {},
             .Currents = {{.Name = "R-SW1a", .Values = {0.001, 0.002}}, {.Name = "R-SW1b", .Values = {0.002, 0.003}}}});
        bridged.PostDcChunk(dc_partial);
        CHECK(saw_dc_com);

        Nodalys::AcSweepResult ac_partial;
        ac_partial.Frequencies = {1e3};
        ac_partial.CurrentMagnitudesDecibels = {{.Name = "R-SW1a", .Values = {-60.0}},
                                                {.Name = "R-SW1b", .Values = {-60.0}}};
        ac_partial.CurrentPhasesDegrees = {{.Name = "R-SW1a", .Values = {0.0}}, {.Name = "R-SW1b", .Values = {90.0}}};
        bridged.PostAcChunk(ac_partial);
        CHECK(saw_ac_com);
    }
}

TEST_CASE("3PDT true-bypass and LED pole simulate, cache, toggle live and match ngspice currents",
          "[changeover_switch][live_change][session_cache][bom]") {
    Core::NodalysBackend nodalys;
    Core::NgspiceBackend ngspice;
    TpdtBypassFixture fixture;

    CHECK(Core::IsLiveChangeable(Core::ComponentType::TPDT));

    // BOM includes 3PDT switch
    GUI::Schematic schematic;
    schematic.AddElement(GUI::CreateElement(Core::ComponentType::TPDT, {0, 0}, GUI::Rotation::R0));
    const std::vector<GUI::BomRow> rows = GUI::BuildBillOfMaterials(schematic);
    REQUIRE(rows.size() == 1);
    CHECK(rows[0].Type == "3PDT switch");

    for (const bool effect_engaged : {false, true}) {
        CAPTURE(effect_engaged);
        fixture.Switch.SetThrowB(effect_engaged);
        const Core::Circuit circuit = fixture.BuildCircuit(false);
        const Core::Circuit ac_circuit = fixture.BuildCircuit(true);
        const double expected_out = effect_engaged ? 5.0 : 10.0;
        const double expected_led = effect_engaged ? 10.0 : 0.0;
        const double expected_off = effect_engaged ? 0.0 : 10.0;
        const double expected_ac_db = effect_engaged ? 20.0 * std::log10(0.5) : 0.0;

        CHECK(Core::DiagnoseCircuitStructure(circuit).empty());

        const std::vector<Core::LiveChange> changes = Core::DescribeLiveChange(fixture.Switch);
        REQUIRE(changes.size() == 6);
        for (const Core::LiveChange &change : changes) {
            CHECK(NetlistAgreesWithChange(circuit, change));
        }

        for (Core::SimulationBackend *backend :
             {static_cast<Core::SimulationBackend *>(&nodalys), static_cast<Core::SimulationBackend *>(&ngspice)}) {
            const Core::OperatingPointRun op = backend->RunOperatingPoint(circuit, std::nullopt, false);
            REQUIRE(op.Result.has_value());
            CHECK_THAT(op.Result->NodeVoltages[4], WithinAbs(expected_out, 1e-2));
            CHECK_THAT(op.Result->NodeVoltages[5], WithinAbs(expected_off, 1e-2));
            CHECK_THAT(op.Result->NodeVoltages[6], WithinAbs(expected_led, 1e-2));

            const Core::ACSweepRun ac =
                backend->RunACSweep(ac_circuit,
                                    {.StartFrequency = 100.0, .StopFrequency = 1000.0, .PointsPerDecade = 2},
                                    std::nullopt,
                                    Core::RunMonitor{},
                                    false);
            REQUIRE(ac.Result.has_value());
            CHECK_THAT(ac.Result->NodeMagnitudesDecibels[4].front(), WithinAbs(expected_ac_db, 0.05));

            const Core::TransientRun tr = backend->RunTransient(circuit,
                                                                {.StopTime = 1e-3, .TimeStep = 1e-4},
                                                                std::nullopt,
                                                                Core::RunMonitor{},
                                                                false);
            REQUIRE(tr.Result.has_value());
            CHECK_THAT(tr.Result->NodeVoltages[4].back(), WithinAbs(expected_out, 1e-2));
            CHECK_THAT(tr.Result->NodeVoltages[6].back(), WithinAbs(expected_led, 1e-2));
        }

        CheckComCurrentsParity(circuit, ac_circuit, {"SW1.COM1", "SW1.COM2", "SW1.COM3"});
    }

    // Session cache reuse
    fixture.Switch.SetThrowB(false);
    Core::NodalysSessionCache cache;
    const auto first = cache.Acquire(fixture.BuildCircuit(), std::nullopt);
    REQUIRE(first.has_value());
    fixture.Switch.SetThrowB(true);
    const auto second = cache.Acquire(fixture.BuildCircuit(), std::nullopt);
    REQUIRE(second.has_value());
    CHECK(*second == *first);
    CHECK(cache.GetRebuildCount() == 1);
    CHECK(cache.GetReuseCount() == 1);
    const auto reused_op = (*second)->ComputeOperatingPoint();
    REQUIRE(reused_op.has_value());
    CHECK_THAT(reused_op->NodeVoltages[4], WithinAbs(5.0, 1e-2));
    CHECK_THAT(reused_op->NodeVoltages[6], WithinAbs(10.0, 1e-2));

    // Live transient toggle
    fixture.Switch.SetThrowB(false);
    Core::ChangeoverSwitch flipped = fixture.Switch;
    flipped.SetThrowB(true);
    Core::RunControl control;
    control.SendChanges(Core::DescribeLiveChange(flipped));
    const Core::RunMonitor monitor{.Control = &control, .OnChunk = {}, .LivePace = 1e-2};
    const Core::TransientRun live =
        nodalys.RunTransient(fixture.BuildCircuit(), {.StopTime = 1e-3, .TimeStep = 1e-5}, std::nullopt, monitor);
    REQUIRE(live.Result.has_value());
    CHECK_THAT(live.Result->NodeVoltages[4].front(), WithinRel(10.0, 1e-2));
    CHECK_THAT(live.Result->NodeVoltages[4].back(), WithinRel(5.0, 1e-2));
    CHECK_THAT(live.Result->NodeVoltages[6].front(), WithinAbs(0.0, 1e-2));
    CHECK_THAT(live.Result->NodeVoltages[6].back(), WithinRel(10.0, 1e-2));
}

TEST_CASE("Center-off mode invariants, 3-state toggling, snap-to-A and 3PDT exclusion", "[changeover_switch]") {
    CHECK(Core::SupportsCenterOff(Core::ComponentType::SPDT));
    CHECK(Core::SupportsCenterOff(Core::ComponentType::DPDT));
    CHECK_FALSE(Core::SupportsCenterOff(Core::ComponentType::TPDT));
    CHECK_FALSE(Core::SupportsCenterOff(Core::ComponentType::SWITCH));

    CHECK(Core::GetChangeoverPositionName(Core::ChangeoverPosition::THROW_A) == "a");
    CHECK(Core::GetChangeoverPositionName(Core::ChangeoverPosition::OFF) == "off");
    CHECK(Core::GetChangeoverPositionName(Core::ChangeoverPosition::THROW_B) == "b");
    CHECK(Core::ParseChangeoverPosition("a") == Core::ChangeoverPosition::THROW_A);
    CHECK(Core::ParseChangeoverPosition("off") == Core::ChangeoverPosition::OFF);
    CHECK(Core::ParseChangeoverPosition("b") == Core::ChangeoverPosition::THROW_B);
    CHECK_FALSE(Core::ParseChangeoverPosition("middle").has_value());

    for (const Core::ComponentType type : {Core::ComponentType::SPDT, Core::ComponentType::DPDT}) {
        CAPTURE(type);
        Core::ChangeoverSwitch sw(type);
        CHECK_FALSE(sw.IsCenterOff());
        CHECK(sw.GetPosition() == Core::ChangeoverPosition::THROW_A);
        CHECK_FALSE(sw.IsOff());

        // Setting OFF while center-off is disabled is ignored from both Throw A and Throw B
        sw.SetPosition(Core::ChangeoverPosition::OFF);
        CHECK(sw.GetPosition() == Core::ChangeoverPosition::THROW_A);
        sw.SetThrowB(true);
        sw.SetPosition(Core::ChangeoverPosition::OFF);
        CHECK(sw.GetPosition() == Core::ChangeoverPosition::THROW_B);

        sw.SetThrowB(false);
        sw.SetCenterOff(true);
        CHECK(sw.IsCenterOff());

        // 3-state toggle cycles A -> OFF -> B -> A
        sw.Toggle();
        CHECK(sw.GetPosition() == Core::ChangeoverPosition::OFF);
        CHECK(sw.IsOff());
        CHECK_FALSE(sw.IsThrowB());
        CHECK(sw.GetThrowAResistance() == Core::SWITCH_OPEN_RESISTANCE);
        CHECK(sw.GetThrowBResistance() == Core::SWITCH_OPEN_RESISTANCE);

        const std::unique_ptr<Core::Component> cloned = sw.Clone();
        REQUIRE(cloned != nullptr);
        const auto &cloned_sw = static_cast<const Core::ChangeoverSwitch &>(*cloned);
        CHECK(cloned_sw.IsCenterOff());
        CHECK(cloned_sw.GetPosition() == Core::ChangeoverPosition::OFF);

        sw.Toggle();
        CHECK(sw.GetPosition() == Core::ChangeoverPosition::THROW_B);
        CHECK_FALSE(sw.IsOff());
        CHECK(sw.IsThrowB());
        CHECK(sw.GetThrowAResistance() == Core::SWITCH_OPEN_RESISTANCE);
        CHECK(sw.GetThrowBResistance() == Core::SWITCH_CLOSED_RESISTANCE);

        sw.Toggle();
        CHECK(sw.GetPosition() == Core::ChangeoverPosition::THROW_A);
        CHECK(sw.GetThrowAResistance() == Core::SWITCH_CLOSED_RESISTANCE);
        CHECK(sw.GetThrowBResistance() == Core::SWITCH_OPEN_RESISTANCE);

        // Disabling center-off while in OFF snaps back to Throw A and restores 2-state toggling
        sw.SetPosition(Core::ChangeoverPosition::OFF);
        REQUIRE(sw.IsOff());
        sw.SetCenterOff(false);
        CHECK_FALSE(sw.IsCenterOff());
        CHECK(sw.GetPosition() == Core::ChangeoverPosition::THROW_A);
        sw.Toggle();
        CHECK(sw.GetPosition() == Core::ChangeoverPosition::THROW_B);
        sw.Toggle();
        CHECK(sw.GetPosition() == Core::ChangeoverPosition::THROW_A);
    }

    // 3PDT refuses center-off mode and stays 2-position
    Core::ChangeoverSwitch tpdt(Core::ComponentType::TPDT);
    tpdt.SetCenterOff(true);
    CHECK_FALSE(tpdt.IsCenterOff());
    tpdt.SetPosition(Core::ChangeoverPosition::OFF);
    CHECK(tpdt.GetPosition() == Core::ChangeoverPosition::THROW_A);
    tpdt.Toggle();
    CHECK(tpdt.GetPosition() == Core::ChangeoverPosition::THROW_B);
    tpdt.Toggle();
    CHECK(tpdt.GetPosition() == Core::ChangeoverPosition::THROW_A);
}

TEST_CASE("Center-off changeover switches persist backward-compatibly in JSON and cycle via live Flip",
          "[changeover_switch][schematic_file][live_input]") {
    std::vector<std::unique_ptr<GUI::UIElement>> elements;

    elements.push_back(GUI::CreateElement(Core::ComponentType::SPDT, {0, 0}, GUI::Rotation::R0));
    auto &spdt_off = static_cast<Core::ChangeoverSwitch &>(elements.back()->GetComponent());
    spdt_off.SetName("SW1");
    spdt_off.SetCenterOff(true);
    spdt_off.SetPosition(Core::ChangeoverPosition::OFF);

    elements.push_back(GUI::CreateElement(Core::ComponentType::DPDT, {10, 0}, GUI::Rotation::R0));
    auto &dpdt_b = static_cast<Core::ChangeoverSwitch &>(elements.back()->GetComponent());
    dpdt_b.SetName("SW2");
    dpdt_b.SetCenterOff(true);
    dpdt_b.SetPosition(Core::ChangeoverPosition::THROW_B);

    elements.push_back(GUI::CreateElement(Core::ComponentType::SPDT, {20, 0}, GUI::Rotation::R0));
    auto &spdt_legacy = static_cast<Core::ChangeoverSwitch &>(elements.back()->GetComponent());
    spdt_legacy.SetName("SW3");
    spdt_legacy.SetThrowB(true);

    elements.push_back(GUI::CreateElement(Core::ComponentType::TPDT, {30, 0}, GUI::Rotation::R0));
    auto &tpdt = static_cast<Core::ChangeoverSwitch &>(elements.back()->GetComponent());
    tpdt.SetName("SW4");

    // Live Flip cycles through all 3 positions on a center-off switch
    GUI::Flip(spdt_off);
    CHECK(spdt_off.GetPosition() == Core::ChangeoverPosition::THROW_B);
    GUI::Flip(spdt_off);
    CHECK(spdt_off.GetPosition() == Core::ChangeoverPosition::THROW_A);
    GUI::Flip(spdt_off);
    CHECK(spdt_off.GetPosition() == Core::ChangeoverPosition::OFF);

    const std::string saved = GUI::SaveSchematic(elements, {}, {}, {});
    CHECK(saved.find("\"center_off\": true") != std::string::npos);
    CHECK(saved.find("\"position\": \"off\"") != std::string::npos);
    CHECK(saved.find("\"position\": \"b\"") != std::string::npos);

    const auto loaded = GUI::LoadSchematic(saved);
    REQUIRE(loaded.has_value());
    CHECK(loaded->Warnings.empty());
    REQUIRE(loaded->Elements.size() == 4);

    const auto &l1 = static_cast<const Core::ChangeoverSwitch &>(loaded->Elements[0]->GetComponent());
    CHECK(l1.IsCenterOff());
    CHECK(l1.GetPosition() == Core::ChangeoverPosition::OFF);

    const auto &l2 = static_cast<const Core::ChangeoverSwitch &>(loaded->Elements[1]->GetComponent());
    CHECK(l2.IsCenterOff());
    CHECK(l2.GetPosition() == Core::ChangeoverPosition::THROW_B);

    const auto &l3 = static_cast<const Core::ChangeoverSwitch &>(loaded->Elements[2]->GetComponent());
    CHECK_FALSE(l3.IsCenterOff());
    CHECK(l3.GetPosition() == Core::ChangeoverPosition::THROW_B);

    const auto &l4 = static_cast<const Core::ChangeoverSwitch &>(loaded->Elements[3]->GetComponent());
    CHECK_FALSE(l4.IsCenterOff());
    CHECK(l4.GetPosition() == Core::ChangeoverPosition::THROW_A);

    // Unknown position tokens are reported as warnings rather than silently accepted
    std::string bad_pos = saved;
    const std::size_t off_pos = bad_pos.find("\"position\": \"off\"");
    REQUIRE(off_pos != std::string::npos);
    bad_pos.replace(off_pos, std::string("\"position\": \"off\"").size(), "\"position\": \"middle\"");
    const auto loaded_bad = GUI::LoadSchematic(bad_pos);
    REQUIRE(loaded_bad.has_value());
    CHECK_FALSE(loaded_bad->Warnings.empty());

    // 3PDT ignores center_off/position=off even if present in JSON
    std::string tpdt_forced = saved;
    const std::size_t tpdt_key = tpdt_forced.find("\"type\": \"3PDT\"");
    REQUIRE(tpdt_key != std::string::npos);
    tpdt_forced.insert(tpdt_key, "\"center_off\": true, \"position\": \"off\", ");
    const auto loaded_tpdt = GUI::LoadSchematic(tpdt_forced);
    REQUIRE(loaded_tpdt.has_value());
    const auto &forced = static_cast<const Core::ChangeoverSwitch &>(loaded_tpdt->Elements[3]->GetComponent());
    CHECK_FALSE(forced.IsCenterOff());
    CHECK(forced.GetPosition() == Core::ChangeoverPosition::THROW_A);
}

TEST_CASE("Center-off SPDT and DPDT isolate both throws on Nodalys and ngspice and diagnose cleanly",
          "[changeover_switch][live_change][structural_diagnostics]") {
    Core::NodalysBackend nodalys;
    Core::NgspiceBackend ngspice;

    SECTION("SPDT OFF isolates both Throw A and Throw B loads") {
        SpdtFixture fixture;
        fixture.Switch.SetCenterOff(true);
        fixture.Switch.SetPosition(Core::ChangeoverPosition::OFF);
        const Core::Circuit circuit = fixture.BuildCircuit(false);
        const Core::Circuit ac_circuit = fixture.BuildCircuit(true);

        CHECK(Core::DiagnoseCircuitStructure(circuit).empty());

        const std::vector<Core::LiveChange> changes = Core::DescribeLiveChange(fixture.Switch);
        REQUIRE(changes.size() == 2);
        for (const Core::LiveChange &change : changes) {
            CHECK(change.Value == Core::SWITCH_OPEN_RESISTANCE);
            CHECK(NetlistAgreesWithChange(circuit, change));
        }

        for (Core::SimulationBackend *backend :
             {static_cast<Core::SimulationBackend *>(&nodalys), static_cast<Core::SimulationBackend *>(&ngspice)}) {
            const Core::OperatingPointRun op = backend->RunOperatingPoint(circuit, std::nullopt, false);
            REQUIRE(op.Result.has_value());
            CHECK_THAT(op.Result->NodeVoltages[2], WithinAbs(0.0, 1e-3));
            CHECK_THAT(op.Result->NodeVoltages[3], WithinAbs(0.0, 1e-3));

            const Core::ACSweepRun ac =
                backend->RunACSweep(ac_circuit,
                                    {.StartFrequency = 100.0, .StopFrequency = 1000.0, .PointsPerDecade = 2},
                                    std::nullopt,
                                    Core::RunMonitor{},
                                    false);
            REQUIRE(ac.Result.has_value());
            CHECK(ac.Result->NodeMagnitudesDecibels[2].front() < -100.0);
            CHECK(ac.Result->NodeMagnitudesDecibels[3].front() < -100.0);

            const Core::TransientRun tr = backend->RunTransient(circuit,
                                                                {.StopTime = 1e-3, .TimeStep = 1e-4},
                                                                std::nullopt,
                                                                Core::RunMonitor{},
                                                                false);
            REQUIRE(tr.Result.has_value());
            CHECK_THAT(tr.Result->NodeVoltages[2].back(), WithinAbs(0.0, 1e-3));
            CHECK_THAT(tr.Result->NodeVoltages[3].back(), WithinAbs(0.0, 1e-3));
        }
    }

    SECTION("DPDT OFF isolates both bypass and effect paths") {
        DpdtBypassFixture fixture;
        fixture.Switch.SetCenterOff(true);
        fixture.Switch.SetPosition(Core::ChangeoverPosition::OFF);
        const Core::Circuit circuit = fixture.BuildCircuit(false);
        const Core::Circuit ac_circuit = fixture.BuildCircuit(true);

        CHECK(Core::DiagnoseCircuitStructure(circuit).empty());

        const std::vector<Core::LiveChange> changes = Core::DescribeLiveChange(fixture.Switch);
        REQUIRE(changes.size() == 4);
        for (const Core::LiveChange &change : changes) {
            CHECK(change.Value == Core::SWITCH_OPEN_RESISTANCE);
            CHECK(NetlistAgreesWithChange(circuit, change));
        }

        for (Core::SimulationBackend *backend :
             {static_cast<Core::SimulationBackend *>(&nodalys), static_cast<Core::SimulationBackend *>(&ngspice)}) {
            const Core::OperatingPointRun op = backend->RunOperatingPoint(circuit, std::nullopt, false);
            REQUIRE(op.Result.has_value());
            CHECK_THAT(op.Result->NodeVoltages[4], WithinAbs(0.0, 1e-2));

            const Core::ACSweepRun ac =
                backend->RunACSweep(ac_circuit,
                                    {.StartFrequency = 100.0, .StopFrequency = 1000.0, .PointsPerDecade = 2},
                                    std::nullopt,
                                    Core::RunMonitor{},
                                    false);
            REQUIRE(ac.Result.has_value());
            CHECK(ac.Result->NodeMagnitudesDecibels[4].front() < -100.0);

            const Core::TransientRun tr = backend->RunTransient(circuit,
                                                                {.StopTime = 1e-3, .TimeStep = 1e-4},
                                                                std::nullopt,
                                                                Core::RunMonitor{},
                                                                false);
            REQUIRE(tr.Result.has_value());
            CHECK_THAT(tr.Result->NodeVoltages[4].back(), WithinAbs(0.0, 1e-2));
        }
    }
}

TEST_CASE("Nodalys session cache and live transient handle 3-state center-off cycling",
          "[changeover_switch][session_cache][live]") {
    SpdtFixture fixture;
    fixture.Switch.SetCenterOff(true);

    Core::NodalysSessionCache cache;
    const auto first = cache.Acquire(fixture.BuildCircuit(), std::nullopt);
    REQUIRE(first.has_value());

    // A -> OFF
    fixture.Switch.Toggle();
    REQUIRE(fixture.Switch.IsOff());
    const auto second = cache.Acquire(fixture.BuildCircuit(), std::nullopt);
    REQUIRE(second.has_value());
    CHECK(*second == *first);
    const auto op_off = (*second)->ComputeOperatingPoint();
    REQUIRE(op_off.has_value());
    CHECK_THAT(op_off->NodeVoltages[2], WithinAbs(0.0, 1e-3));
    CHECK_THAT(op_off->NodeVoltages[3], WithinAbs(0.0, 1e-3));

    // OFF -> B
    fixture.Switch.Toggle();
    REQUIRE(fixture.Switch.IsThrowB());
    const auto third = cache.Acquire(fixture.BuildCircuit(), std::nullopt);
    REQUIRE(third.has_value());
    CHECK(*third == *first);
    const auto op_b = (*third)->ComputeOperatingPoint();
    REQUIRE(op_b.has_value());
    CHECK_THAT(op_b->NodeVoltages[2], WithinAbs(0.0, 1e-3));
    CHECK_THAT(op_b->NodeVoltages[3], WithinAbs(10.0, 1e-3));

    // B -> A
    fixture.Switch.Toggle();
    REQUIRE(fixture.Switch.GetPosition() == Core::ChangeoverPosition::THROW_A);
    const auto fourth = cache.Acquire(fixture.BuildCircuit(), std::nullopt);
    REQUIRE(fourth.has_value());
    CHECK(*fourth == *first);
    CHECK(cache.GetRebuildCount() == 1);
    CHECK(cache.GetReuseCount() == 3);

    // Live transient: A -> OFF and OFF -> B update resistances in place
    Core::NodalysBackend backend;
    fixture.Switch.SetPosition(Core::ChangeoverPosition::THROW_A);
    Core::ChangeoverSwitch to_off = fixture.Switch;
    to_off.SetPosition(Core::ChangeoverPosition::OFF);
    Core::RunControl off_control;
    off_control.SendChanges(Core::DescribeLiveChange(to_off));
    const Core::TransientRun run_to_off =
        backend.RunTransient(fixture.BuildCircuit(),
                             {.StopTime = 1e-3, .TimeStep = 1e-5},
                             std::nullopt,
                             {.Control = &off_control, .OnChunk = {}, .LivePace = 1e-2});
    REQUIRE(run_to_off.Result.has_value());
    CHECK_THAT(run_to_off.Result->NodeVoltages[2].front(), WithinRel(10.0, 1e-3));
    CHECK_THAT(run_to_off.Result->NodeVoltages[2].back(), WithinAbs(0.0, 1e-3));
    CHECK_THAT(run_to_off.Result->NodeVoltages[3].back(), WithinAbs(0.0, 1e-3));

    Core::ChangeoverSwitch to_b = to_off;
    to_b.SetPosition(Core::ChangeoverPosition::THROW_B);
    Core::RunControl b_control;
    b_control.SendChanges(Core::DescribeLiveChange(to_b));
    const Core::TransientRun run_to_b = backend.RunTransient(fixture.BuildCircuit(),
                                                             {.StopTime = 1e-3, .TimeStep = 1e-5},
                                                             std::nullopt,
                                                             {.Control = &b_control, .OnChunk = {}, .LivePace = 1e-2});
    REQUIRE(run_to_b.Result.has_value());
    CHECK_THAT(run_to_b.Result->NodeVoltages[2].back(), WithinAbs(0.0, 1e-3));
    CHECK_THAT(run_to_b.Result->NodeVoltages[3].back(), WithinRel(10.0, 1e-3));
}

TEST_CASE("UIChangeoverSwitch renders horizontal center lever and A/OFF/B labels in center-off mode",
          "[changeover_switch]") {
    TestSupport::HeadlessImGui gui;
    const GUI::ViewTransform view({0.0f, 0.0f}, {100.0f, 100.0f}, 20.0f);
    ImGui::NewFrame();

    for (const Core::ComponentType type : {Core::ComponentType::SPDT, Core::ComponentType::DPDT}) {
        GUI::UIChangeoverSwitch ui_switch(type, {0, 0}, GUI::Rotation::R0);
        auto &model = static_cast<Core::ChangeoverSwitch &>(ui_switch.GetComponent());
        model.SetName("SW1");
        model.SetCenterOff(true);

        const float pole_y = type == Core::ComponentType::DPDT ? 140.0f : 100.0f;
        for (const GUI::SymbolStyle style : {GUI::SymbolStyle::ANSI, GUI::SymbolStyle::IEC}) {
            RecordingCanvas canvas_a;
            RecordingCanvas canvas_off;
            RecordingCanvas canvas_b;

            model.SetPosition(Core::ChangeoverPosition::THROW_A);
            ui_switch.Draw(canvas_a, view, 0xFFFFFFFF, style);
            model.SetPosition(Core::ChangeoverPosition::OFF);
            ui_switch.Draw(canvas_off, view, 0xFFFFFFFF, style);
            model.SetPosition(Core::ChangeoverPosition::THROW_B);
            ui_switch.Draw(canvas_b, view, 0xFFFFFFFF, style);

            CHECK(std::ranges::contains(canvas_a.Texts, "A"));
            CHECK(std::ranges::contains(canvas_off.Texts, "OFF"));
            CHECK(std::ranges::contains(canvas_b.Texts, "B"));

            // In OFF, the moving lever starts at COM contact (x = 80 + r or 80) and stays horizontal on pole_y
            const bool has_center_lever = std::ranges::any_of(canvas_off.Lines, [pole_y](const RecordedLine &line) {
                return std::abs(line.Start.y - pole_y) < 1e-3f && std::abs(line.End.y - pole_y) < 1e-3f
                    && line.Start.x > 75.0f && line.End.x > 110.0f;
            });
            CHECK(has_center_lever);
        }
    }
    gui.FinishFrame();
}

TEST_CASE("RF cascade skips open changeover branches and disconnects when a switch is OFF",
          "[changeover_switch][rf_cascade]") {
    Core::RfBlock second;
    second.SetName("RF2");
    second.SetParameters(Core::FindRfBlockPreset("Mixer")->Parameters);
    Core::RfBlock first;
    first.SetName("RF1");
    first.SetParameters(Core::FindRfBlockPreset("LNA")->Parameters);
    Core::ChangeoverSwitch sw(Core::ComponentType::SPDT);
    sw.SetName("SW1");
    sw.SetCenterOff(true);

    const auto build = [&]() {
        Core::Circuit circuit;
        circuit.Add(second, {3, 4, 0});
        circuit.Add(first, {1, 2, 0});
        circuit.Add(sw, {2, 3, 5});
        return circuit;
    };

    // Throw A connects RF1 out (2) -> RF2 in (3), ordering RF1 before RF2
    sw.SetPosition(Core::ChangeoverPosition::THROW_A);
    const Core::SchematicRfChain connected = Core::CollectRfChain(build());
    REQUIRE(connected.Stages.size() == 2);
    CHECK(connected.Stages[0].Name == "RF1");
    CHECK(connected.Stages[1].Name == "RF2");

    // OFF disconnects both throws, leaving RF2 and RF1 in insertion order with no dependency edge
    sw.SetPosition(Core::ChangeoverPosition::OFF);
    const Core::SchematicRfChain disconnected = Core::CollectRfChain(build());
    REQUIRE(disconnected.Stages.size() == 2);
    CHECK(disconnected.Stages[0].Name == "RF2");
    CHECK(disconnected.Stages[1].Name == "RF1");

    // Throw B routes RF1 out (2) to unused node 5, also leaving no edge to RF2
    sw.SetPosition(Core::ChangeoverPosition::THROW_B);
    const Core::SchematicRfChain throw_b = Core::CollectRfChain(build());
    REQUIRE(throw_b.Stages.size() == 2);
    CHECK(throw_b.Stages[0].Name == "RF2");
    CHECK(throw_b.Stages[1].Name == "RF1");
}

TEST_CASE("Part editor exposes Center-Off toggle for SPDT and DPDT only", "[changeover_switch][part_properties]") {
    TestSupport::HeadlessImGui gui;
    GUI::Schematic schematic;

    const auto measure = [&](Core::ChangeoverSwitch &sw) {
        ImVec2 size{};
        for (int frame = 0; frame < 2; ++frame) {
            ImGui::NewFrame();
            ImGui::SetNextWindowSize({500.0f, 300.0f}, ImGuiCond_Always);
            if (ImGui::Begin("ChangeoverEditorTest")) {
                GUI::DrawChangeoverSwitch(sw, schematic);
                size = ImGui::GetCurrentWindow()->ContentSize;
            }
            ImGui::End();
            ImGui::Render();
            gui.FinishFrame();
        }
        return size;
    };

    Core::ChangeoverSwitch spdt(Core::ComponentType::SPDT);
    Core::ChangeoverSwitch dpdt(Core::ComponentType::DPDT);
    Core::ChangeoverSwitch tpdt(Core::ComponentType::TPDT);

    const ImVec2 spdt_off_size = measure(spdt);
    const ImVec2 dpdt_off_size = measure(dpdt);
    const ImVec2 tpdt_size = measure(tpdt);
    // SPDT and DPDT include the extra Center-Off checkbox row absent on 3PDT
    CHECK(spdt_off_size.y > tpdt_size.y);
    CHECK(dpdt_off_size.y > tpdt_size.y);

    spdt.SetCenterOff(true);
    dpdt.SetCenterOff(true);
    const ImVec2 spdt_on_size = measure(spdt);
    const ImVec2 dpdt_on_size = measure(dpdt);
    // Enabling center-off adds the third "Off" radio button horizontally
    CHECK(spdt_on_size.x > spdt_off_size.x);
    CHECK(dpdt_on_size.x > dpdt_off_size.x);
}
