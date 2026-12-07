/**
 * @file    spice_library_tests.cpp
 * @brief   Tests for reading the subcircuits of SPICE library files and simulating them as text.
 */

#include "circuit/spice_library.h"

#include "backends/nodalys/model_parser.h"
#include "circuit/circuit.h"
#include "circuit/components/diode.h"
#include "circuit/components/ground.h"
#include "circuit/components/mosfet.h"
#include "circuit/components/resistor.h"
#include "circuit/components/subcircuit.h"
#include "circuit/components/vcc.h"
#include "circuit/subcircuit.h"
#include "nodalys_in_use.h"
#include "simulation/circuit_checks.h"
#include "simulation/simulator.h"
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

/// A library as vendors write them: upper and lower case, continuations, comments, definitions outside the subcircuits
/// that use them, a subcircuit one uses, a model no one uses, an include and an encrypted model.
constexpr std::string_view LIBRARY = R"(* Test library
.param RLOAD=10k
.SUBCKT DIVIDER IN OUT
+ PARAMS: RTOP=1k RBOT={RLOAD}
R1 IN OUT {RTOP} ; the upper resistor
R2 OUT 0 {RBOT}
.ENDS DIVIDER
.subckt CLAMP A K
* The element and its model share a name, as some libraries do
D1 A K D1
X1 K 0 LOAD
.ends
.subckt LOAD P N
R1 P N 2k
.ends LOAD
.model D1 D(IS=1e-14 N=1)
.model UNUSED NPN
.include other.lib
.subckt SECRET A B
$CDNENCSTART
not readable
$CDNENCEND
.ends
)";

const Core::LibrarySubcircuit &Find(const Core::SpiceLibrary &library, const std::string &name) {
    for (const Core::LibrarySubcircuit &subcircuit : library.Subcircuits) {
        if (subcircuit.Name == name) {
            return subcircuit;
        }
    }
    FAIL("No subcircuit " << name);
    return library.Subcircuits.front();
}

/**
 * @brief   A definition of the text of a library subcircuit, with one pin per port.
 */
std::shared_ptr<Core::SubcircuitDefinition> MakeDefinition(const Core::LibrarySubcircuit &subcircuit) {
    auto definition = std::make_shared<Core::SubcircuitDefinition>();
    definition->Name = subcircuit.Name;
    for (const std::string &port : subcircuit.Ports) {
        definition->Pins.push_back({port, 0});
    }
    definition->Parameters = subcircuit.Parameters;
    definition->Spice = Core::SubcircuitText{.Ports = subcircuit.Ports, .Text = subcircuit.Text};
    return definition;
}

} // namespace

TEST_CASE("A library gives each subcircuit with its ports, numeric parameters and what it uses", "[spice_library]") {
    const Core::SpiceLibrary library = Core::ReadSpiceLibrary(LIBRARY);
    REQUIRE(library.Subcircuits.size() == 3);

    const Core::LibrarySubcircuit &divider = Find(library, "DIVIDER");
    CHECK(divider.Ports == std::vector<std::string>{"IN", "OUT"});
    REQUIRE(divider.Parameters.size() == 1);
    CHECK(divider.Parameters[0].Name == "RTOP");
    CHECK(divider.Parameters[0].DefaultValue == Catch::Approx(1e3));
    // A default that is an expression stays in the text, after the file parameter it reads
    CHECK(divider.Text.contains(".param RBOT={RLOAD}"));
    CHECK(divider.Text.find(".param RLOAD=10k") < divider.Text.find(".param RBOT={RLOAD}"));
    CHECK(divider.Text.contains("R1 IN OUT {RTOP}"));
    CHECK_FALSE(divider.Text.contains(".ENDS"));

    // Only a comment right above a .subckt line describes it
    CHECK(divider.Description.empty());

    const Core::LibrarySubcircuit &clamp = Find(library, "CLAMP");
    CHECK(clamp.Text.contains(".model D1 D(IS=1e-14 N=1)"));
    CHECK(clamp.Text.contains(".subckt LOAD P N"));
    CHECK_FALSE(clamp.Text.contains("UNUSED"));
    CHECK_FALSE(clamp.Text.contains("RLOAD"));
}

