/**
 * @file    compiler_semiconductors.cpp
 * @brief   Translates semiconductor and vacuum tube entries into `Nodalys::CircuitBuilder`.
 */

#include "backends/nodalys/compiler_parts.h"

#include "backends/nodalys/model_parser.h"
#include "backends/nodalys/parameter_conversion.h"
#include "circuit/components/bbd.h"
#include "circuit/components/bbd_clock_driver.h"
#include "circuit/components/bjt.h"
#include "circuit/components/charge_pump.h"
#include "circuit/components/compander.h"
#include "circuit/components/comparator.h"
#include "circuit/components/diode.h"
#include "circuit/components/dual_rail_charge_pump.h"
#include "circuit/components/igbt.h"
#include "circuit/components/jfet.h"
#include "circuit/components/linear_regulator.h"
#include "circuit/components/mosfet.h"
#include "circuit/components/ota.h"
#include "circuit/components/ota_buffer.h"
#include "circuit/components/pentode.h"
#include "circuit/components/triode.h"
#include <expected>
#include <string>
#include <vector>

namespace Core {

namespace {

/**
 * @brief   Resolves a modeled semiconductor's parameters, applies Ideal fidelity when selected, and lowers it.
 */
template <typename Part, typename IdealFn, typename AddFn>
std::expected<void, std::string>
AddModeledPart(const Circuit &top_circuit, const EntryContext &entry, IdealFn make_ideal, AddFn add_device) {
    const auto resolved = ResolveParameters(top_circuit, static_cast<const Part &>(entry.Part));
    if (!resolved) {
        return std::unexpected(resolved.error());
    }
    add_device(entry.Part.GetFidelity() == ComponentFidelity::IDEAL ? make_ideal(*resolved) : *resolved);
    return {};
}

/**
 * @brief   Adds a diode, LED or Zener with the parameters of its model, a library one included.
 */
std::expected<void, std::string>
AddDiodePart(Nodalys::CircuitBuilder &builder, const Circuit &top_circuit, const EntryContext &entry) {
    return AddModeledPart<Diode>(
        top_circuit,
        entry,
        [&entry](const DiodeParameters &p) { return MakeIdealDiodeParameters(entry.Type, p); },
        [&builder, &entry](const DiodeParameters &p) {
            builder.AddDiode(entry.Name, entry.Nodes[0], entry.Nodes[1], ToNodalys(p));
        });
}

/**
 * @brief   Adds an N- or P-channel MOSFET with the parameters of its model, a library one included.
 */
std::expected<void, std::string>
AddMOSFETPart(Nodalys::CircuitBuilder &builder, const Circuit &top_circuit, const EntryContext &entry) {
    const bool is_pmos = entry.Type == ComponentType::PMOS;
    return AddModeledPart<MOSFET>(top_circuit, entry, &MakeIdealMOSFETParameters, [&](const MOSFETParameters &p) {
        if (p.IsVdmos) {
            builder.AddVdmos(entry.Name, entry.Nodes[0], entry.Nodes[1], entry.Nodes[2], is_pmos, ToNodalysVdmos(p));
        } else {
            builder.AddMosfet(entry.Name, entry.Nodes[0], entry.Nodes[1], entry.Nodes[2], !is_pmos, ToNodalys(p));
        }
    });
}

std::expected<void, std::string> AddVacuumTubePart(Nodalys::CircuitBuilder &builder, const EntryContext &entry) {
    const std::vector<int> &nodes = entry.Nodes;
    if (entry.Type == ComponentType::TRIODE) {
        builder.AddTriode(entry.Name,
                          nodes[0],
                          nodes[1],
                          nodes[2],
                          ToNodalys(static_cast<const Triode &>(entry.Part).GetParameters()));
        return {};
    }
    builder.AddPentode(entry.Name,
                       nodes[0],
                       nodes[1],
                       nodes[2],
                       nodes[3],
                       ToNodalys(static_cast<const Pentode &>(entry.Part).GetParameters()));
    return {};
}

std::expected<void, std::string> AddBbdPart(Nodalys::CircuitBuilder &builder, const EntryContext &entry) {
    const std::vector<int> &nodes = entry.Nodes;
    builder.AddBbd(entry.Name,
                   nodes[0],
                   nodes[1],
                   nodes[2],
                   nodes[3],
                   nodes[4],
                   nodes[5],
                   ToNodalysBbdParameters(static_cast<const Bbd &>(entry.Part).GetParameters()));
    return {};
}

std::expected<void, std::string> AddBbdClockDriverPart(Nodalys::CircuitBuilder &builder, const EntryContext &entry) {
    const std::vector<int> &nodes = entry.Nodes;
    builder.AddBbdClockDriver(
        entry.Name,
        nodes[0],
        nodes[1],
        nodes[2],
        nodes[3],
        nodes[4],
        nodes[5],
        nodes[6],
        ToNodalysBbdClockDriverParameters(static_cast<const BbdClockDriver &>(entry.Part).GetParameters()));
    return {};
}

std::expected<void, std::string>
AddBjtPart(Nodalys::CircuitBuilder &builder, const Circuit &top_circuit, const EntryContext &entry) {
    return AddModeledPart<BJT>(top_circuit, entry, &MakeIdealBJTParameters, [&](const BJTParameters &p) {
        builder.AddBjt(entry.Name,
                       entry.Nodes[0],
                       entry.Nodes[1],
                       entry.Nodes[2],
                       entry.Type != ComponentType::PNP,
                       ToNodalys(p));
    });
}

std::expected<void, std::string>
AddJfetPart(Nodalys::CircuitBuilder &builder, const Circuit &top_circuit, const EntryContext &entry) {
    return AddModeledPart<JFET>(top_circuit, entry, &MakeIdealJFETParameters, [&](const JFETParameters &p) {
        builder.AddJfet(entry.Name,
                        entry.Nodes[0],
                        entry.Nodes[1],
                        entry.Nodes[2],
                        entry.Type == ComponentType::PJF,
                        ToNodalys(p));
    });
}

std::expected<void, std::string> AddIgbtPart(Nodalys::CircuitBuilder &builder, const EntryContext &entry) {
    builder.AddIgbt(entry.Name,
                    entry.Nodes[0],
                    entry.Nodes[1],
                    entry.Nodes[2],
                    ToNodalys(static_cast<const IGBT &>(entry.Part).GetParameters()));
    return {};
}

std::expected<void, std::string> AddCompanderPart(Nodalys::CircuitBuilder &builder, const EntryContext &entry) {
    const std::vector<int> &nodes = entry.Nodes;
    builder.AddCompander(
        entry.Name,
        nodes[0],
        nodes[1],
        nodes[2],
        nodes[3],
        nodes[4],
        nodes[5],
        ToNodalysCompanderParameters(static_cast<const Compander &>(entry.Part).GetEffectiveParameters()));
    return {};
}

std::expected<void, std::string> AddOtaPart(Nodalys::CircuitBuilder &builder, const EntryContext &entry) {
    const std::vector<int> &nodes = entry.Nodes;
    builder.AddOta(entry.Name,
                   nodes[0],
                   nodes[1],
                   nodes[2],
                   nodes[3],
                   nodes[4],
                   nodes[5],
                   ToNodalysOtaParameters(static_cast<const Ota &>(entry.Part).GetEffectiveParameters()));
    return {};
}

std::expected<void, std::string> AddOtaBufferPart(Nodalys::CircuitBuilder &builder, const EntryContext &entry) {
    const std::vector<int> &nodes = entry.Nodes;
    builder.AddOtaBuffer(entry.Name,
                         nodes[0],
                         nodes[1],
                         nodes[2],
                         ToNodalysOtaBufferParameters(static_cast<const OtaBuffer &>(entry.Part).GetParameters()));
    return {};
}

std::expected<void, std::string> AddComparatorPart(Nodalys::CircuitBuilder &builder, const EntryContext &entry) {
    const std::vector<int> &nodes = entry.Nodes;
    builder.AddComparator(
        entry.Name,
        nodes[0],
        nodes[1],
        nodes[2],
        nodes[3],
        nodes[4],
        ToNodalysComparatorParameters(static_cast<const Comparator &>(entry.Part).GetEffectiveParameters()));
    return {};
}

std::expected<void, std::string> AddAudioPart(Nodalys::CircuitBuilder &builder, const EntryContext &entry) {
    switch (entry.Type) {
    case ComponentType::BBD:
        return AddBbdPart(builder, entry);
    case ComponentType::BBD_CLOCK_DRIVER:
        return AddBbdClockDriverPart(builder, entry);
    case ComponentType::COMPANDER:
        return AddCompanderPart(builder, entry);
    case ComponentType::OTA:
        return AddOtaPart(builder, entry);
    case ComponentType::OTA_BUFFER:
        return AddOtaBufferPart(builder, entry);
    default:
        return std::unexpected(NoDeviceMessage(entry));
    }
}

std::expected<void, std::string> AddLinearRegulatorPart(Nodalys::CircuitBuilder &builder, const EntryContext &entry) {
    const std::vector<int> &nodes = entry.Nodes;
    builder.AddLinearRegulator(
        entry.Name,
        nodes[0],
        nodes[1],
        nodes[2],
        ToNodalysLinearRegulatorParameters(static_cast<const LinearRegulator &>(entry.Part).GetParameters()));
    return {};
}

std::expected<void, std::string> AddChargePumpPart(Nodalys::CircuitBuilder &builder, const EntryContext &entry) {
    const std::vector<int> &nodes = entry.Nodes;
    builder.AddChargePump(
        entry.Name,
        nodes[0],
        nodes[1],
        nodes[2],
        nodes[3],
        nodes[4],
        ToNodalysChargePumpParameters(static_cast<const ChargePump &>(entry.Part).GetEffectiveParameters()));
    return {};
}

std::expected<void, std::string> AddDualRailChargePumpPart(Nodalys::CircuitBuilder &builder,
                                                           const EntryContext &entry) {
    const std::vector<int> &nodes = entry.Nodes;
    builder.AddDualRailChargePump(entry.Name,
                                  nodes[0],
                                  nodes[1],
                                  nodes[2],
                                  nodes[3],
                                  nodes[4],
                                  nodes[5],
                                  ToNodalysDualRailChargePumpParameters(
                                      static_cast<const DualRailChargePump &>(entry.Part).GetEffectiveParameters()));
    return {};
}
} // namespace

/**
 * @brief   Adds a semiconductor or vacuum tube device with resolved model parameters.
 * @param[in,out] builder      Nodalys circuit builder receiving the device.
 * @param[in]     top_circuit  Top-level circuit holding imported `.model` definitions.
 * @param[in]     entry        Resolved component entry and terminal nodes.
 * @return  Empty on success, or an error message when a referenced library model is missing or unsupported.
 */
std::expected<void, std::string>
AddSemiconductor(Nodalys::CircuitBuilder &builder, const Circuit &top_circuit, const EntryContext &entry) {
    switch (entry.Type) {
    case ComponentType::DIODE:
    case ComponentType::ZENER_DIODE:
    case ComponentType::LED:
        return AddDiodePart(builder, top_circuit, entry);
    case ComponentType::NPN:
    case ComponentType::PNP:
        return AddBjtPart(builder, top_circuit, entry);
    case ComponentType::NMOS:
    case ComponentType::PMOS:
        return AddMOSFETPart(builder, top_circuit, entry);
    case ComponentType::NJF:
    case ComponentType::PJF:
        return AddJfetPart(builder, top_circuit, entry);
    case ComponentType::IGBT:
        return AddIgbtPart(builder, entry);
    case ComponentType::TRIODE:
    case ComponentType::PENTODE:
        return AddVacuumTubePart(builder, entry);
    case ComponentType::BBD:
    case ComponentType::BBD_CLOCK_DRIVER:
    case ComponentType::COMPANDER:
    case ComponentType::OTA:
    case ComponentType::OTA_BUFFER:
        return AddAudioPart(builder, entry);
    case ComponentType::COMPARATOR:
        return AddComparatorPart(builder, entry);
    case ComponentType::LINEAR_REGULATOR:
        return AddLinearRegulatorPart(builder, entry);
    case ComponentType::CHARGE_PUMP:
        return AddChargePumpPart(builder, entry);
    case ComponentType::DUAL_RAIL_CHARGE_PUMP:
        return AddDualRailChargePumpPart(builder, entry);
    default:
        return std::unexpected(NoDeviceMessage(entry));
    }
}

} // namespace Core
