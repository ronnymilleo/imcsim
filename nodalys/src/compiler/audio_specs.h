/**
 * @file    audio_specs.h
 * @brief   Element specification structs for native analog audio devices (BBDs, clock drivers, companders, and OTAs).
 */

#ifndef NODALYS_COMPILER_AUDIO_SPECS_H
#define NODALYS_COMPILER_AUDIO_SPECS_H

#include "nodalys/types.h"
#include <string>

namespace Nodalys {

/// Specification for a two-phase BBD clock driver (MN3101 / MN3102) device.
struct BbdClockDriverSpec {
    std::string Name;
    NodeId Osc = 0;
    NodeId Mod = 0;
    NodeId Vdd = 0;
    NodeId Gnd = 0;
    NodeId Cp1 = 0;
    NodeId Cp2 = 0;
    NodeId Vgg = 0;
    BbdClockDriverParameters Params;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const BbdClockDriverSpec &) const = default;
};

/// Specification for a dual-output bucket-brigade delay line (BBD) device.
struct BbdSpec {
    std::string Name;
    NodeId In = 0;
    NodeId Ctrl = 0;
    NodeId Vdd = 0;
    NodeId Gnd = 0;
    NodeId Out1 = 0;
    NodeId Out2 = 0;
    BbdParameters Params;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const BbdSpec &) const = default;
};

/// Specification for a single-section dual compander (NE570 / SA571 / V571) device.
struct CompanderSpec {
    std::string Name;
    NodeId In = 0;
    NodeId Crect = 0;
    NodeId Vdd = 0;
    NodeId Gnd = 0;
    NodeId Out = 0;
    NodeId Vref = 0;
    CompanderParameters Params;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const CompanderSpec &) const = default;
};

/// Specification for an uncommitted LM13700 NPN Darlington output buffer.
struct OtaBufferSpec {
    std::string Name;
    NodeId In = 0;
    NodeId Vdd = 0;
    NodeId Out = 0;
    OtaBufferParameters Params;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const OtaBufferSpec &) const = default;
};

/// Specification for an operational transconductance amplifier (LM13700 / CA3080 / CA3094) device.
struct OtaSpec {
    std::string Name;
    NodeId InPos = 0;
    NodeId InNeg = 0;
    NodeId Iabc = 0;
    NodeId Vdd = 0;
    NodeId Vee = 0;
    NodeId Out = 0;
    OtaParameters Params;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const OtaSpec &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_COMPILER_AUDIO_SPECS_H