TEST_CASE("A library reports what it cannot follow and leaves encrypted models out", "[spice_library]") {
    const Core::SpiceLibrary library = Core::ReadSpiceLibrary(LIBRARY);
    REQUIRE(library.Warnings.size() == 2);
    CHECK(library.Warnings[0].contains(".include"));
    CHECK(library.Warnings[1].contains("SECRET is encrypted"));

    const Core::SpiceLibrary empty = Core::ReadSpiceLibrary("* only a comment\nR1 1 0 1k\n");
    CHECK(empty.Subcircuits.empty());
    REQUIRE(empty.Warnings.size() == 1);
    CHECK(empty.Warnings[0].contains("no .subckt"));

    const Core::SpiceLibrary unclosed = Core::ReadSpiceLibrary(".subckt OPEN A B\nR1 A B 1k\n");
    CHECK(unclosed.Subcircuits.empty());
    CHECK(unclosed.Warnings[0].contains("ends inside a subcircuit"));

    const Core::SpiceLibrary inner = Core::ReadSpiceLibrary(".subckt WITH A\n.lib parts.lib TYP\nR1 A 0 1k\n.ends\n");
    REQUIRE(inner.Subcircuits.size() == 1);
    REQUIRE(inner.Subcircuits[0].Warnings.size() == 1);
    CHECK(inner.Subcircuits[0].Warnings[0].contains(".lib is not followed"));
}

TEST_CASE("SPICE numbers read their scale without regard to case and ignore the unit", "[spice_library]") {
    CHECK(Core::ParseSpiceNumber("4.7k") == Catch::Approx(4.7e3));
    CHECK(Core::ParseSpiceNumber("10Meg") == Catch::Approx(10e6));
    // SPICE reads M as milli, unlike the fields of the editor
    CHECK(Core::ParseSpiceNumber("2M") == Catch::Approx(2e-3));
    CHECK(Core::ParseSpiceNumber("100nF") == Catch::Approx(100e-9));
    CHECK(Core::ParseSpiceNumber("1e-3") == Catch::Approx(1e-3));
    CHECK(Core::ParseSpiceNumber("5") == Catch::Approx(5.0));
    CHECK_FALSE(Core::ParseSpiceNumber("{2*R}"));
    CHECK_FALSE(Core::ParseSpiceNumber("k"));
    CHECK_FALSE(Core::ParseSpiceNumber("1k-2"));
}

TEST_CASE("A subcircuit kept as text simulates with its parameters, models and the subcircuits it uses",
          "[spice_library]") {
    const Core::SpiceLibrary library = Core::ReadSpiceLibrary(LIBRARY);
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    const Core::Ground ground;

    Core::SubcircuitInstance divider("DIVIDER", {"IN", "OUT"});
    divider.SetName("X1");
    Core::Circuit divided;
    divided.Add(supply, {1});
    divided.Add(divider, {1, 2});
    divided.Add(ground, {0});
    divided.AddSubcircuit(MakeDefinition(Find(library, "DIVIDER")));
    const std::string netlist = divided.ToSpiceNetlist();
    INFO(netlist);
    CHECK(netlist.contains(".subckt DIVIDER IN OUT params: RTOP=1k\n"));
    const Core::OperatingPointRun by_default = Core::RunOperatingPoint(divided);
    REQUIRE(by_default.Result);
    // 1k over the 10k the file parameter gives
    CHECK(by_default.Result->NodeVoltages[2] == Catch::Approx(5.0 * 10.0 / 11.0).margin(1e-6));
    divider.SetParameter("RTOP", 10e3);
    const Core::OperatingPointRun overridden = Core::RunOperatingPoint(divided);
    REQUIRE(overridden.Result);
    CHECK(overridden.Result->NodeVoltages[2] == Catch::Approx(2.5).margin(1e-6));

    Core::SubcircuitInstance clamp("CLAMP", {"A", "K"});
    clamp.SetName("X2");
    Core::Circuit clamped;
    clamped.Add(supply, {1});
    clamped.Add(clamp, {1, 2});
    clamped.Add(ground, {0});
    clamped.AddSubcircuit(MakeDefinition(Find(library, "CLAMP")));
    const std::string clamp_netlist = clamped.ToSpiceNetlist();
    INFO(clamp_netlist);
    // The model is scoped to the block, and the element keeps its own name, D1, so it stays a diode
    CHECK(clamp_netlist.contains("D1 A K imcsim_CLAMP_D1\n"));
    CHECK(clamp_netlist.contains(".model imcsim_CLAMP_D1 D(IS=1e-14 N=1)"));
    const Core::OperatingPointRun run = Core::RunOperatingPoint(clamped);
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    // A silicon diode drops a little under a volt into the 2k load
    CHECK(run.Result->NodeVoltages[2] > 4.0);
    CHECK(run.Result->NodeVoltages[2] < 4.6);
}

