/**
 * @file    circuit_netlist.cpp
 * @brief   Writes a circuit as a SPICE netlist and names the elements each part becomes in it.
 */

#include "circuit/circuit_netlist.h"

#include "circuit/behavioral_expression.h"
#include "circuit/circuit.h"
#include "circuit/circuit_currents.h"
#include "circuit/components/bbd.h"
#include "circuit/components/bbd_clock_driver.h"
#include "circuit/components/behavioral_source.h"
#include "circuit/components/bjt.h"
#include "circuit/components/changeover_switch.h"
#include "circuit/components/charge_pump.h"
#include "circuit/components/clock.h"
#include "circuit/components/compander.h"
#include "circuit/components/comparator.h"
#include "circuit/components/component.h"
#include "circuit/components/controlled_source.h"
#include "circuit/components/diac.h"
#include "circuit/components/diode.h"
#include "circuit/components/dual_rail_charge_pump.h"
#include "circuit/components/fuse.h"
#include "circuit/components/igbt.h"
#include "circuit/components/jfet.h"
#include "circuit/components/linear_regulator.h"
#include "circuit/components/logic_input.h"
#include "circuit/components/logic_part.h"
#include "circuit/components/mosfet.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/ota.h"
#include "circuit/components/ota_buffer.h"
#include "circuit/components/pentode.h"
#include "circuit/components/potentiometer.h"
#include "circuit/components/relay.h"
#include "circuit/components/rf_block.h"
#include "circuit/components/source.h"
#include "circuit/components/subcircuit.h"
#include "circuit/components/switch.h"
#include "circuit/components/thyristor.h"
#include "circuit/components/touchstone_block.h"
#include "circuit/components/transfer_function_block.h"
#include "circuit/components/transformer.h"
#include "circuit/components/transmission_line.h"
#include "circuit/components/triode.h"
#include "circuit/components/voltage_controlled_switch.h"
#include "circuit/library_model.h"
#include "circuit/library_model_parser.h"
#include "circuit/netlist_logic.h"
#include "circuit/netlist_sources.h"
#include "circuit/netlist_subcircuits.h"
#include "circuit/node_voltage_targets.h"
#include "circuit/solver_options.h"
#include "circuit/subcircuit.h"
#include "spice/spice_value.h"
#include <algorithm>
#include <array>
#include <complex>
#include <cstddef>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Core {

