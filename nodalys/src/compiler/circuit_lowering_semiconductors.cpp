/**
 * @file    circuit_lowering_semiconductors.cpp
 * @brief   Lowers individual semiconductor CircuitElementSpec variants into MNA devices inside CircuitCompiler.
 */

#include "compiler/circuit_compiler.h"

#include "compiler/macromodels/igbt_macromodel.h"
#include "devices/semiconductors/bjt_device.h"
#include "devices/semiconductors/diode_device.h"
#include "devices/semiconductors/jfet_device.h"
#include "devices/semiconductors/mesfet_device.h"
#include "devices/semiconductors/mosfet_device.h"
#include "devices/semiconductors/thyristor_device.h"
#include "devices/semiconductors/vdmos_device.h"
#include <memory>
#include <optional>
#include <string>

namespace Nodalys {

namespace {

DiodeParameters ScaleByArea(DiodeParameters parameters, const double area) {
    parameters.SaturationCurrent *= area;
    parameters.BreakdownCurrent *= area;
    parameters.JunctionCapacitance *= area;
    parameters.SeriesResistance /= area;
    return parameters;
}

BjtParameters ScaleByArea(BjtParameters parameters, const double area) {
    parameters.SaturationCurrent *= area;
    parameters.LeakageSaturationCurrent *= area;
    parameters.ForwardKneeCurrent *= area;
    parameters.EmitterCapacitance *= area;
    parameters.CollectorCapacitance *= area;
    parameters.BaseResistance /= area;
    parameters.CollectorResistance /= area;
    parameters.EmitterResistance /= area;
    return parameters;
}

template <typename Params>
Params ScaleFetByArea(Params parameters, const double area) {
    parameters.Beta *= area;
    parameters.GateSaturationCurrent *= area;
    parameters.GateSourceCapacitance *= area;
    parameters.GateDrainCapacitance *= area;
    parameters.DrainResistance /= area;
    parameters.SourceResistance /= area;
    return parameters;
}

} // namespace

void CircuitCompiler::Lower(const BjtSpec &spec) {
    const BjtParameters params = ScaleByArea(spec.Params, spec.Area);
    const int uc = MapNode(spec.Collector);
    const int ub = MapNode(spec.Base);
    const int ue = MapNode(spec.Emitter);
    const int int_c = (params.CollectorResistance > 0.0) ? AllocateInternalNode() : -1;
    const int int_b = (params.BaseResistance > 0.0) ? AllocateInternalNode() : -1;
    const int int_e = (params.EmitterResistance > 0.0) ? AllocateInternalNode() : -1;
    if (params.TransitTime > 0.0 || params.EmitterCapacitance > 0.0 || params.CollectorCapacitance > 0.0) {
        MarkDynamic(int_c >= 0 ? int_c : uc);
        MarkDynamic(int_b >= 0 ? int_b : ub);
        MarkDynamic(int_e >= 0 ? int_e : ue);
    }
    Device *dev = AddDevice(std::make_unique<BjtDevice>(uc, ub, ue, int_c, int_b, int_e, params, !spec.IsNpn));
    m_Compiled.ElementsByName[spec.Name] = dev;
    RegisterTerminalCurrents(spec.Name, dev, {"C", "B", "E"});
    m_Compiled.NoiseGroups.push_back({spec.Name, {dev}});
}

void CircuitCompiler::Lower(const DiodeSpec &spec) {
    const DiodeParameters params = ScaleByArea(spec.Params, spec.Area);
    const int ua = MapNode(spec.Anode);
    const int uc = MapNode(spec.Cathode);
    const int internal = PrepareDiodeNodes(ua, uc, params);
    Device *dev = AddDevice(std::make_unique<DiodeDevice>(ua, uc, internal, params));
    RegisterElement(spec.Name, dev);
    m_Compiled.NoiseGroups.push_back({spec.Name, {dev}});
}

void CircuitCompiler::Lower(const IgbtSpec &spec) {
    if (const std::optional<std::string> problem = CheckIgbt(spec)) {
        m_Errors.push_back(*problem);
        return;
    }
    CompileIgbt(*this, spec);
}

void CircuitCompiler::Lower(const JfetSpec &spec) {
    const JfetParameters params = ScaleFetByArea(spec.Params, spec.Area);
    const int ud = MapNode(spec.Drain);
    const int ug = MapNode(spec.Gate);
    const int us = MapNode(spec.Source);
    const int int_d = (params.DrainResistance > 0.0) ? AllocateInternalNode() : -1;
    const int int_s = (params.SourceResistance > 0.0) ? AllocateInternalNode() : -1;
    if (params.GateSourceCapacitance > 0.0 || params.GateDrainCapacitance > 0.0) {
        MarkDynamic(int_d >= 0 ? int_d : ud);
        MarkDynamic(ug);
        MarkDynamic(int_s >= 0 ? int_s : us);
    }
    Device *dev = AddDevice(std::make_unique<JfetDevice>(ud, ug, us, int_d, int_s, params, spec.IsPjf));
    m_Compiled.ElementsByName[spec.Name] = dev;
    RegisterTerminalCurrents(spec.Name, dev, {"D", "G", "S"});
    m_Compiled.NoiseGroups.push_back({spec.Name, {dev}});
}

void CircuitCompiler::Lower(const MesfetSpec &spec) {
    const MesfetParameters params = ScaleFetByArea(spec.Params, spec.Area);
    const int ud = MapNode(spec.Drain);
    const int ug = MapNode(spec.Gate);
    const int us = MapNode(spec.Source);
    const int int_d = (params.DrainResistance > 0.0) ? AllocateInternalNode() : -1;
    const int int_s = (params.SourceResistance > 0.0) ? AllocateInternalNode() : -1;
    if (params.GateSourceCapacitance > 0.0 || params.GateDrainCapacitance > 0.0) {
        MarkDynamic(int_d >= 0 ? int_d : ud);
        MarkDynamic(ug);
        MarkDynamic(int_s >= 0 ? int_s : us);
    }
    Device *dev = AddDevice(std::make_unique<MesfetDevice>(ud, ug, us, int_d, int_s, params, spec.IsPmf));
    m_Compiled.ElementsByName[spec.Name] = dev;
    RegisterTerminalCurrents(spec.Name, dev, {"D", "G", "S"});
    m_Compiled.NoiseGroups.push_back({spec.Name, {dev}});
}

void CircuitCompiler::Lower(const MosfetSpec &spec) {
    const int ud = MapNode(spec.Drain);
    const int ug = MapNode(spec.Gate);
    const int us = MapNode(spec.Source);
    const int int_d = (spec.Params.DrainResistance > 0.0) ? AllocateInternalNode() : -1;
    const int int_s = (spec.Params.SourceResistance > 0.0) ? AllocateInternalNode() : -1;
    if (spec.Params.GateSourceOverlap > 0.0 || spec.Params.GateDrainOverlap > 0.0) {
        MarkDynamic(int_d >= 0 ? int_d : ud);
        MarkDynamic(ug);
        MarkDynamic(int_s >= 0 ? int_s : us);
    }
    const MosfetDevice::BodyDiodeNodes body =
        MosfetDevice::FindBodyDiodeNodes(int_d >= 0 ? int_d : ud, us, !spec.IsNmos);
    const int int_body = PrepareDiodeNodes(body.Anode, body.Cathode, spec.Params.BodyDiode);
    Device *dev =
        AddDevice(std::make_unique<MosfetDevice>(ud, ug, us, int_d, int_s, int_body, spec.Params, !spec.IsNmos));
    m_Compiled.ElementsByName[spec.Name] = dev;
    RegisterTerminalCurrents(spec.Name, dev, {"D", "G", "S"});
    m_Compiled.NoiseGroups.push_back({spec.Name, {dev}});
}

void CircuitCompiler::Lower(const ThyristorSpec &spec) {
    Device *dev = AddDevice(
        std::make_unique<ThyristorDevice>(MapNode(spec.Anode), MapNode(spec.Cathode), MapNode(spec.Gate), spec.Params));
    // A DIAC is a two-terminal part, read as one current; a TRIAC names its main terminals MT2 and MT1, and an SCR
    // names them anode and cathode
    if (!spec.HasGate) {
        RegisterElement(spec.Name, dev);
        return;
    }
    m_Compiled.ElementsByName[spec.Name] = dev;
    if (spec.Params.IsBidirectional) {
        RegisterTerminalCurrents(spec.Name, dev, {"MT2", "MT1", "G"});
    } else {
        RegisterTerminalCurrents(spec.Name, dev, {"A", "K", "G"});
    }
}

void CircuitCompiler::Lower(const VdmosSpec &spec) {
    const int ud = MapNode(spec.Drain);
    const int ug = MapNode(spec.Gate);
    const int us = MapNode(spec.Source);
    const int int_d = (spec.Params.DrainResistance > 0.0) ? AllocateInternalNode() : -1;
    const int int_g = (spec.Params.GateResistance > 0.0) ? AllocateInternalNode() : -1;
    const int int_s = (spec.Params.SourceResistance > 0.0) ? AllocateInternalNode() : -1;
    if (spec.Params.GateSourceCapacitance > 0.0 || spec.Params.GateDrainMaxCapacitance > 0.0
        || spec.Params.GateDrainMinCapacitance > 0.0) {
        MarkDynamic(int_d >= 0 ? int_d : ud);
        MarkDynamic(int_g >= 0 ? int_g : ug);
        MarkDynamic(int_s >= 0 ? int_s : us);
    }
    const MosfetDevice::BodyDiodeNodes body =
        MosfetDevice::FindBodyDiodeNodes(int_d >= 0 ? int_d : ud, us, spec.IsPChannel);
    const int int_body = PrepareDiodeNodes(body.Anode, body.Cathode, spec.Params.BodyDiode);
    Device *dev = AddDevice(
        std::make_unique<VdmosDevice>(ud, ug, us, int_d, int_g, int_s, int_body, spec.Params, spec.IsPChannel));
    m_Compiled.ElementsByName[spec.Name] = dev;
    RegisterTerminalCurrents(spec.Name, dev, {"D", "G", "S"});
    m_Compiled.NoiseGroups.push_back({spec.Name, {dev}});
}

} // namespace Nodalys