TEST_CASE("A device model is read with its name, kind and text, and written under a name of its own",
          "[spice_library]") {
    const std::optional<Core::LibraryModel> diode =
        Core::ReadLibraryModel(".MODEL 1N4148 D(IS=2.52n RS=0.568\n+ N=1.752)");
    REQUIRE(diode);
    CHECK(diode->Name == "1N4148");
    CHECK(diode->Kind == Core::ComponentType::DIODE);
    CHECK(diode->Text == ".MODEL 1N4148 D(IS=2.52n RS=0.568\n+ N=1.752)\n");
    CHECK(Core::FormatLibraryModel(*diode).starts_with(".MODEL LIB_1N4148 D(IS=2.52n"));
    CHECK(Core::RenameLibraryModel(*diode, "1N4148_2").starts_with(".MODEL 1N4148_2 D("));

    const std::optional<Core::LibraryModel> npn = Core::ReadLibraryModel(".model 2N3904 NPN (IS=6.734f BF=416.4)");
    REQUIRE(npn);
    CHECK(npn->Kind == Core::ComponentType::NPN);
    CHECK(Core::ReadLibraryModel(".model IRF540 NMOS(LEVEL=3 VTO=3.5)")->Kind == Core::ComponentType::NMOS);
    const std::optional<Core::LibraryModel> vdmos_n = Core::ReadLibraryModel(".model IRFP VDMOS(VTO=4 RG=2)");
    REQUIRE(vdmos_n);
    CHECK(vdmos_n->Kind == Core::ComponentType::NMOS);
    CHECK(Core::IsVdmosLibraryModel(*vdmos_n));
    const std::optional<Core::LibraryModel> vdmos_p =
        Core::ReadLibraryModel(".model IRF9540 VDMOS(pchan VTO=-4 RG=3 KP=2)");
    REQUIRE(vdmos_p);
    CHECK(vdmos_p->Kind == Core::ComponentType::PMOS);
    CHECK(Core::IsVdmosLibraryModel(*vdmos_p));
    CHECK_FALSE(Core::IsVdmosLibraryModel(*npn));
    // No part of imcsim takes switches
    CHECK_FALSE(Core::ReadLibraryModel(".model SW1 SW(VT=1)"));
    CHECK_FALSE(Core::ReadLibraryModel("R1 1 2 1k"));

    CHECK(Core::CanUseLibraryModel(Core::ComponentType::LED, Core::ComponentType::DIODE));
    CHECK(Core::CanUseLibraryModel(Core::ComponentType::ZENER_DIODE, Core::ComponentType::DIODE));
    CHECK(Core::CanUseLibraryModel(Core::ComponentType::NPN, Core::ComponentType::NPN));
    CHECK_FALSE(Core::CanUseLibraryModel(Core::ComponentType::PNP, Core::ComponentType::NPN));
    CHECK_FALSE(Core::CanUseLibraryModel(Core::ComponentType::NPN, Core::ComponentType::DIODE));
}