namespace {

/**
 * @brief   The currents that CCCS and CCVS sources of the circuit follow and that behavioral sources read.
 */
std::vector<std::string> ListControllingCurrents(const std::vector<CircuitEntry> &entries) {
    std::vector<std::string> currents;
    for (const CircuitEntry &entry : entries) {
        if (IsCurrentControlled(entry.Part->GetType())) {
            currents.push_back(static_cast<const ControlledSource &>(*entry.Part).GetControllingCurrent());
        } else if (IsBehavioralSource(entry.Part->GetType())) {
            std::ranges::move(
                ListBehavioralCurrents(static_cast<const BehavioralSource &>(*entry.Part).GetExpression()),
                std::back_inserter(currents));
        }
    }
    return currents;
}

/**
 * @brief   A current names its part, alone or followed by "." and a terminal label.
 */
bool CarriesCurrent(const Component &component, const std::vector<std::string> &currents) {
    const std::string &name = component.GetName();
    return !name.empty() && std::ranges::any_of(currents, [&name](const std::string &current) {
        return current == name
            || (current.starts_with(name) && current.size() > name.size() && current[name.size()] == '.');
    });
}

/**
 * @brief   The probes of a part: those it always reports, when probes are asked for or when one of its currents
 *          controls a source; a part without probes of its own gets one on its first terminal when it controls a
 *          source, unless it has a branch current already.
 */
std::vector<CurrentProbe> ProbesFor(const Component &component, const bool add_current_probes, const bool controlling) {
    if (!add_current_probes && !controlling) {
        return {};
    }
    std::vector<CurrentProbe> probes = GetCurrentProbes(component);
    if (probes.empty() && controlling && !HasBranchCurrent(component.GetType())) {
        probes.push_back({0, ""});
    }
    return probes;
}

/**
 * @brief   Moves every probed terminal onto a node of its own, joined to its circuit node by a 0 V source whose current
 *          flows into the terminal, and returns the lines of those sources.
 */
std::string ProbeTerminals(const Component &component,
                           const std::vector<CurrentProbe> &probes,
                           std::vector<int> &nodes,
                           int &next_probe_node) {
    std::string lines;
    for (const CurrentProbe &probe : probes) {
        const auto terminal = static_cast<std::size_t>(probe.Terminal);
        lines += std::format("{} {} {} DC 0\n",
                             GetCurrentProbeName(component, probe.Label),
                             nodes[terminal],
                             next_probe_node);
        nodes[terminal] = next_probe_node++;
    }
    return lines;
}

/**
 * @brief   Parts that share a ready model share its line, written the first time the model comes up.
 */
void AddModelLine(std::string spice_name,
                  const std::string &line,
                  std::vector<std::string> &written_names,
                  std::string &models) {
    if (std::ranges::contains(written_names, spice_name)) {
        return;
    }
    models += line;
    written_names.push_back(std::move(spice_name));
}

std::string FormatComponentValue(const Component &component) {
    if (const auto &expression = component.GetValueExpression()) {
        return *expression;
    }
    return FormatSpiceValue(component.GetValue());
}

/**
 * @brief   An instance of the subcircuit the Netlist window shows for an IGBT; see FormatIGBTSubcircuit().
 * @details Its parameters are the channel and the capacitances of its datasheet figures, split as the datasheet gives
 *          them: \f$C_{gc} = C_{res}\f$, \f$C_{ge} = C_{ies} - C_{res}\f$ and \f$C_{ce} = C_{oes} - C_{res}\f$. It also
 *          carries every figure the native Nodalys device compiles from, so the netlist is a faithful key for model
 *          reuse: the transconductance and its test current (GFS, IGFS), the on-state line (V0, RCE), the tail
 *          (TAILF, TAILT), and the co-packaged diode forward voltage with the rated current it is given at (VF,
 *          IRATED). The display subcircuit declares them but does not use them; Nodalys reads them from the part.
 */
std::string FormatIGBT(const IGBT &igbt,
                       const std::vector<int> &nodes,
                       std::vector<std::string> &model_names,
                       std::string &models) {
    const IGBTParameters &figures = igbt.GetParameters();
    AddModelLine(GetIGBTSubcircuitName(), FormatIGBTSubcircuit(), model_names, models);
    return std::format("X-{} {} {} {} {} VTO={} KP={} CGC={} CGE={} CCE={} GFS={} IGFS={} V0={} RCE={} TAILF={} "
                       "TAILT={} VF={} IRATED={}\n",
                       igbt.GetName(),
                       nodes[0],
                       nodes[1],
                       nodes[2],
                       GetIGBTSubcircuitName(),
                       FormatSpiceValue(figures.GateThresholdVoltage),
                       FormatSpiceValue(GetChannelGain(figures)),
                       FormatSpiceValue(figures.ReverseTransferCapacitance),
                       FormatSpiceValue(figures.InputCapacitance - figures.ReverseTransferCapacitance),
                       FormatSpiceValue(figures.OutputCapacitance - figures.ReverseTransferCapacitance),
                       FormatSpiceValue(figures.Transconductance),
                       FormatSpiceValue(figures.TransconductanceCurrent),
                       FormatSpiceValue(figures.OnThresholdVoltage),
                       FormatSpiceValue(figures.OnResistance),
                       FormatSpiceValue(figures.TailFraction),
                       FormatSpiceValue(figures.TailTimeConstant),
                       FormatSpiceValue(figures.DiodeForwardVoltage),
                       FormatSpiceValue(figures.MaxCollectorCurrent));
}

std::string FormatTriode(const Triode &triode,
                         const std::vector<int> &nodes,
                         std::vector<std::string> &model_names,
                         std::string &models) {
    const TriodeParameters &figures = triode.GetParameters();
    AddModelLine(GetTriodeSubcircuitName(), FormatTriodeSubcircuit(), model_names, models);
    return std::format("X-{} {} {} {} {} MU={} EX={} KG1={} KP={} KVB={} RGI={} CGP={} CGK={} CPK={}\n",
                       triode.GetName(),
                       nodes[0],
                       nodes[1],
                       nodes[2],
                       GetTriodeSubcircuitName(),
                       FormatSpiceValue(figures.Mu),
                       FormatSpiceValue(figures.Exponent),
                       FormatSpiceValue(figures.Kg1),
                       FormatSpiceValue(figures.Kp),
                       FormatSpiceValue(figures.Kvb),
                       FormatSpiceValue(figures.GridResistance),
                       FormatSpiceValue(figures.GridPlateCapacitance),
                       FormatSpiceValue(figures.GridCathodeCapacitance),
                       FormatSpiceValue(figures.PlateCathodeCapacitance));
}

std::string FormatPentode(const Pentode &pentode,
                          const std::vector<int> &nodes,
                          std::vector<std::string> &model_names,
                          std::string &models) {
    const PentodeParameters &figures = pentode.GetParameters();
    AddModelLine(GetPentodeSubcircuitName(), FormatPentodeSubcircuit(), model_names, models);
    return std::format(
        "X-{} {} {} {} {} {} MU={} EX={} KG1={} KG2={} KP={} KVB={} RGI={} CG1P={} CG1K={} CPK={} CG2K={}\n",
        pentode.GetName(),
        nodes[0],
        nodes[1],
        nodes[2],
        nodes[3],
        GetPentodeSubcircuitName(),
        FormatSpiceValue(figures.Mu),
        FormatSpiceValue(figures.Exponent),
        FormatSpiceValue(figures.Kg1),
        FormatSpiceValue(figures.Kg2),
        FormatSpiceValue(figures.Kp),
        FormatSpiceValue(figures.Kvb),
        FormatSpiceValue(figures.GridResistance),
        FormatSpiceValue(figures.ControlGridPlateCapacitance),
        FormatSpiceValue(figures.ControlGridCathodeCapacitance),
        FormatSpiceValue(figures.PlateCathodeCapacitance),
        FormatSpiceValue(figures.ScreenGridCathodeCapacitance));
}

std::string
FormatBbd(const Bbd &bbd, const std::vector<int> &nodes, std::vector<std::string> &model_names, std::string &models) {
    const BbdParameters &figures = bbd.GetParameters();
    AddModelLine(GetBbdSubcircuitName(), FormatBbdSubcircuit(), model_names, models);
    return std::format("X-{} {} {} {} {} {} {} {} N={} MODE={} FMIN={} FMAX={} VCTRL_MIN={} VCTRL_MAX={} "
                       "VTH={} VHYST={} CTE={} GAIN={} BIAS={} HR={} RIN={} CIN={} ROUT={} IQ={} FT={} NOISE={}\n",
                       bbd.GetName(),
                       nodes[0],
                       nodes[1],
                       nodes[2],
                       nodes[3],
                       nodes[4],
                       nodes[5],
                       GetBbdSubcircuitName(),
                       figures.StageCount,
                       GetBbdClockModeName(figures.ClockMode),
                       FormatSpiceValue(figures.MinClockHz),
                       FormatSpiceValue(figures.MaxClockHz),
                       FormatSpiceValue(figures.ControlMinVoltage),
                       FormatSpiceValue(figures.ControlMaxVoltage),
                       FormatSpiceValue(figures.ClockThresholdVoltage),
                       FormatSpiceValue(figures.ClockHysteresisVoltage),
                       FormatSpiceValue(figures.ChargeTransferLoss),
                       FormatSpiceValue(figures.DcGain),
                       FormatSpiceValue(figures.BiasRatio),
                       FormatSpiceValue(figures.HeadroomRatio),
                       FormatSpiceValue(figures.InputResistance),
                       FormatSpiceValue(figures.InputCapacitance),
                       FormatSpiceValue(figures.OutputResistance),
                       FormatSpiceValue(figures.SupplyCurrent),
                       FormatSpiceValue(figures.ClockFeedthroughVolts),
                       FormatSpiceValue(figures.NoiseDensityVPerSqrtHz));
}

std::string FormatBbdClockDriver(const BbdClockDriver &driver,
                                 const std::vector<int> &nodes,
                                 std::vector<std::string> &model_names,
                                 std::string &models) {
    const BbdClockDriverParameters &f = driver.GetParameters();
    AddModelLine(GetBbdClockSubcircuitName(), FormatBbdClockSubcircuit(), model_names, models);
    return std::format("X-{} {} {} {} {} {} {} {} {} MODE={} FMIN={} FMAX={} VMOD_MIN={} VMOD_MAX={} VCV_MIN={} "
                       "VCV_MAX={} VGG_RATIO={} VLO={} VHI={} ROSC={} ROUT={} IQ={}\n",
                       driver.GetName(),
                       nodes[0],
                       nodes[1],
                       nodes[2],
                       nodes[3],
                       nodes[4],
                       nodes[5],
                       nodes[6],
                       GetBbdClockSubcircuitName(),
                       GetBbdClockOutputModeName(f.OutputMode),
                       FormatSpiceValue(f.MinClockHz),
                       FormatSpiceValue(f.MaxClockHz),
                       FormatSpiceValue(f.ModMinVoltage),
                       FormatSpiceValue(f.ModMaxVoltage),
                       FormatSpiceValue(f.CvOutMinVoltage),
                       FormatSpiceValue(f.CvOutMaxVoltage),
                       FormatSpiceValue(f.VggRatio),
                       FormatSpiceValue(f.OscLowThresholdRatio),
                       FormatSpiceValue(f.OscHighThresholdRatio),
                       FormatSpiceValue(f.OscDriveResistance),
                       FormatSpiceValue(f.OutputResistance),
                       FormatSpiceValue(f.SupplyCurrent));
}

std::string FormatCompander(const Compander &compander,
                            const std::vector<int> &nodes,
                            std::vector<std::string> &model_names,
                            std::string &models) {
    const CompanderParameters f = compander.GetEffectiveParameters();
    AddModelLine(GetCompanderSubcircuitName(), FormatCompanderSubcircuit(), model_names, models);
    return std::format("X-{} {} {} {} {} {} {} {} MODE={} VREF0={} GMAX={} RRECT={} RIN={} ROUT={} BIAS={} VHR={} "
                       "IQ={}\n",
                       compander.GetName(),
                       nodes[0],
                       nodes[1],
                       nodes[2],
                       nodes[3],
                       nodes[4],
                       nodes[5],
                       GetCompanderSubcircuitName(),
                       GetCompanderModeName(f.Mode),
                       FormatSpiceValue(f.ReferenceVoltage),
                       FormatSpiceValue(f.MaxGain),
                       FormatSpiceValue(f.RectifierResistance),
                       FormatSpiceValue(f.InputResistance),
                       FormatSpiceValue(f.OutputResistance),
                       FormatSpiceValue(f.BiasRatio),
                       FormatSpiceValue(f.Headroom),
                       FormatSpiceValue(f.SupplyCurrent));
}

std::string
FormatOta(const Ota &ota, const std::vector<int> &nodes, std::vector<std::string> &model_names, std::string &models) {
    const OtaParameters f = ota.GetEffectiveParameters();
    AddModelLine(GetOtaSubcircuitName(), FormatOtaSubcircuit(), model_names, models);
    return std::format("X-{} {} {} {} {} {} {} {} GMK={} VBIAS={} RBIAS={} IABCMAX={} RIN={} ROUT={} VHR={} IQ={} "
                       "VBIASTC={} CIN={} COUT={} IDIODE={} VOS={} IB={} IOS={} NOISE={} LINDIODES={}\n",
                       ota.GetName(),
                       nodes[0],
                       nodes[1],
                       nodes[2],
                       nodes[3],
                       nodes[4],
                       nodes[5],
                       GetOtaSubcircuitName(),
                       FormatSpiceValue(f.TransconductancePerAmp),
                       FormatSpiceValue(f.BiasPinDrop),
                       FormatSpiceValue(f.BiasPinResistance),
                       FormatSpiceValue(f.MaxBiasCurrent),
                       FormatSpiceValue(f.InputResistance),
                       FormatSpiceValue(f.OutputResistance),
                       FormatSpiceValue(f.Headroom),
                       FormatSpiceValue(f.SupplyCurrent),
                       FormatSpiceValue(f.BiasPinDropTempco),
                       FormatSpiceValue(f.InputCapacitance),
                       FormatSpiceValue(f.OutputCapacitance),
                       FormatSpiceValue(f.DiodeBiasCurrent),
                       FormatSpiceValue(f.InputOffsetVoltage),
                       FormatSpiceValue(f.InputBiasCurrent),
                       FormatSpiceValue(f.InputOffsetCurrent),
                       FormatSpiceValue(f.NoiseDensityVPerSqrtHz),
                       f.LinearizingDiodes ? 1 : 0);
}

std::string FormatOtaBuffer(const OtaBuffer &buffer,
                            const std::vector<int> &nodes,
                            std::vector<std::string> &model_names,
                            std::string &models) {
    const std::string model_name = buffer.GetSpiceModelName();
    AddModelLine(model_name, FormatOtaBufferSubcircuit(model_name, buffer.GetParameters()), model_names, models);
    return std::format("X-{} {} {} {} {}\n", buffer.GetName(), nodes[0], nodes[1], nodes[2], model_name);
}

std::string FormatComparator(const Comparator &comparator,
                             const std::vector<int> &nodes,
                             std::vector<std::string> &model_names,
                             std::string &models) {
    const ComparatorParameters f = comparator.GetEffectiveParameters();
    AddModelLine(GetComparatorSubcircuitName(), FormatComparatorSubcircuit(), model_names, models);
    return std::format("X-{} {} {} {} {} {} {} STAGE={} AVOL={} RIN={} RSINK={} ISINK={} RLEAK={} VNH={} VPH={} "
                       "VHYST={} TPD={} IQ={}\n",
                       comparator.GetName(),
                       nodes[0],
                       nodes[1],
                       nodes[2],
                       nodes[3],
                       nodes[4],
                       GetComparatorSubcircuitName(),
                       f.OutputStage == ComparatorOutputStage::PUSH_PULL ? 1 : 0,
                       FormatSpiceValue(f.OpenLoopGain),
                       FormatSpiceValue(f.InputResistance),
                       FormatSpiceValue(f.SinkResistance),
                       FormatSpiceValue(f.MaxSinkCurrent),
                       FormatSpiceValue(f.PullUpLeakageResistance),
                       FormatSpiceValue(f.NegativeHeadroom),
                       FormatSpiceValue(f.PositiveHeadroom),
                       FormatSpiceValue(f.HysteresisVoltage),
                       FormatSpiceValue(f.PropagationDelaySeconds),
                       FormatSpiceValue(f.SupplyCurrent));
}

std::string FormatLinearRegulator(const LinearRegulator &regulator,
                                  const std::vector<int> &nodes,
                                  std::vector<std::string> &model_names,
                                  std::string &models) {
    const LinearRegulatorParameters &f = regulator.GetParameters();
    AddModelLine(GetLinearRegulatorSubcircuitName(), FormatLinearRegulatorSubcircuit(), model_names, models);
    return std::format("X-{} {} {} {} {} VREG={} VDO={} ROUT={} ILIM={} IQ={} PSRR={} ADJ={}\n",
                       regulator.GetName(),
                       nodes[0],
                       nodes[1],
                       nodes[2],
                       GetLinearRegulatorSubcircuitName(),
                       FormatSpiceValue(f.RegulatedVoltage),
                       FormatSpiceValue(f.DropoutVoltage),
                       FormatSpiceValue(f.OutputResistance),
                       FormatSpiceValue(f.CurrentLimit),
                       FormatSpiceValue(f.QuiescentCurrent),
                       FormatSpiceValue(f.PsrrDecibels),
                       f.IsAdjustable ? 1 : 0);
}

std::string FormatChargePump(const ChargePump &pump,
                             const std::vector<int> &nodes,
                             std::vector<std::string> &model_names,
                             std::string &models) {
    const ChargePumpParameters f = pump.GetEffectiveParameters();
    AddModelLine(GetChargePumpSubcircuitName(), FormatChargePumpSubcircuit(), model_names, models);
    return std::format("X-{} {} {} {} {} {} {} TOPO={} MODE={} BOOST={} FSW={} ROUT={} RSW={} VD={} IQ={} IMAX={}\n",
                       pump.GetName(),
                       nodes[0],
                       nodes[1],
                       nodes[2],
                       nodes[3],
                       nodes[4],
                       GetChargePumpSubcircuitName(),
                       GetChargePumpTopologyName(f.Topology),
                       GetChargePumpSimulationModeName(f.SimulationMode),
                       pump.IsBoostEnabled() ? 1 : 0,
                       FormatSpiceValue(f.SwitchingFrequencyHz),
                       FormatSpiceValue(f.OutputResistance),
                       FormatSpiceValue(f.SwitchResistance),
                       FormatSpiceValue(f.DiodeDrop),
                       FormatSpiceValue(f.QuiescentCurrent),
                       FormatSpiceValue(f.MaxOutputCurrent));
}

std::string FormatDualRailChargePump(const DualRailChargePump &pump,
                                     const std::vector<int> &nodes,
                                     std::vector<std::string> &model_names,
                                     std::string &models) {
    const DualRailChargePumpParameters f = pump.GetEffectiveParameters();
    AddModelLine(GetDualRailChargePumpSubcircuitName(), FormatDualRailChargePumpSubcircuit(), model_names, models);
    return std::format(
        "X-{} {} {} {} {} {} {} {} MODE={} BOOST={} FSW={} ROUT={} RSW={} VD={} IQ={} IMAX={} CBOOST={} KCROSS={}\n",
        pump.GetName(),
        nodes[0],
        nodes[1],
        nodes[2],
        nodes[3],
        nodes[4],
        nodes[5],
        GetDualRailChargePumpSubcircuitName(),
        GetChargePumpSimulationModeName(f.SimulationMode),
        pump.IsBoostEnabled() ? 1 : 0,
        FormatSpiceValue(f.SwitchingFrequencyHz),
        FormatSpiceValue(f.OutputResistance),
        FormatSpiceValue(f.SwitchResistance),
        FormatSpiceValue(f.DiodeDrop),
        FormatSpiceValue(f.QuiescentCurrent),
        FormatSpiceValue(f.MaxOutputCurrent),
        FormatSpiceValue(f.BoostCapacitance),
        FormatSpiceValue(f.CrossCouplingFactor));
}

std::string FormatFidelityComment(const Component &component) {
    if (component.GetFidelity() == ComponentFidelity::IDEAL) {
        return std::format("* {} fidelity=IDEAL\n", component.GetName());
    }
    return {};
}

std::string FormatDiodePart(const Circuit &circuit,
                            const Diode &diode,
                            const std::vector<int> &nodes,
                            std::vector<std::string> &model_names,
                            std::string &models) {
    if (diode.GetFidelity() == ComponentFidelity::IDEAL) {
        if (const auto resolved = ResolveDiodeParameters(circuit, diode)) {
            const std::string model_name = std::format("DIDEAL_{}", diode.GetName());
            AddModelLine(model_name,
                         FormatDiodeModel(model_name, MakeIdealDiodeParameters(diode.GetType(), *resolved)),
                         model_names,
                         models);
            return std::format("{} {} {} {}\n", diode.GetName(), nodes[0], nodes[1], model_name)
                 + FormatFidelityComment(diode);
        }
        return std::format("{} {} {} {}\n", diode.GetName(), nodes[0], nodes[1], diode.GetSpiceModelName())
             + FormatFidelityComment(diode);
    }
    const std::string model_name = diode.GetSpiceModelName();
    if (!diode.HasLibraryModel()) {
        AddModelLine(model_name, FormatDiodeModel(model_name, diode.GetParameters()), model_names, models);
    }
    return std::format("{} {} {} {}\n", diode.GetName(), nodes[0], nodes[1], model_name);
}

std::string FormatBJTPart(const Circuit &circuit,
                          const BJT &bjt,
                          const std::vector<int> &nodes,
                          std::vector<std::string> &model_names,
                          std::string &models) {
    if (bjt.GetFidelity() == ComponentFidelity::IDEAL) {
        if (const auto resolved = ResolveBJTParameters(circuit, bjt)) {
            const std::string model_name = std::format("QIDEAL_{}", bjt.GetName());
            AddModelLine(model_name,
                         FormatBJTModel(bjt.GetType(), model_name, MakeIdealBJTParameters(*resolved)),
                         model_names,
                         models);
            return std::format("{} {} {} {} {}\n", bjt.GetName(), nodes[0], nodes[1], nodes[2], model_name)
                 + FormatFidelityComment(bjt);
        }
        return std::format("{} {} {} {} {}\n", bjt.GetName(), nodes[0], nodes[1], nodes[2], bjt.GetSpiceModelName())
             + FormatFidelityComment(bjt);
    }
    const std::string model_name = bjt.GetSpiceModelName();
    if (!bjt.HasLibraryModel()) {
        AddModelLine(model_name, FormatBJTModel(bjt.GetType(), model_name, bjt.GetParameters()), model_names, models);
    }
    return std::format("{} {} {} {} {}\n", bjt.GetName(), nodes[0], nodes[1], nodes[2], model_name);
}

std::string FormatMOSFETPart(const Circuit &circuit,
                             const MOSFET &mosfet,
                             const std::vector<int> &nodes,
                             std::vector<std::string> &model_names,
                             std::string &models) {
    if (mosfet.GetFidelity() == ComponentFidelity::IDEAL) {
        if (const auto resolved = ResolveMOSFETParameters(circuit, mosfet)) {
            const MOSFETParameters ideal = MakeIdealMOSFETParameters(*resolved);
            const std::string model_name = std::format("MIDEAL_{}", mosfet.GetName());
            AddModelLine(model_name, FormatMOSFETModel(mosfet.GetType(), model_name, ideal), model_names, models);
            return std::format("{} {} {} {} {} {} W={} L={}\n",
                               mosfet.GetName(),
                               nodes[0],
                               nodes[1],
                               nodes[2],
                               nodes[2],
                               model_name,
                               ideal.Width,
                               ideal.Length)
                 + FormatFidelityComment(mosfet);
        }
    }
    const std::string model_name = mosfet.GetSpiceModelName();
    if (mosfet.HasLibraryModel()) {
        const LibraryModel *library = circuit.FindLibraryModel(mosfet.GetLibraryModel());
        if (library != nullptr && IsVdmosLibraryModel(*library)) {
            return std::format("{} {} {} {} {}\n", mosfet.GetName(), nodes[0], nodes[1], nodes[2], model_name)
                 + FormatFidelityComment(mosfet);
        }
        return std::format("{} {} {} {} {} {}\n", mosfet.GetName(), nodes[0], nodes[1], nodes[2], nodes[2], model_name)
             + FormatFidelityComment(mosfet);
    }
    const MOSFETParameters &parameters = mosfet.GetParameters();
    AddModelLine(model_name, FormatMOSFETModel(mosfet.GetType(), model_name, parameters), model_names, models);
    return std::format("{} {} {} {} {} {} W={} L={}\n",
                       mosfet.GetName(),
                       nodes[0],
                       nodes[1],
                       nodes[2],
                       nodes[2],
                       model_name,
                       parameters.Width,
                       parameters.Length);
}

std::string FormatJFETPart(const Circuit &circuit,
                           const JFET &jfet,
                           const std::vector<int> &nodes,
                           std::vector<std::string> &model_names,
                           std::string &models) {
    if (jfet.GetFidelity() == ComponentFidelity::IDEAL) {
        if (const auto resolved = ResolveJFETParameters(circuit, jfet)) {
            const std::string model_name = std::format("JIDEAL_{}", jfet.GetName());
            AddModelLine(model_name,
                         FormatJFETModel(jfet.GetType(), model_name, MakeIdealJFETParameters(*resolved)),
                         model_names,
                         models);
            return std::format("{} {} {} {} {}\n", jfet.GetName(), nodes[0], nodes[1], nodes[2], model_name)
                 + FormatFidelityComment(jfet);
        }
        return std::format("{} {} {} {} {}\n", jfet.GetName(), nodes[0], nodes[1], nodes[2], jfet.GetSpiceModelName())
             + FormatFidelityComment(jfet);
    }
    const std::string model_name = jfet.GetSpiceModelName();
    if (!jfet.HasLibraryModel()) {
        AddModelLine(model_name,
                     FormatJFETModel(jfet.GetType(), model_name, jfet.GetParameters()),
                     model_names,
                     models);
    }
    return std::format("{} {} {} {} {}\n", jfet.GetName(), nodes[0], nodes[1], nodes[2], model_name);
}

struct ModeledPartFormatter {
    bool (*Matches)(ComponentType);
    std::string (*Format)(const Circuit &,
                          const Component &,
                          const std::vector<int> &,
                          std::vector<std::string> &,
                          std::string &);
};

template <typename Part,
          std::string (*FormatFn)(const Part &, const std::vector<int> &, std::vector<std::string> &, std::string &)>
std::string FormatSimpleModeled(const Circuit & /*circuit*/,
                                const Component &component,
                                const std::vector<int> &nodes,
                                std::vector<std::string> &model_names,
                                std::string &models) {
    return FormatFn(static_cast<const Part &>(component), nodes, model_names, models);
}

template <
    typename Part,
    std::string (
        *FormatFn)(const Circuit &, const Part &, const std::vector<int> &, std::vector<std::string> &, std::string &)>
std::string FormatCircuitModeled(const Circuit &circuit,
                                 const Component &component,
                                 const std::vector<int> &nodes,
                                 std::vector<std::string> &model_names,
                                 std::string &models) {
    return FormatFn(circuit, static_cast<const Part &>(component), nodes, model_names, models);
}

constexpr auto MODELED_PART_FORMATTERS = std::to_array<ModeledPartFormatter>({
    {&IsDiode, &FormatCircuitModeled<Diode, &FormatDiodePart>},
    {&IsBJT, &FormatCircuitModeled<BJT, &FormatBJTPart>},
    {&IsIGBT, &FormatSimpleModeled<IGBT, &FormatIGBT>},
    {&IsTriode, &FormatSimpleModeled<Triode, &FormatTriode>},
    {&IsPentode, &FormatSimpleModeled<Pentode, &FormatPentode>},
    {&IsBbd, &FormatSimpleModeled<Bbd, &FormatBbd>},
    {&IsBbdClockDriver, &FormatSimpleModeled<BbdClockDriver, &FormatBbdClockDriver>},
    {&IsCompander, &FormatSimpleModeled<Compander, &FormatCompander>},
    {&IsOta, &FormatSimpleModeled<Ota, &FormatOta>},
    {&IsOtaBuffer, &FormatSimpleModeled<OtaBuffer, &FormatOtaBuffer>},
    {&IsComparator, &FormatSimpleModeled<Comparator, &FormatComparator>},
    {&IsLinearRegulator, &FormatSimpleModeled<LinearRegulator, &FormatLinearRegulator>},
    {&IsChargePump, &FormatSimpleModeled<ChargePump, &FormatChargePump>},
    {&IsDualRailChargePump, &FormatSimpleModeled<DualRailChargePump, &FormatDualRailChargePump>},
    {&IsJFET, &FormatCircuitModeled<JFET, &FormatJFETPart>},
});

/**
 * @brief   The line of a diode, a transistor or an IGBT, with the line of its model added to models the first time it
 * comes up.
 * @details A library model is written once, with the other library models, after the parts. The body of a MOSFET is
 *          tied to its source, past its probe, so the source current includes it; a library model brings its own
 *          channel size.
 */
std::string FormatModeledPart(const Circuit &circuit,
                              const Component &component,
                              const std::vector<int> &nodes,
                              std::vector<std::string> &model_names,
                              std::string &models) {
    const ComponentType type = component.GetType();
    const auto found = std::ranges::find_if(MODELED_PART_FORMATTERS,
                                            [type](const ModeledPartFormatter &entry) { return entry.Matches(type); });
    if (found != MODELED_PART_FORMATTERS.end()) {
        return found->Format(circuit, component, nodes, model_names, models);
    }
    return FormatMOSFETPart(circuit, static_cast<const MOSFET &>(component), nodes, model_names, models);
}

/**
 * @brief   Every library model of a circuit, under the names the parts use, after the models of the parts.
 */
std::string FormatLibraryModels(const std::vector<LibraryModel> &library_models) {
    std::string text;
    for (const LibraryModel &model : library_models) {
        text += FormatLibraryModel(model);
    }
    return text;
}

/**
 * @struct  NetlistExtras
 * @brief   What the lines of the parts add to a netlist beside themselves: the models they use, each written once,
 *          and the nodes they take past the ones of the circuit.
 */
struct NetlistExtras {
    std::vector<std::string> ModelNames;
    std::string Models;
    int NextExtraNode = 0;
};

/// The netlist option a circuit with a fuse or a thyristor writes: the Gear integration, since the trapezoidal rule
/// rings for ever on an inductor whose current an opened fuse or a released thyristor cuts.
constexpr std::string_view GEAR_INTEGRATION_OPTION = ".options method=gear\n";

/**
 * @brief   A capacitor's initial condition is a voltage and an inductor's a current; ngspice reads both as IC= and
 *          only uses them in a transient with uic.
 */
std::string FormatReactivePart(const Component &component, const std::vector<int> &nodes) {
    std::string line =
        std::format("{} {} {} {}", component.GetName(), nodes[0], nodes[1], FormatComponentValue(component));
    if (const std::optional<double> initial = component.GetInitialCondition()) {
        line += std::format(" IC={}", FormatSpiceValue(*initial));
    }
    return line + "\n";
}

/**
 * @brief   One ".ic" or ".nodeset" line per node with a marker of the kind; a node two markers give the same voltage is
 *          written once, and CheckCircuit() refuses two different ones.
 * @details A node inside a block is written at the top, named by the instances down to it ("X1.X2.5"), as ngspice
 *          does not take either card inside a ".subckt": one line per instance.
 */
std::string FormatNodeVoltages(const Circuit &circuit, const NodeVoltageKind kind) {
    const std::string_view directive = kind == NodeVoltageKind::INITIAL ? ".ic" : ".nodeset";
    std::map<std::pair<std::vector<std::string>, int>, double> volts_by_node;
    for (const NodeVoltageTarget &target : ResolveNodeVoltages(circuit, kind)) {
        volts_by_node.try_emplace({target.Path, target.Node}, target.Volts);
    }
    std::string text;
    for (const auto &[address, volts] : volts_by_node) {
        const auto &[path, node] = address;
        const std::string name =
            path.empty() ? std::format("{}", node) : std::format("{}.{}", FormatInstancePath(path), node);
        text += std::format("{} V({})={}\n", directive, name, FormatSpiceValue(volts));
    }
    return text;
}

/**
 * @brief   The ".options" line of what the user changed in the solver, or nothing when every option is the default.
 * @details A circuit with a fuse that leaves the method to the program asks for Gear on a line of its own, so an option
 *          line never says the method twice.
 */
std::string FormatSolverOptions(const Circuit &circuit) {
    const SolverOptions &options = circuit.GetSolverOptions();
    std::string line;
    const auto add = [&line](const std::string_view name, const double value, const double default_value) {
        if (value != default_value) {
            line += std::format(" {}={}", name, FormatSpiceValue(value));
        }
    };
    add("reltol", options.RelativeTolerance, DEFAULT_RELATIVE_TOLERANCE);
    add("abstol", options.CurrentToleranceAmperes, DEFAULT_CURRENT_TOLERANCE_AMPERES);
    add("vntol", options.VoltageToleranceVolts, DEFAULT_VOLTAGE_TOLERANCE_VOLTS);
    add("tnom", options.NominalTemperatureCelsius, DEFAULT_NOMINAL_TEMPERATURE_CELSIUS);
    if (options.Method != IntegrationMethod::DEFAULT) {
        line += options.Method == IntegrationMethod::GEAR ? " method=gear" : " method=trap";
    } else if (circuit.HasFuse() || circuit.HasThyristor()) {
        return std::string(GEAR_INTEGRATION_OPTION) + (line.empty() ? "" : ".options" + line + "\n");
    }
    return line.empty() ? std::string() : ".options" + line + "\n";
}

/**
 * @brief   A pulse from the terminal to ground. The part fixes its own rise and fall times, a small share of the
 *          period, so the user never sets them.
 * @details A comment carries the raw figures too, since the pulse width clamps to zero for a duty share below the edge
 *          and would otherwise hide a duty-cycle edit from model reuse.
 */
std::string FormatClock(const Clock &clock, const std::vector<int> &nodes) {
    const ClockParameters &figures = clock.GetParameters();
    const double period = 1.0 / figures.Frequency;
    const double edge = CLOCK_EDGE_FRACTION * period;
    // Half of each edge lies above half the level, so the flat top is a whole edge shorter than the duty share
    const double width = std::max(figures.DutyCycle * period - edge, 0.0);
    return std::format("{} {} 0 DC 0 PULSE(0 {} {} {} {} {} {})\n",
                       clock.GetName(),
                       nodes[0],
                       FormatSpiceValue(figures.LogicLevel),
                       FormatSpiceValue(figures.StartDelay),
                       FormatSpiceValue(edge),
                       FormatSpiceValue(edge),
                       FormatSpiceValue(width),
                       FormatSpiceValue(period))
         + std::format("* {} clock F={} DUTY={} LEVEL={} DELAY={}\n",
                       clock.GetName(),
                       figures.Frequency,
                       figures.DutyCycle,
                       figures.LogicLevel,
                       figures.StartDelay);
}

/**
 * @brief   ngspice follows the current through a voltage source: the controlling part's own, or its probe.
 */
std::string
FormatCurrentControlledSource(const Circuit &circuit, const ControlledSource &source, const std::vector<int> &nodes) {
    const std::string &current = source.GetControllingCurrent();
    const std::string control = FindControllingSource(circuit, current).value_or(current);
    return std::format("{} {} {} {} {}\n", source.GetName(), nodes[0], nodes[1], control, FormatComponentValue(source));
}

/**
 * @brief   A source the checks refuse still shows in the Netlist window, with its expression as the user wrote it.
 */
std::string
FormatBehavioralSource(const Circuit &circuit, const BehavioralSource &source, const std::vector<int> &nodes) {
    const auto expression = TranslateBehavioralExpression(
        source.GetExpression(),
        [&circuit](const std::string_view net) { return circuit.FindNodeOfNet(net); },
        [&circuit](const std::string_view current) { return FindControllingSource(circuit, current); });
    return std::format("{} {} {} {}={}\n",
                       source.GetName(),
                       nodes[0],
                       nodes[1],
                       source.GetType() == ComponentType::BEHAVIORAL_VOLTAGE ? "V" : "I",
                       expression.value_or(source.GetExpression()));
}

std::string FormatSubcircuitInstance(const SubcircuitInstance &instance, const std::vector<int> &nodes) {
    std::string line = instance.GetName();
    for (const int node : nodes) {
        line += std::format(" {}", node);
    }
    line += std::format(" {}", instance.GetDefinitionName());
    for (const auto &[name, parameter] : instance.GetParameters()) {
        line += std::format(" {}={}", name, FormatSpiceValue(parameter));
    }
    return line + "\n";
}

/**
 * @brief   The ideal op-amp takes one extra node for its gain stage; a macromodel is a subcircuit, written once for
 *          every op-amp of its model.
 */
std::string FormatOpAmpPart(const OpAmp &op_amp, const std::vector<int> &nodes, NetlistExtras &extras) {
    if (op_amp.IsIdeal()) {
        AddModelLine(GetIdealOpAmpModelName(), FormatIdealOpAmpModel(), extras.ModelNames, extras.Models);
        return FormatIdealOpAmp(op_amp, nodes, extras.NextExtraNode++);
    }
    const std::string subcircuit = op_amp.GetSpiceModelName();
    AddModelLine(subcircuit,
                 FormatOpAmpSubcircuit(subcircuit, op_amp.GetParameters()),
                 extras.ModelNames,
                 extras.Models);
    return std::format("X-{} {} {} {} {} {} {}\n",
                       op_amp.GetName(),
                       nodes[0],
                       nodes[1],
                       nodes[2],
                       nodes[3],
                       nodes[4],
                       subcircuit);
}

/**
 * @brief   The wiper, terminal 3, splits the track into two resistors.
 * @details A comment carries the total resistance, wiper position, and taper too, since the track resistances clamp to
 *          a minimum and would otherwise hide an edit near either end from model reuse.
 */
std::string FormatPotentiometer(const Potentiometer &pot, const std::vector<int> &nodes) {
    std::string lines;
    const double first = pot.GetFirstTrackResistance();
    const double second = pot.GetSecondTrackResistance();
    for (const PotentiometerBranch &branch : GetPotentiometerBranches(pot.GetType())) {
        const double resistance = branch.IsSecondTrack ? second : first;
        lines += std::format("R-{}{} {} {} {}\n",
                             pot.GetName(),
                             branch.Suffix,
                             nodes[branch.FirstNode],
                             nodes[branch.SecondNode],
                             FormatSpiceValue(resistance));
    }
    lines += std::format("* {} potentiometer R={} WIPER={} TAPER={}\n",
                         pot.GetName(),
                         pot.GetValue(),
                         pot.GetWiper(),
                         GetPotentiometerTaperName(pot.GetTaper()));
    return lines;
}

std::string
FormatVoltageSwitch(const VoltageControlledSwitch &controlled, const std::vector<int> &nodes, NetlistExtras &extras) {
    const std::string model_name = std::format("SW-{}", controlled.GetName());
    AddModelLine(model_name,
                 FormatSwitchModel(model_name, controlled.GetParameters()),
                 extras.ModelNames,
                 extras.Models);
    return std::format("{} {} {} {} {} {}\n", controlled.GetName(), nodes[0], nodes[1], nodes[2], nodes[3], model_name);
}

/**
 * @brief   The coil is its resistance and its inductance in series, and the contact follows the voltage on the
 *          resistance, which is the coil current, so it closes and opens as the current builds and dies away.
 */
std::string FormatRelay(const Relay &relay, const std::vector<int> &nodes, NetlistExtras &extras) {
    const RelayParameters &figures = relay.GetParameters();
    const int coil_middle = extras.NextExtraNode++;
    const std::string model_name = std::format("SW-{}", relay.GetName());
    AddModelLine(model_name,
                 FormatSwitchModel(model_name, relay.GetContactParameters()),
                 extras.ModelNames,
                 extras.Models);
    return std::format("R-{0}coil {1} {2} {3}\nL-{0}coil {2} {4} {5}\n",
                       relay.GetName(),
                       nodes[2],
                       coil_middle,
                       FormatSpiceValue(figures.CoilResistance),
                       nodes[3],
                       FormatSpiceValue(figures.CoilInductance))
         + std::format("S-{} {} {} {} {} {}\n", relay.GetName(), nodes[0], nodes[1], nodes[2], coil_middle, model_name);
}

/**
 * @brief   A subcircuit that heats with the current through it; see FormatFuseSubcircuit().
 */
std::string FormatFuse(const Fuse &fuse, const std::vector<int> &nodes, NetlistExtras &extras) {
    const FuseParameters &figures = fuse.GetParameters();
    AddModelLine(GetFuseSubcircuitName(), FormatFuseSubcircuit(), extras.ModelNames, extras.Models);
    return std::format("X-{} {} {} {} Ih={} Tau={} Rc={} Rb={}\n",
                       fuse.GetName(),
                       nodes[0],
                       nodes[1],
                       GetFuseSubcircuitName(),
                       FormatSpiceValue(figures.RatedCurrent),
                       FormatSpiceValue(GetCoolingTimeConstant(figures)),
                       FormatSpiceValue(figures.ColdResistance),
                       FormatSpiceValue(figures.BlownResistance));
}

/**
 * @struct  ThyristorSubcircuit
 * @brief   The name and the text of the subcircuit a kind of thyristor is written as.
 */
struct ThyristorSubcircuit {
    const char *Name;
    std::string Text;
};

/**
 * @brief   Picks the subcircuit of a kind of thyristor: the two-transistor pair of an SCR, the anti-parallel pairs of a
 *          TRIAC, or the pair with a turn-off path of a GTO.
 */
ThyristorSubcircuit GetThyristorSubcircuit(const ComponentType type) {
    if (type == ComponentType::TRIAC) {
        return {.Name = GetTriacSubcircuitName(), .Text = FormatTriacSubcircuit()};
    }
    if (type == ComponentType::GTO) {
        return {.Name = GetGtoSubcircuitName(), .Text = FormatGtoSubcircuit()};
    }
    return {.Name = GetThyristorSubcircuitName(), .Text = FormatThyristorSubcircuit()};
}

/**
 * @brief   An instance of the subcircuit of an SCR, a TRIAC or a GTO, which takes the gate and slope resistances; see
 *          FormatThyristorSubcircuit(), FormatTriacSubcircuit() and FormatGtoSubcircuit().
 * @details It also carries every figure the native Nodalys device compiles from, so the netlist is a faithful key for
 *          model reuse: the on-state line (V0), the blocking resistance (ROFF), the holding and gate trigger currents
 *          (IH, IGT), the gate threshold (VGT), the breakover (VBO), the critical dv/dt (DVDT), the turn-off time (TQ),
 *          the temperature coefficient of the holding current (KIH) and the GTO gate turn-off current (IGQ). The
 *          direction is the subcircuit itself: a TRIAC conducts both ways, an SCR and a GTO one way. The display
 *          subcircuit declares the figures but does not use them; Nodalys reads them from the part.
 */
std::string FormatThyristor(const Thyristor &thyristor, const std::vector<int> &nodes, NetlistExtras &extras) {
    const ThyristorParameters &figures = thyristor.GetParameters();
    const ThyristorSubcircuit subcircuit = GetThyristorSubcircuit(thyristor.GetType());
    AddModelLine(subcircuit.Name, subcircuit.Text, extras.ModelNames, extras.Models);
    return std::format("X-{} {} {} {} {} RG={} RT={} V0={} ROFF={} IH={} IGT={} VGT={} VBO={} DVDT={} TQ={} KIH={} "
                       "IGQ={}\n",
                       thyristor.GetName(),
                       nodes[0],
                       nodes[1],
                       nodes[2],
                       subcircuit.Name,
                       FormatSpiceValue(figures.GateResistance),
                       FormatSpiceValue(figures.OnResistance),
                       FormatSpiceValue(figures.OnThresholdVoltage),
                       FormatSpiceValue(figures.OffResistance),
                       FormatSpiceValue(figures.HoldingCurrent),
                       FormatSpiceValue(figures.GateTriggerCurrent),
                       FormatSpiceValue(figures.GateTriggerVoltage),
                       FormatSpiceValue(figures.BreakoverVoltage),
                       FormatSpiceValue(figures.CriticalDvDt),
                       FormatSpiceValue(figures.TurnOffTime),
                       FormatSpiceValue(figures.HoldingCurrentTemperatureCoefficient),
                       FormatSpiceValue(figures.GateTurnOffCurrent));
}

/**
 * @brief   An instance of the subcircuit that breaks over either way and holds; see FormatDiacSubcircuit().
 */
std::string FormatDiac(const Diac &diac, const std::vector<int> &nodes, NetlistExtras &extras) {
    const DiacParameters &figures = diac.GetParameters();
    AddModelLine(GetDiacSubcircuitName(), FormatDiacSubcircuit(), extras.ModelNames, extras.Models);
    return std::format("X-{} {} {} {} VBO={} V0={} RT={} IH={} ROFF={}\n",
                       diac.GetName(),
                       nodes[0],
                       nodes[1],
                       GetDiacSubcircuitName(),
                       FormatSpiceValue(figures.BreakoverVoltage),
                       FormatSpiceValue(figures.OnThresholdVoltage),
                       FormatSpiceValue(figures.OnResistance),
                       FormatSpiceValue(figures.HoldingCurrent),
                       FormatSpiceValue(figures.OffResistance));
}

/**
 * @brief   Two inductors, each behind the resistance of its winding, coupled by a K element.
 */
std::string FormatTransformer(const Transformer &transformer, const std::vector<int> &nodes, NetlistExtras &extras) {
    const std::string resistance = FormatSpiceValue(transformer.GetParameters().WindingResistance);
    const int primary_middle = extras.NextExtraNode++;
    const int secondary_middle = extras.NextExtraNode++;
    const std::string &name = transformer.GetName();
    return std::format("R-{0}p {1} {2} {3}\nL-{0}p {2} {4} {5}\n",
                       name,
                       nodes[0],
                       primary_middle,
                       resistance,
                       nodes[1],
                       FormatSpiceValue(transformer.GetValue()))
         + std::format("R-{0}s {1} {2} {3}\nL-{0}s {2} {4} {5}\n",
                       name,
                       nodes[2],
                       secondary_middle,
                       resistance,
                       nodes[3],
                       FormatSpiceValue(transformer.GetSecondaryInductance()))
         + std::format("K-{0} L-{0}p L-{0}s {1}\n", name, FormatSpiceValue(transformer.GetParameters().Coupling));
}

/**
 * @brief   A two-port TEM transmission line card read natively by Nodalys, keeping optional loss parameters omitted
 *          while lossless so standard SPICE readers recognize the `Z0`/`TD` form.
 */
std::string FormatTransmissionLine(const TransmissionLine &line, const std::vector<int> &nodes) {
    const TransmissionLineParameters &figures = line.GetParameters();
    std::string text = std::format("{} {} {} {} {} Z0={} TD={}",
                                   line.GetName(),
                                   nodes[0],
                                   nodes[1],
                                   nodes[2],
                                   nodes[3],
                                   FormatSpiceValue(line.GetValue()),
                                   FormatSpiceValue(figures.Delay));
    if (figures.DcResistance > 0.0) {
        text += std::format(" RDC={}", FormatSpiceValue(figures.DcResistance));
    }
    if (figures.SkinResistance > 0.0) {
        text += std::format(" RSKIN={} FREF={}",
                            FormatSpiceValue(figures.SkinResistance),
                            FormatSpiceValue(figures.ReferenceFrequency));
    }
    if (figures.DcConductance > 0.0) {
        text += std::format(" GDC={}", FormatSpiceValue(figures.DcConductance));
    }
    if (figures.LossTangent > 0.0) {
        text += std::format(" TAND={}", FormatSpiceValue(figures.LossTangent));
    }
    return text + "\n";
}

/**
 * @brief   A comment in place of a Touchstone block, which no SPICE element reads: the netlist names its nodes and its
 *          file, and Nodalys takes the S-parameters from the schematic.
 * @details The network itself is carried as comment lines too, the reference impedance and every S-parameter point,
 *          so editing the data changes the netlist and model reuse never serves a stale block.
 */
std::string FormatTouchstoneBlock(const TouchstoneBlock &block, const std::vector<int> &nodes) {
    std::string text = std::format("* {}", block.GetName());
    for (const int node : nodes) {
        text += std::format(" {}", node);
    }
    const std::string &file = block.GetFileName();
    text += std::format(" Touchstone block {}: S-parameters simulated by Nodalys only\n",
                        file.empty() ? std::string("without a file") : std::format("\"{}\"", file));
    // The network itself is carried too, so editing the S-parameters changes the netlist and reuse never runs stale
    const TouchstoneData &data = block.GetData();
    text += std::format("* {} Z0={}\n", block.GetName(), data.ReferenceOhms);
    for (const SParameterPoint &point : data.Points) {
        text += std::format("* {} S {}", block.GetName(), point.FrequencyHz);
        for (const std::complex<double> &element : point.Matrix) {
            text += std::format(" {} {}", element.real(), element.imag());
        }
        text += "\n";
    }
    return text;
}

std::string FormatTransferFunctionBlock(const Component &component, const std::vector<int> &nodes) {
    if (component.GetType() == ComponentType::LAPLACE_BLOCK) {
        const auto &block = static_cast<const LaplaceBlock &>(component);
        return std::format("E-{} {} {} {} {} LAPLACE {{{}}}\n",
                           block.GetName(),
                           nodes[2],
                           nodes[3],
                           nodes[0],
                           nodes[1],
                           block.FormatLaplaceExpression(CoefficientFormat::SPICE));
    }
    const auto &block = static_cast<const ZDomainBlock &>(component);
    return std::format("E-{} {} {} {} {} ZDOMAIN FS={} NUM=({}) DEN=({})\n",
                       block.GetName(),
                       nodes[2],
                       nodes[3],
                       nodes[0],
                       nodes[1],
                       FormatSpiceValue(block.GetSampleRateHz()),
                       FormatCoefficientList(block.GetNumerator(), CoefficientFormat::SPICE),
                       FormatCoefficientList(block.GetDenominator(), CoefficientFormat::SPICE));
}

/**
 * @brief   A comment in place of an RF block, which no SPICE element reads; it carries every figure the native Nodalys
 *          block compiles from, so the netlist is a faithful key for model reuse. An optional figure reads "none".
 */
std::string FormatRfBlock(const RfBlock &block, const std::vector<int> &nodes) {
    const RfBlockParameters &params = block.GetParameters();
    const auto figure = [](const std::optional<double> &value) {
        return value ? std::format("{}", *value) : std::string("none");
    };
    return std::format("* {} {} {} {} RF block: G={}dB NF={}dB P1dB={}dBm IIP3={}dBm Zin={} Zout={} "
                       "LOPN={}dBc/Hz LOFOFF={}Hz IQ={}A: simulated by Nodalys only\n",
                       block.GetName(),
                       nodes[0],
                       nodes[1],
                       nodes[2],
                       params.GainDecibels,
                       params.NoiseFigureDecibels,
                       figure(params.InputP1dBDbm),
                       figure(params.InputIip3Dbm),
                       params.InputImpedanceOhms,
                       params.OutputImpedanceOhms,
                       figure(params.LoPhaseNoiseDbcHz),
                       params.LoPhaseNoiseOffsetHz,
                       params.SupplyCurrentAmps);
}

/**
 * @brief   Formats the contact resistors of an SPDT, DPDT or 3PDT changeover switch.
 */
std::string FormatChangeoverSwitch(const ChangeoverSwitch &changeover, const std::vector<int> &nodes) {
    std::string lines;
    for (const ChangeoverBranch &branch : GetChangeoverBranches(changeover.GetType())) {
        const double resistance = branch.IsThrowB ? changeover.GetThrowBResistance() : changeover.GetThrowAResistance();
        lines += std::format("R-{}{} {} {} {}\n",
                             changeover.GetName(),
                             branch.Suffix,
                             nodes[branch.FirstNode],
                             nodes[branch.SecondNode],
                             FormatSpiceValue(resistance));
    }
    return lines;
}

/**
 * @brief   Formats a timed push button as a PWL control voltage driving a SPICE voltage-controlled switch.
 */
std::string FormatTimedPushButton(const Switch &contact, const std::vector<int> &nodes, NetlistExtras &extras) {
    const int ctrl_node = extras.NextExtraNode++;
    const std::string model_name = std::format("SW-{}", contact.GetName());
    const std::string model_line = std::format(".model {} SW(VT=0.5 VH=0 RON={} ROFF={})\n",
                                               model_name,
                                               FormatSpiceValue(SWITCH_CLOSED_RESISTANCE),
                                               FormatSpiceValue(SWITCH_OPEN_RESISTANCE));
    AddModelLine(model_name, model_line, extras.ModelNames, extras.Models);
    const std::vector<std::pair<double, double>> points = BuildPushButtonControlPoints(contact);
    std::string pwl;
    for (std::size_t index = 0; index < points.size(); ++index) {
        if (index > 0) {
            pwl += ' ';
        }
        pwl += std::format("{} {}", FormatSpiceValue(points[index].first), points[index].second);
    }
    const double first_value = points.empty() ? 0.0 : points.front().second;
    return std::format("V-{}_ctrl {} 0 DC {} PWL({})\nS-{} {} {} {} 0 {}\n",
                       contact.GetName(),
                       ctrl_node,
                       first_value,
                       pwl,
                       contact.GetName(),
                       nodes[0],
                       nodes[1],
                       ctrl_node,
                       model_name);
}

/**
 * @brief   Resistors, reactive parts, potentiometers and switches, which write a plain value or a fixed resistance.
 */
std::string FormatPassivePart(const Component &component, const std::vector<int> &nodes, NetlistExtras &extras) {
    switch (component.GetType()) {
    case ComponentType::CAPACITOR:
    case ComponentType::INDUCTOR:
        return FormatReactivePart(component, nodes);
    case ComponentType::POTENTIOMETER:
    case ComponentType::DUAL_POTENTIOMETER:
        return FormatPotentiometer(static_cast<const Potentiometer &>(component), nodes);
    case ComponentType::SWITCH:
    case ComponentType::PUSH_BUTTON: {
        const auto &contact = static_cast<const Switch &>(component);
        if (component.GetType() == ComponentType::PUSH_BUTTON && contact.HasTimedWindow()) {
            return FormatTimedPushButton(contact, nodes, extras);
        }
        return std::format("R-{} {} {} {}\n",
                           component.GetName(),
                           nodes[0],
                           nodes[1],
                           FormatSpiceValue(contact.GetResistance()));
    }
    case ComponentType::SPDT:
    case ComponentType::DPDT:
    case ComponentType::TPDT:
        return FormatChangeoverSwitch(static_cast<const ChangeoverSwitch &>(component), nodes);
    case ComponentType::RESISTOR:
    default:
        return std::format("{} {} {} {}\n", component.GetName(), nodes[0], nodes[1], FormatComponentValue(component));
    }
}

std::string FormatSourcePart(const Component &component, const std::vector<int> &nodes) {
    switch (component.GetType()) {
    case ComponentType::VOLTAGE_SOURCE:
    case ComponentType::CURRENT_SOURCE:
        return FormatSource(static_cast<const Source &>(component), nodes);
    case ComponentType::CLOCK:
        return FormatClock(static_cast<const Clock &>(component), nodes);
    case ComponentType::LOGIC_INPUT:
        // A constant source from its terminal to ground: the logic level when high, 0 V when low
        return std::format("{} {} 0 DC {}\n",
                           component.GetName(),
                           nodes[0],
                           FormatSpiceValue(static_cast<const LogicInput &>(component).GetVoltage()));
    case ComponentType::LOOP_PROBE:
        return std::format("V-{} {} {} DC 0\n", component.GetName(), nodes[0], nodes[1]);
    case ComponentType::VCC:
    default:
        return std::format("{} {} 0 DC {}\n", component.GetName(), nodes[0], FormatComponentValue(component));
    }
}

std::string
FormatControlledSourcePart(const Circuit &circuit, const Component &component, const std::vector<int> &nodes) {
    switch (component.GetType()) {
    case ComponentType::CCCS:
    case ComponentType::CCVS:
        return FormatCurrentControlledSource(circuit, static_cast<const ControlledSource &>(component), nodes);
    case ComponentType::VCVS:
    case ComponentType::VCCS:
    default:
        return std::format("{} {} {} {} {} {}\n",
                           component.GetName(),
                           nodes[0],
                           nodes[1],
                           nodes[2],
                           nodes[3],
                           FormatComponentValue(component));
    }
}

std::string FormatSwitchingPart(const Component &component, const std::vector<int> &nodes, NetlistExtras &extras) {
    switch (component.GetType()) {
    case ComponentType::RELAY:
        return FormatRelay(static_cast<const Relay &>(component), nodes, extras);
    case ComponentType::FUSE:
        return FormatFuse(static_cast<const Fuse &>(component), nodes, extras);
    case ComponentType::THYRISTOR:
    case ComponentType::TRIAC:
    case ComponentType::GTO:
        return FormatThyristor(static_cast<const Thyristor &>(component), nodes, extras);
    case ComponentType::DIAC:
        return FormatDiac(static_cast<const Diac &>(component), nodes, extras);
    case ComponentType::V_SWITCH:
    default:
        return FormatVoltageSwitch(static_cast<const VoltageControlledSwitch &>(component), nodes, extras);
    }
}

/**
 * @brief   Gates and flip-flops write their model once, then the elements that build the part from it.
 * @details A comment carries the output stage too, which the digital model and the bridges do not name, so an edit
 *          between push-pull and open-drain changes the netlist and model reuse never serves a stale part.
 */
std::string FormatLogicFamilyPart(const Component &component, const std::vector<int> &nodes, NetlistExtras &extras) {
    const auto &logic = static_cast<const LogicPart &>(component);
    extras.Models += FormatLogicModels(logic);
    const std::string_view output_mode =
        logic.GetParameters().OutputMode == LogicOutputMode::OPEN_DRAIN ? "OPEN_DRAIN" : "PUSH_PULL";
    return FormatLogicPart(logic, nodes, extras.NextExtraNode)
         + std::format("* {} logic OUTPUT={}\n", logic.GetName(), output_mode);
}

/**
 * @brief   The lines of one part, on the nodes its terminals reach, which are the probe nodes where it is probed.
 * @details Ground, labels, pin markers and the parts that only read a node write no line.
 */
std::string
FormatPart(const Circuit &circuit, const Component &component, const std::vector<int> &nodes, NetlistExtras &extras) {
    switch (GetFamily(component.GetType())) {
    case ComponentFamily::PASSIVE:
        return FormatPassivePart(component, nodes, extras);
    case ComponentFamily::SOURCE:
        return FormatSourcePart(component, nodes);
    case ComponentFamily::CONTROLLED_SOURCE:
        return FormatControlledSourcePart(circuit, component, nodes);
    case ComponentFamily::BEHAVIORAL_SOURCE:
        return FormatBehavioralSource(circuit, static_cast<const BehavioralSource &>(component), nodes);
    case ComponentFamily::SEMICONDUCTOR:
        return FormatModeledPart(circuit, component, nodes, extras.ModelNames, extras.Models);
    case ComponentFamily::SWITCHING:
        return FormatSwitchingPart(component, nodes, extras);
    case ComponentFamily::TRANSFORMER:
        return FormatTransformer(static_cast<const Transformer &>(component), nodes, extras);
    case ComponentFamily::TRANSMISSION_LINE:
        return FormatTransmissionLine(static_cast<const TransmissionLine &>(component), nodes);
    case ComponentFamily::NETWORK_DATA:
        return FormatTouchstoneBlock(static_cast<const TouchstoneBlock &>(component), nodes);
    case ComponentFamily::TRANSFER_FUNCTION:
        return FormatTransferFunctionBlock(component, nodes);
    case ComponentFamily::RF_BLOCK:
        return FormatRfBlock(static_cast<const RfBlock &>(component), nodes);
    case ComponentFamily::AMPLIFIER:
        return FormatOpAmpPart(static_cast<const OpAmp &>(component), nodes, extras);
    case ComponentFamily::BLOCK:
        return FormatSubcircuitInstance(static_cast<const SubcircuitInstance &>(component), nodes);
    case ComponentFamily::LOGIC_GATE:
    case ComponentFamily::FLIP_FLOP:
        return FormatLogicFamilyPart(component, nodes, extras);
    case ComponentFamily::MARKER:
    case ComponentFamily::LOGIC_DISPLAY:
    default:
        return {};
    }
}

/**
 * @brief   Whether a part only marks or reads its node, so the netlist has no element for it.
 */
bool WritesNoElement(const ComponentType type) {
    const ComponentFamily family = GetFamily(type);
    return family == ComponentFamily::MARKER || family == ComponentFamily::LOGIC_DISPLAY;
}

/**
 * @brief   Whether the netlist writes a part as one subcircuit instance: an op-amp macromodel, a fuse, a thyristor, a
 *          DIAC or an IGBT.
 * @note    An ideal op-amp is written as elements of its own, which the caller checks first.
 */
bool IsWrittenAsSubcircuit(const ComponentType type) {
    return type == ComponentType::OP_AMP || type == ComponentType::FUSE || IsThyristor(type)
        || type == ComponentType::DIAC || IsIGBT(type) || IsTriode(type) || IsPentode(type) || IsBbd(type)
        || IsBbdClockDriver(type) || IsCompander(type) || IsOta(type) || IsComparator(type) || IsLinearRegulator(type);
}

/**
 * @brief   The elements FormatIdealOpAmp() writes: the transconductance, resistor and capacitor of the gain stage, the
 *          two diodes that clamp it to the supplies and the output buffer.
 */
std::vector<std::string> GetIdealOpAmpElementNames(const std::string &name) {
    return {std::format("G-{}", name),
            std::format("R-{}", name),
            std::format("C-{}", name),
            std::format("D-{}-P", name),
            std::format("D-{}-N", name),
            std::format("E-{}", name)};
}

std::vector<std::string> GetSwitchElementNames(const Component &component) {
    const std::string &name = component.GetName();
    if (component.GetType() == ComponentType::PUSH_BUTTON && static_cast<const Switch &>(component).HasTimedWindow()) {
        return {std::format("S-{}", name)};
    }
    return {std::format("R-{}", name)};
}

std::vector<std::string> GetChangeoverElementNames(const Component &component) {
    const std::string &name = component.GetName();
    std::vector<std::string> names;
    for (const ChangeoverBranch &branch : GetChangeoverBranches(component.GetType())) {
        names.push_back(std::format("R-{}{}", name, branch.Suffix));
    }
    return names;
}

std::vector<std::string> GetPotentiometerElementNames(const Component &component) {
    const std::string &name = component.GetName();
    std::vector<std::string> names;
    for (const PotentiometerBranch &branch : GetPotentiometerBranches(component.GetType())) {
        names.push_back(std::format("R-{}{}", name, branch.Suffix));
    }
    return names;
}

} // namespace

