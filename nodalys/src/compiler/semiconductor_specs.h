/**
 * @file    semiconductor_specs.h
 * @brief   Semiconductor device specifications collected before MNA compilation.
 */

#ifndef NODALYS_COMPILER_SEMICONDUCTOR_SPECS_H
#define NODALYS_COMPILER_SEMICONDUCTOR_SPECS_H

#include "nodalys/semiconductor_types.h"
#include "nodalys/types.h"
#include <string>

namespace Nodalys {

/// Specification for an NPN or PNP bipolar junction transistor (`Q` element).
struct BjtSpec {
    std::string Name;
    NodeId Collector = 0;
    NodeId Base = 0;
    NodeId Emitter = 0;
    bool IsNpn = true;
    BjtParameters Params;
    double Area = 1.0;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const BjtSpec &) const = default;
};

/// Specification for a semiconductor diode (`D` element).
struct DiodeSpec {
    std::string Name;
    NodeId Anode = 0;
    NodeId Cathode = 0;
    DiodeParameters Params;
    double Area = 1.0;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const DiodeSpec &) const = default;
};

/// Specification for an IGBT, with its capacitances and its optional co-packaged diode.
struct IgbtSpec {
    std::string Name;
    NodeId Collector = 0;
    NodeId Gate = 0;
    NodeId Emitter = 0;
    IgbtParameters Params;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const IgbtSpec &) const = default;
};

/// Specification for an NJF or PJF JFET (`J` element).
struct JfetSpec {
    std::string Name;
    NodeId Drain = 0;
    NodeId Gate = 0;
    NodeId Source = 0;
    bool IsPjf = false;
    JfetParameters Params;
    double Area = 1.0;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const JfetSpec &) const = default;
};

/// Specification for an NMF or PMF MESFET (`Z` element).
struct MesfetSpec {
    std::string Name;
    NodeId Drain = 0;
    NodeId Gate = 0;
    NodeId Source = 0;
    bool IsPmf = false;
    MesfetParameters Params;
    double Area = 1.0;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const MesfetSpec &) const = default;
};

/// Specification for an NMOS or PMOS field-effect transistor (`M` element).
struct MosfetSpec {
    std::string Name;
    NodeId Drain = 0;
    NodeId Gate = 0;
    NodeId Source = 0;
    bool IsNmos = true;
    MosfetParameters Params;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const MosfetSpec &) const = default;
};

/// Specification for a latching thyristor (SCR), TRIAC or DIAC.
struct ThyristorSpec {
    std::string Name;
    NodeId Anode = 0;
    NodeId Cathode = 0;
    NodeId Gate = 0;
    ThyristorParameters Params;
    /// False for a DIAC, whose gate is its MT1 and which reports one current, as a two-terminal part does.
    bool HasGate = true;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const ThyristorSpec &) const = default;
};

/// Specification for an N-channel or P-channel power VDMOS transistor.
struct VdmosSpec {
    std::string Name;
    NodeId Drain = 0;
    NodeId Gate = 0;
    NodeId Source = 0;
    bool IsPChannel = false;
    VdmosParameters Params;

    /** @return True when both specifications have the same compiler inputs. */
    bool operator==(const VdmosSpec &) const = default;
};

} // namespace Nodalys

#endif // NODALYS_COMPILER_SEMICONDUCTOR_SPECS_H