TEST_CASE("A library offers the diode and transistor models outside its subcircuits", "[spice_library]") {
    const Core::SpiceLibrary library = Core::ReadSpiceLibrary(R"(.model 1N4148 D(IS=2.52n)
.model Q2N3904 NPN(IS=6.734f BF=416.4)
.model RELAY SW(VT=1)
.subckt WITH A B
.model INSIDE D(IS=1n)
D1 A B INSIDE
.ends
)");
    REQUIRE(library.Models.size() == 2);
    CHECK(library.Models[0].Name == "1N4148");
    CHECK(library.Models[1].Name == "Q2N3904");
    CHECK(library.Warnings.empty());

    const Core::SpiceLibrary models_only = Core::ReadSpiceLibrary(".model 1N4148 D(IS=2.52n)\n");
    CHECK(models_only.Subcircuits.empty());
    CHECK(models_only.Models.size() == 1);
    CHECK(models_only.Warnings.empty());
}

TEST_CASE("A diode that uses a library model is written with it and simulates", "[spice_library]") {
    Core::Diode diode(Core::ComponentType::DIODE);
    diode.SetName("D1");
    diode.SetLibraryModel("1N4148");
    CHECK(diode.HasLibraryModel());
    CHECK_FALSE(diode.IsCustom());
    CHECK(diode.GetModel() == nullptr);
    CHECK(std::string_view(diode.GetModelName()) == "1N4148");
    CHECK(diode.GetSpiceModelName() == "LIB_1N4148");
    Core::Resistor resistor;
    resistor.SetName("R1");
    resistor.SetValue(1e3);
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    const Core::Ground ground;
    Core::Circuit circuit;
    circuit.Add(supply, {1});
    circuit.Add(resistor, {1, 2});
    circuit.Add(diode, {2, 0});
    circuit.Add(ground, {0});

    // Without the model in the circuit, the run says which part misses it
    const std::optional<std::string> missing = Core::CheckCircuit(circuit);
    REQUIRE(missing);
    CHECK(missing->contains("D1 uses the model 1N4148"));
    circuit.AddLibraryModel(*Core::ReadLibraryModel(".model 2N3904 NPN(IS=6.734f BF=416.4)"));
    diode.SetLibraryModel("2N3904");
    const std::optional<std::string> wrong_kind = Core::CheckCircuit(circuit);
    REQUIRE(wrong_kind);
    CHECK(wrong_kind->contains("NPN model"));

    circuit.AddLibraryModel(*Core::ReadLibraryModel(".model 1N4148 D(IS=2.52n RS=0.568 N=1.752)"));
    diode.SetLibraryModel("1N4148");
    const std::string netlist = circuit.ToSpiceNetlist();
    INFO(netlist);
    CHECK(netlist.contains("D1 2 0 LIB_1N4148\n"));
    CHECK(netlist.contains(".model LIB_1N4148 D(IS=2.52n RS=0.568 N=1.752)\n"));
    CHECK_FALSE(netlist.contains("DCUSTOM"));
    const Core::OperatingPointRun run = Core::RunOperatingPoint(circuit);
    if (!run.Result) {
        FAIL(run.Result.error());
    }
    // A small-signal silicon diode at a few milliamps
    CHECK(run.Result->NodeVoltages[2] > 0.55);
    CHECK(run.Result->NodeVoltages[2] < 0.85);

    // A ready model or custom parameters take the place of the library model again
    diode.SetCustom();
    CHECK_FALSE(diode.HasLibraryModel());
    CHECK(diode.IsCustom());
}