/**
 * @brief   Writes the parts of a circuit as SPICE lines, with the models they use, and nothing around them.
 * @details This is what both the top netlist and the body of a ".subckt" block share: no title, options, initial
 *          voltages, library models, block definitions or ".end". The top netlist and each block add what belongs to
 *          them around it.
 * @param[in] circuit             Circuit to write.
 * @param[in] add_current_probes  As in WriteSpiceNetlist().
 * @return  One line per component, plus its probes, then one ".model" line per model in use and the subcircuits of
 *          the op-amp macromodels and fuses it needs.
 */
std::string WriteNetlistBody(const Circuit &circuit, const bool add_current_probes) {
    std::string body;
    const std::vector<std::string> controlling_currents = ListControllingCurrents(circuit.GetEntries());
    NetlistExtras extras{.ModelNames = {}, .Models = {}, .NextExtraNode = circuit.GetNodeCount()};
    for (const CircuitEntry &entry : circuit.GetEntries()) {
        const Component &component = *entry.Part;
        // Probed parts connect through the probe nodes; the probe lines follow the part
        std::vector<int> nodes = entry.Nodes;
        const std::string probes =
            ProbeTerminals(component,
                           ProbesFor(component, add_current_probes, CarriesCurrent(component, controlling_currents)),
                           nodes,
                           extras.NextExtraNode);
        body += FormatPart(circuit, component, nodes, extras);
        body += probes;
    }
    body += extras.Models;
    return body;
}

