/**
 * @file    parameter_conversion.h
 * @brief   Turns the parameters of the parts of imcsim into those the Nodalys devices take.
 * @details The parts keep their own structs, with the ratings the results are checked against and the documentation
 *          of each figure, so the model of imcsim does not depend on the engine; only the compiler meets both.
 */

#ifndef IMCSIM_PARAMETER_CONVERSION_H
#define IMCSIM_PARAMETER_CONVERSION_H

#include "circuit/components/bbd.h"
#include "circuit/components/bbd_clock_driver.h"
#include "circuit/components/bjt.h"
#include "circuit/components/charge_pump.h"
#include "circuit/components/clock.h"
#include "circuit/components/compander.h"
#include "circuit/components/comparator.h"
#include "circuit/components/diac.h"
#include "circuit/components/diode.h"
#include "circuit/components/dual_rail_charge_pump.h"
#include "circuit/components/fuse.h"
#include "circuit/components/igbt.h"
#include "circuit/components/jfet.h"
#include "circuit/components/linear_regulator.h"
#include "circuit/components/mosfet.h"
#include "circuit/components/op_amp.h"
#include "circuit/components/ota.h"
#include "circuit/components/ota_buffer.h"
#include "circuit/components/pentode.h"
#include "circuit/components/rf_block.h"
#include "circuit/components/source.h"
#include "circuit/components/thyristor.h"
#include "circuit/components/touchstone_block.h"
#include "circuit/components/transmission_line.h"
#include "circuit/components/triode.h"
#include "circuit/components/voltage_controlled_switch.h"
#include <nodalys/types.h>

namespace Core {

// Semiconductors
Nodalys::DiodeParameters ToNodalys(const DiodeParameters &parameters);
Nodalys::BjtParameters ToNodalys(const BJTParameters &parameters);
Nodalys::IgbtParameters ToNodalys(const IGBTParameters &parameters);
Nodalys::JfetParameters ToNodalys(const JFETParameters &parameters);
Nodalys::MosfetParameters ToNodalys(const MOSFETParameters &parameters);
Nodalys::VdmosParameters ToNodalysVdmos(const MOSFETParameters &parameters);

// Waveforms
Nodalys::SineParameters ToNodalys(const ACParameters &parameters);
Nodalys::PulseParameters ToNodalys(const PulseParameters &parameters);
Nodalys::ExpParameters ToNodalys(const EXPParameters &parameters);
Nodalys::PwlParameters ToNodalys(const PWLParameters &parameters);
Nodalys::SffmParameters ToNodalys(const SFFMParameters &parameters);
Nodalys::AmParameters ToNodalys(const AMParameters &parameters);
Nodalys::ClockParameters ToNodalys(const ClockParameters &parameters);
Nodalys::NoiseParameters ToNodalys(const NoiseParameters &parameters);
Nodalys::RandomParameters ToNodalys(const RandomParameters &parameters);

// Switches
Nodalys::SwitchParameters ToNodalys(const SwitchParameters &parameters);

// Fuses
Nodalys::FuseParameters ToNodalys(const FuseParameters &parameters);

// Thyristors
Nodalys::ThyristorParameters ToNodalys(const ThyristorParameters &parameters);
Nodalys::DiacParameters ToNodalys(const DiacParameters &parameters);

// Transmission lines
Nodalys::TransmissionLineParameters ToNodalys(double impedance_ohms, const TransmissionLineParameters &parameters);

// Touchstone blocks
Nodalys::SParameterBlockParameters ToNodalys(const TouchstoneData &data);

// RF IC blocks
Nodalys::RfBlockParameters ToNodalys(const RfBlockParameters &parameters);

// Op-amps
Nodalys::BoyleOpAmpParameters ToNodalys(const OpAmpParameters &parameters);

// Bucket-brigade delay lines
Nodalys::BbdParameters ToNodalysBbdParameters(const BbdParameters &parameters);
Nodalys::BbdClockDriverParameters ToNodalysBbdClockDriverParameters(const BbdClockDriverParameters &parameters);

// Audio companders
Nodalys::CompanderParameters ToNodalysCompanderParameters(const CompanderParameters &parameters);

// Operational transconductance amplifiers
Nodalys::OtaParameters ToNodalysOtaParameters(const OtaParameters &parameters);
Nodalys::OtaBufferParameters ToNodalysOtaBufferParameters(const OtaBufferParameters &parameters);

// Analog voltage comparators
Nodalys::ComparatorParameters ToNodalysComparatorParameters(const ComparatorParameters &parameters);

// Power management
Nodalys::LinearRegulatorParameters ToNodalysLinearRegulatorParameters(const LinearRegulatorParameters &parameters);
Nodalys::ChargePumpParameters ToNodalysChargePumpParameters(const ChargePumpParameters &parameters);
Nodalys::DualRailChargePumpParameters
ToNodalysDualRailChargePumpParameters(const DualRailChargePumpParameters &parameters);

// Vacuum tubes
Nodalys::PentodeParameters ToNodalys(const PentodeParameters &parameters);
Nodalys::TriodeParameters ToNodalys(const TriodeParameters &parameters);

} // namespace Core

#endif // IMCSIM_PARAMETER_CONVERSION_H