TEST_CASE("A level-1 MOSFET library model gives Nodalys its body diode, by its VDMOS or its level-1 names",
          "[spice_library]") {
    Core::MOSFET mosfet(Core::ComponentType::NMOS);
    mosfet.SetName("M1");
    mosfet.SetLibraryModel("M2N7000");
    Core::Circuit circuit;
    circuit.Add(mosfet, {1, 2, 0});
    // A 2N7000 card as vendors publish it, with the level-1 names of the drain junction beside N and TT
    circuit.AddLibraryModel(*Core::ReadLibraryModel(".model M2N7000 NMOS(LEVEL=1 VTO=1.904 KP=0.1513 IS=125.7f N=1.1 "
                                                    "RB=0.3 CBD=35.9p PB=0.7 MJ=0.45 TT=495n)"));
    const auto level_one = Core::ResolveParameters(circuit, mosfet);
    REQUIRE(level_one.has_value());
    CHECK(level_one->BodySaturationCurrent == Catch::Approx(125.7e-15));
    CHECK(level_one->BodyEmissionCoefficient == Catch::Approx(1.1));
    CHECK(level_one->BodySeriesResistance == Catch::Approx(0.3));
    CHECK(level_one->BodyJunctionCapacitance == Catch::Approx(35.9e-12));
    CHECK(level_one->BodyJunctionPotential == Catch::Approx(0.7));
    CHECK(level_one->BodyGradingCoefficient == Catch::Approx(0.45));
    CHECK(level_one->BodyTransitTime == Catch::Approx(495e-9));

    // On a card with both, the VDMOS names win
    mosfet.SetLibraryModel("MBOTH");
    circuit.AddLibraryModel(
        *Core::ReadLibraryModel(".model MBOTH NMOS(LEVEL=1 CBD=35.9p CJO=50p PB=0.7 VJ=0.6 MJ=0.45 M=0.3)"));
    const auto both = Core::ResolveParameters(circuit, mosfet);
    REQUIRE(both.has_value());
    CHECK(both->BodyJunctionCapacitance == Catch::Approx(50e-12));
    CHECK(both->BodyJunctionPotential == Catch::Approx(0.6));
    CHECK(both->BodyGradingCoefficient == Catch::Approx(0.3));
}

TEST_CASE("A MOSFET with a library model takes its channel size from the model", "[spice_library]") {
    Core::MOSFET mosfet(Core::ComponentType::NMOS);
    mosfet.SetName("M1");
    mosfet.SetLibraryModel("IRF540");
    Core::Circuit circuit;
    circuit.Add(mosfet, {1, 2, 0});
    circuit.AddLibraryModel(*Core::ReadLibraryModel(".model IRF540 NMOS(LEVEL=3 VTO=3.5 KP=20u)"));
    const std::string netlist = circuit.ToSpiceNetlist();
    INFO(netlist);
    CHECK(netlist.contains("M1 1 2 0 0 LIB_IRF540\n"));
    CHECK(netlist.contains(".model LIB_IRF540 NMOS(LEVEL=3 VTO=3.5 KP=20u)\n"));
    // A resistor cannot use one
    Core::Resistor resistor;
    resistor.SetLibraryModel("IRF540");
    CHECK_FALSE(resistor.HasLibraryModel());
}