/**
 * @brief   Writes the circuit as a SPICE netlist, ready to hand to ngspice.
 * @param[in] circuit             Circuit to write.
 * @param[in] analysis            Optional analysis command, such as ".op", written right before ".end".
 * @param[in] add_current_probes  Adds a 0 V source in series with every terminal GetCurrentProbes() lists, named
 *                                by GetCurrentProbeName(), whose branch current is the terminal current; for
 *                                simulation only.
 * @return  One line per component, plus its probes, with node numbers as SPICE node names (0 is ground), then one
 *          ".model" line per model in use and one ".subckt" block per project-local definition, ending in ".end".
 *          Subcircuit instances use X lines, with their pins in definition order and their parameter overrides.
 * @note    Ground components produce no line; they only make their node 0. A supply rail becomes a DC voltage source
 *          from its node to ground. A part whose current controls a CCCS or CCVS gets a probe even without
 *          add_current_probes, unless it is a voltage source itself, since ngspice follows currents through voltage
 *          sources. An AC source writes its offset, AC magnitude and sine together, and every other waveform its
 *          starting value and its shape, so the same netlist works for .op, .ac and .tran. A clock writes a pulse whose
 *          rise and fall times are a fixed share of its period, and a logic input a DC level, both from their terminal
 *          to ground. A capacitor or inductor with an initial condition writes it as IC=, which only a transient with
 *          uic uses. The initial voltage of a node is one ".ic V(node)=value" line, which ngspice holds the node at
 * while it finds the operating point a transient starts from, and which every other analysis ignores. A nodeset is one
 * ".nodeset V(node)=value" line, the guess ngspice starts every operating point from. The solver options the user
 * changed are one ".options" line with reltol, abstol, vntol, tnom and method. Probes and the
 * gain stage of each ideal op-amp use nodes numbered after GetNodeCount(), so the circuit nodes keep their numbers.
 * Op-amp macromodels are subcircuits, written after the models. A fuse is an instance of a subcircuit written once with
 * the models, and a circuit with a fuse or a thyristor, in a block or not, writes
 *          ".options method=gear" once: the trapezoidal rule rings for ever on an inductor whose current an opened
 *          fuse or a released thyristor cuts. A thyristor is an instance of the imcsim_scr two-transistor subcircuit,
 *          written once with the models too.
 */
std::string WriteSpiceNetlist(const Circuit &circuit, const std::string_view analysis, const bool add_current_probes) {
    std::string netlist = "* imcsim netlist\n";
    netlist += WriteNetlistBody(circuit, add_current_probes);
    netlist += FormatSolverOptions(circuit);
    netlist += FormatNodeVoltages(circuit, NodeVoltageKind::INITIAL);
    netlist += FormatNodeVoltages(circuit, NodeVoltageKind::NODESET);
    netlist += FormatLibraryModels(circuit.GetLibraryModels());
    for (const SubcircuitDefinition *definition : OrderByUse(circuit.GetSubcircuits())) {
        netlist += FormatSubcircuit(*definition);
    }
    if (!analysis.empty()) {
        netlist += std::format("{}\n", analysis);
    }
    netlist += ".end\n";
    return netlist;
}

/**
 * @brief   Lists the elements ToSpiceNetlist() writes for a component, without its current probes.
 * @param[in] component  Any component.
 * @return  The component name for a part that is one element, such as "R1" or "Q1"; the elements of a part written
 *          as several, such as "R-RV1a" and "R-RV1b" for a potentiometer or "X-U1" for an op-amp macromodel, whose
 *          own elements ngspice names after it ("q.x-u1.q1"), "X-FU1" for a fuse subcircuit, "X-Q1" for the shown
 *          subcircuit of an IGBT, and the model, bridges and resistors of a logic part; nothing for ground, net labels,
 *          initial voltages, logic displays and subcircuit pin markers.
 */