TEST_CASE("The subcircuits of a library give the same operating point on Nodalys as on ngspice", "[spice_library]") {
    const Core::SpiceLibrary library = Core::ReadSpiceLibrary(LIBRARY);
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(5.0);
    const Core::Ground ground;

    // The divider reads a file parameter through an expression, and the clamp a model that shares its name with its
    // element and a subcircuit it places
    Core::SubcircuitInstance divider("DIVIDER", {"IN", "OUT"});
    divider.SetName("X1");
    Core::Circuit divided;
    divided.Add(supply, {1});
    divided.Add(divider, {1, 2});
    divided.Add(ground, {0});
    divided.AddSubcircuit(MakeDefinition(Find(library, "DIVIDER")));
    Core::SubcircuitInstance clamp("CLAMP", {"A", "K"});
    clamp.SetName("X2");
    Core::Circuit clamped;
    clamped.Add(supply, {1});
    clamped.Add(clamp, {1, 2});
    clamped.Add(ground, {0});
    clamped.AddSubcircuit(MakeDefinition(Find(library, "CLAMP")));

    for (const Core::Circuit *circuit : {&divided, &clamped}) {
        const Core::OperatingPointRun on_ngspice = Core::RunOperatingPoint(*circuit);
        REQUIRE(on_ngspice.Result);
        const TestSupport::NodalysInUse nodalys;
        const Core::OperatingPointRun on_nodalys = Core::RunOperatingPoint(*circuit);
        INFO((on_nodalys.Result ? std::string{} : on_nodalys.Result.error()));
        REQUIRE(on_nodalys.Result);
        // Both stop their Newton iteration at a relative change of 1e-3
        CHECK(on_nodalys.Result->NodeVoltages[2] == Catch::Approx(on_ngspice.Result->NodeVoltages[2]).epsilon(2e-3));
    }
    const Core::OperatingPointRun by_default = [&] {
        const TestSupport::NodalysInUse nodalys;
        return Core::RunOperatingPoint(divided);
    }();
    REQUIRE(by_default.Result);
    // 1k over the 10k the file parameter gives
    CHECK(by_default.Result->NodeVoltages[2] == Catch::Approx(5.0 * 10.0 / 11.0).margin(1e-6));
}

TEST_CASE("A vendor subcircuit with numbered ports and nodes runs on Nodalys", "[spice_library]") {
    // The ports and the internal node are numbers, as op-amp libraries write them
    const Core::SpiceLibrary library =
        Core::ReadSpiceLibrary(".SUBCKT OPA-1 1 2 3 4 5\nE1 6 0 1 2 100k\nR1 6 5 10\n.ENDS\n");
    REQUIRE(library.Subcircuits.size() == 1);
    Core::SubcircuitInstance amplifier("OPA-1", {"1", "2", "3", "4", "5"});
    amplifier.SetName("X1");
    Core::VCC input;
    input.SetName("V1");
    input.SetValue(0.001);
    Core::Resistor feedback;
    feedback.SetName("R1");
    feedback.SetValue(1e3);
    Core::Resistor load;
    load.SetName("R2");
    load.SetValue(1e3);
    const Core::Ground ground;
    // A follower: the output on node 2 returns to the inverting input
    Core::Circuit circuit;
    circuit.Add(input, {1});
    circuit.Add(amplifier, {1, 2, 3, 4, 2});
    circuit.Add(load, {2, 0});
    circuit.Add(ground, {0});
    circuit.AddSubcircuit(MakeDefinition(library.Subcircuits.front()));
    const TestSupport::NodalysInUse nodalys;
    const Core::OperatingPointRun run = Core::RunOperatingPoint(circuit);
    INFO((run.Result ? std::string{} : run.Result.error()));
    REQUIRE(run.Result);
    // The gain of 100k loses a little in the 10 ohm in front of the 1k load, and the follower sits at A / (1 + A) of
    // the input
    const double gain = 1e5 * 1e3 / (1e3 + 10.0);
    CHECK(run.Result->NodeVoltages[2] == Catch::Approx(0.001 * gain / (1.0 + gain)).epsilon(1e-6));
}

TEST_CASE("A VDMOS library model binds to NMOS or PMOS and simulates natively on Nodalys", "[spice_library]") {
    const std::optional<Core::LibraryModel> nmos_vdmos =
        Core::ReadLibraryModel(".model IRL_V VDMOS(VTO=1.5 KP=8 RD=0.05 RS=0.02 RG=2 CGS=300p CGDMIN=20p CGDMAX=150p)");
    const std::optional<Core::LibraryModel> pmos_vdmos =
        Core::ReadLibraryModel(".model AO_P VDMOS(PCHAN VTO=-1.2 KP=6 RD=0.04 RS=0.02 RG=3 CGS=250p)");
    REQUIRE(nmos_vdmos);
    REQUIRE(pmos_vdmos);

    Core::MOSFET nfet(Core::ComponentType::NMOS);
    nfet.SetName("M1");
    nfet.SetLibraryModel("IRL_V");
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(12.0);
    Core::VCC gate_drive;
    gate_drive.SetName("V2");
    gate_drive.SetValue(5.0);
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(12.0);
    const Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(supply, {1});
    circuit.Add(gate_drive, {2});
    circuit.Add(load, {1, 3});
    circuit.Add(nfet, {3, 2, 0});
    circuit.Add(ground, {0});
    circuit.AddLibraryModel(*nmos_vdmos);
    circuit.AddLibraryModel(*pmos_vdmos);

    const std::string netlist = circuit.ToSpiceNetlist();
    CHECK(netlist.contains("M1 3 2 0 LIB_IRL_V\n"));
    CHECK(netlist.contains(".model LIB_IRL_V VDMOS("));

    const auto resolved_n = Core::ResolveParameters(circuit, nfet);
    REQUIRE(resolved_n);
    CHECK(resolved_n->IsVdmos);
    CHECK(resolved_n->GateResistance == Catch::Approx(2.0));
    CHECK(resolved_n->GateDrainMaxCapacitance == Catch::Approx(150e-12));

    Core::MOSFET pfet(Core::ComponentType::PMOS);
    pfet.SetName("M2");
    pfet.SetLibraryModel("AO_P");
    const auto resolved_p = Core::ResolveParameters(circuit, pfet);
    REQUIRE(resolved_p);
    CHECK(resolved_p->IsVdmos);
    CHECK(resolved_p->ThresholdVoltage == Catch::Approx(-1.2));

    const TestSupport::NodalysInUse nodalys;
    const Core::OperatingPointRun run = Core::RunOperatingPoint(circuit);
    REQUIRE(run.Result.has_value());
    // Gate at 5 V (VTO=1.5) turns M1 hard on: drain node 3 pulls near 0 V (~1 A into 12 Ohm)
    CHECK(run.Result->NodeVoltages[3] < 0.6);
}

TEST_CASE("A vendor subcircuit referencing a top-level VDMOS model runs on Nodalys", "[spice_library]") {
    constexpr std::string_view VENDOR_LIB = R"(* Vendor half-driver + VDMOS switch
.model PWR_NFET VDMOS(VTO=1.6 KP=6 RD=0.05 RS=0.02 RG=2 CGS=250p CGDMIN=15p CGDMAX=120p)
.SUBCKT SMART_LS IN DRAIN GND
EDRV DRV GND TABLE {v(IN, GND)} = (0, 0) (1.2, 0) (2.0, 5) (5.0, 5)
RG DRV G 10
M1 DRAIN G GND PWR_NFET M=2
.ENDS SMART_LS
)";
    const Core::SpiceLibrary library = Core::ReadSpiceLibrary(VENDOR_LIB);
    REQUIRE(library.Models.size() == 1);
    REQUIRE(library.Subcircuits.size() == 1);
    CHECK(library.Models[0].Kind == Core::ComponentType::NMOS);

    Core::SubcircuitInstance stage("SMART_LS", {"IN", "DRAIN", "GND"});
    stage.SetName("X1");
    Core::VCC supply;
    supply.SetName("V1");
    supply.SetValue(12.0);
    Core::VCC input;
    input.SetName("V2");
    input.SetValue(3.3);
    Core::Resistor load;
    load.SetName("R1");
    load.SetValue(12.0);
    const Core::Ground ground;

    Core::Circuit circuit;
    circuit.Add(supply, {1});
    circuit.Add(input, {2});
    circuit.Add(load, {1, 3});
    circuit.Add(stage, {2, 3, 0});
    circuit.Add(ground, {0});
    circuit.AddLibraryModel(library.Models.front());
    circuit.AddSubcircuit(MakeDefinition(library.Subcircuits.front()));

    const TestSupport::NodalysInUse nodalys;
    const Core::OperatingPointRun run = Core::RunOperatingPoint(circuit);
    INFO((run.Result ? std::string{} : run.Result.error()));
    REQUIRE(run.Result.has_value());
    CHECK(run.Result->NodeVoltages[3] < 0.5);
}