std::vector<std::string> GetElementNames(const Component &component) {
    const std::string &name = component.GetName();
    const ComponentType type = component.GetType();
    if (WritesNoElement(type)) {
        return {};
    }
    if (IsLogicGate(type) || IsFlipFlop(type)) {
        return GetLogicElementNames(component);
    }
    if (type == ComponentType::OP_AMP && static_cast<const OpAmp &>(component).IsIdeal()) {
        return GetIdealOpAmpElementNames(name);
    }
    if (IsWrittenAsSubcircuit(type)) {
        return {std::format("X-{}", name)};
    }
    if (IsPotentiometer(type)) {
        return GetPotentiometerElementNames(component);
    }
    if (IsSwitch(type)) {
        return GetSwitchElementNames(component);
    }
    if (IsChangeoverSwitch(type)) {
        return GetChangeoverElementNames(component);
    }
    if (type == ComponentType::LOOP_PROBE) {
        return {std::format("V-{}", name)};
    }
    if (type == ComponentType::RELAY) {
        return {std::format("R-{}coil", name), std::format("L-{}coil", name), std::format("S-{}", name)};
    }
    if (type == ComponentType::TRANSFORMER) {
        return {std::format("R-{}p", name),
                std::format("L-{}p", name),
                std::format("R-{}s", name),
                std::format("L-{}s", name),
                std::format("K-{}", name)};
    }
    // Every other part is one element named after it
    return {name};
}

} // namespace Core
