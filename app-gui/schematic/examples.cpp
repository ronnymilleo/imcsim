/**
 * @file    examples.cpp
 * @brief   Ready circuits, with their analyses set up, that the user can open to learn from.
 */

#include "schematic/examples.h"

#include "example_files.h"
#include <algorithm>
#include <array>
#include <format>

namespace GUI {

namespace {

constexpr auto EXAMPLES = std::to_array<Example>({
    {
        .Title = "Voltage divider with a load",
        .Group = "Basics",
        .Description = "Two 10k resistors split 10 V, but the 10k load on the lower one pulls the output from 5 V "
                       "down to 3.33 V. Run the operating point and compare the voltages and currents of R1, R2 "
                       "and R3.",
        .FileName = "voltage_divider.imcsim",
    },
    {
        .Title = "RC low-pass filter",
        .Group = "Basics",
        .Description = "A 1k resistor and a 100n capacitor, with the corner at 1.6 kHz. Run the AC sweep for the "
                       "Bode plot of the input and the capacitor, or the transient to see a 1 kHz sine attenuated "
                       "and delayed.",
        .FileName = "rc_low_pass_filter.imcsim",
    },
    {
        .Title = "Noise through an RC low-pass filter",
        .Group = "Basics",
        .Description = "The 1k and 100n low-pass of the example above, driven by 100 mV rms of white noise, a new "
                       "sample every 50 us, which is a flat 1 mV per root hertz up to 10 kHz. Run the transient "
                       "(19 ms, within one window of the plot), then open the Spectrum tab of the Output window: the "
                       "input floor is flat and the output follows it up to the 1.6 kHz corner and falls beyond it. "
                       "The noise changes on each run; "
                       "the seed of the Simulation settings only fixes the Random sources.",
        .FileName = "noise_through_rc_low_pass.imcsim",
    },
    {
        .Title = "Monte Carlo of an RC low-pass filter",
        .Group = "Basics",
        .Description = "The 1k and 100n low-pass again, with the resistor within 5% and the capacitor within 10%. The "
                       "analysis is an AC sweep run as Monte Carlo: 100 runs with the values drawn within those "
                       "tolerances, from the seed of the settings, plus the nominal run. Run it and open the Monte "
                       "Carlo tab of the Output window: the corner frequency spreads over about 11% around the "
                       "nominal 1.6 kHz, and a click on a row of the table shows that run in the AC sweep tab.",
        .FileName = "monte_carlo_rc_low_pass.imcsim",
    },
    {
        .Title = "LED dimmer with a potentiometer",
        .Group = "Basics",
        .Description =
            "A 10k potentiometer wired as a rheostat, its wiper tied to its second end, in series with a 220 Ohm "
            "resistor and a red LED on 5 V. Select RV1 and move its wiper in the properties, then run the "
            "operating point: with the wiper at 30% the rheostat is 3k and the LED gets about 1 mA, and "
            "toward 0% the current grows to about 14 mA.",
        .FileName = "potentiometer_led_dimmer.imcsim",
    },
    {
        .Title = "Switches as AND and OR",
        .Group = "Basics",
        .Description =
            "Two switches in series light the red LED only when both are closed, and two in parallel light the "
            "green one when either is. Select a switch, tick Closed in its properties, and run the operating "
            "point to see the LED currents: 9 to 10 mA when lit and almost nothing when not.",
        .FileName = "switches_and_or.imcsim",
    },
    {
        .Title = "Series RLC resonance",
        .Group = "Basics",
        .Description =
            "A 10 mH inductor, a 100n capacitor and a 100 Ohm resistor in series resonate at 5 kHz, "
            "where the voltage on the resistor peaks with a quality factor of about 3. Run the AC sweep "
            "for the band-pass response and read its -3 dB band, or the transient to see the output build up "
            "at the 5 kHz of the source. The math channel Z, -V(IN)/I(Vin1), is the impedance the source sees: on "
            "the AC sweep it dips to 40 dB, 100 Ohm, at 0 degrees at resonance, capacitive below it and inductive "
            "above.",
        .FileName = "series_rlc.imcsim",
    },
    {
        .Title = "Poles of a series RLC low-pass",
        .Group = "Basics",
        .Description =
            "A 100 Ohm resistor, a 10 mH inductor and a 100n capacitor in series, with the output across the capacitor "
            "and the Poles and zeros analysis selected. Run it and read the Poles and zeros tab of the Output window: "
            "one pair of complex poles at -5000 +/- j31225 rad/s, a natural frequency of 5.03 kHz and a quality "
            "factor of 3.16, and no zeros. Run the AC sweep too and tick Show poles and zeros in its tab: the dashed "
            "line at 5.03 kHz sits at the peak of the response, which rises about 10 dB there, as Q = 3.16 predicts.",
        .FileName = "rlc_low_pass_poles_and_zeros.imcsim",
    },
    {
        .Title = "Noise of an RC low-pass filter",
        .Group = "Basics",
        .Description = "A 10k resistor and a 10n capacitor, with the corner at 1.6 kHz, and the Noise analysis "
                       "selected: it measures the thermal noise of R1 at the capacitor, from 1 Hz to 1 MHz. Run it "
                       "and read the Noise tab of the Output window: the density is flat at 12.9 nV per root hertz "
                       "up to the corner and falls beyond it, the output totals 0.64 uV rms, which is the sqrt(kT/C) "
                       "of a 10n capacitor whatever the resistor, and R1 is the whole of it. The dashed input-referred "
                       "noise climbs where the filter attenuates.",
        .FileName = "noise_analysis_rc_low_pass.imcsim",
    },
    {
        .Title = "Gain and impedances of a resistive attenuator",
        .Group = "Basics",
        .Description = "Three resistors, 10k, 15k and 30k, split a 10 V supply, with the Transfer function analysis "
                       "selected from V1 to the node of R1, R2 and R3. Run it and read the Transfer function tab: "
                       "the gain is 0.5, since R2 and R3 in parallel make 10k, the source sees 20 kOhm, and the "
                       "output looks back into 5 kOhm, R1, R2 and R3 in parallel. No frequency sweep is needed: "
                       "it is the small-signal DC gain and its two resistances.",
        .FileName = "transfer_function_attenuator.imcsim",
    },
    {
        .Title = "S-parameters of an LC low-pass",
        .Group = "Basics",
        .Description =
            "Two 8 uH inductors and a 3.18 nF capacitor make a T low-pass between two ports, the Block pin markers "
            "IN and OUT, set as S-parameter ports of 50 Ohm in their properties. Run the S-parameters analysis and "
            "open its tab: on the Smith chart S11 starts at the center, matched, and sweeps out to the rim as the "
            "inductors stop the signal, while S21 stays near 0 dB up to about 1 MHz and falls beyond it. Hover a "
            "point for the impedance, the VSWR and the return loss, or save the matrix as a Touchstone .s2p file.",
        .FileName = "s_parameters_lc_low_pass.imcsim",
    },
    {
        .Title = "Measured filter from a Touchstone file",
        .Group = "Basics",
        .Description =
            "The LC low-pass of the example above as a network analyzer would give it: SNP1 is a Touchstone two-port "
            "block holding the .s2p data of the filter with a little loss in its parts, 31 points from 100 kHz to "
            "10 MHz, between the 50 Ohm ports IN and OUT. Switch the backend to Nodalys and run S-parameters: the "
            "sweep of 100 points per decade reads the file between its points, interpolated in magnitude and phase, "
            "and S21 falls from about -0.1 dB at 1 MHz to -54 dB at 10 MHz. Select SNP1 and load your own .s2p file "
            "to put a measured part in a circuit.",
        .FileName = "touchstone_measured_low_pass.imcsim",
    },
    {
        .Title = "Amplitude modulator from a behavioral source",
        .Group = "Basics",
        .Description =
            "B1 is a behavioral source whose voltage is a formula of other voltages, named by their net labels: the 10 "
            "kHz "
            "CARRIER times one plus half the 500 Hz message MSG. Run the transient: OUT is the carrier with its "
            "amplitude "
            "following the message, between 0.5 and 1.5 V, an amplitude modulation at 50%. Select B1 and change the "
            "expression in its properties, to V(CARRIER)*V(MSG) for a balanced modulator, for one.",
        .FileName = "behavioral_am_modulator.imcsim",
    },
    {
        .Title = "Diode curves",
        .Group = "Diodes",
        .Description = "A 1N4148, a 1N4007 and a 1N5819 Schottky, each with its own 100 Ohm resistor, across one "
                       "source swept from 0 to 2 V. Run the DC sweep: each current rises along the same slope once "
                       "its diode conducts, and only the knee voltage differs, lowest for the Schottky and highest "
                       "for the 1N4148.",
        .FileName = "diode_curves.imcsim",
    },
    {
        .Title = "Zener regulator",
        .Group = "Diodes",
        .Description = "A 5.1 V Zener holds the 1k load steady through a 330 Ohm resistor while the supply is swept "
                       "from 0 to 20 V. Run the DC sweep: the output follows the supply up to the breakdown, then "
                       "stays near 5 V while the Zener current grows.",
        .FileName = "zener_regulator.imcsim",
    },
    {
        .Title = "Full-bridge rectifier",
        .Group = "Diodes",
        .Description = "Four 1N4007 diodes turn a 60 Hz, 17 V peak sine into DC on a 100u reservoir capacitor. "
                       "Run the transient to see the ripple on the load and the short pulses that recharge it "
                       "through D1.",
        .FileName = "full_bridge_rectifier.imcsim",
    },
    {
        .Title = "Harmonic balance of a half-wave rectifier",
        .Group = "Diodes",
        .Description = "A 5 V, 1 kHz sine charges a 1u capacitor through a 1N4148 and a 1k load drains it, so the "
                       "capacitor holds a little over 3 V and droops a lot between peaks. The Harmonic balance "
                       "analysis, at 1 kHz with 24 harmonics, finds that periodic state without waiting out a "
                       "startup. It runs on the Nodalys engine only (Edit > Preferences > Simulation): with ngspice "
                       "it is disabled. Run it and read the Harmonic balance tab: the DC level, a 0.93 V "
                       "fundamental of ripple and the harmonics beyond it, falling with their order, and the "
                       "diode current as narrow pulses.",
        .FileName = "harmonic_balance_rectifier.imcsim",
    },
    {
        .Title = "Two-tone harmonic balance of a Schottky diode mixer",
        .Group = "Diodes",
        .Description =
            "A 1 MHz, 1 V local oscillator (LO) and a 1.1 MHz, 100 mV RF signal combine through two 50 Ohm resistors "
            "into a 1N5819 Schottky diode, and a 1k and 1n low-pass at 159 kHz keeps their 100 kHz difference (IF) "
            "while attenuating the RF and LO carriers. The Harmonic balance analysis has Second tone on in Box mode "
            "(9 harmonics of the strong LO and 3 of the weak RF, 66 mixing products); it runs on the Nodalys engine "
            "only (Edit > Preferences > Simulation). Run it and read the Harmonic balance tab: the spectrum labels "
            "each bar with (m1, m2), showing the (-1, 1) IF tone at 100 kHz on V(IF) alongside the attenuated LO "
            "feedthrough (1, 0) and sum product (1, 1), while the Products table lists every spur in dBc and the "
            "waveform window reconstructs one 10 us beat period.",
        .FileName = "hb_diode_mixer.imcsim",
    },
    {
        .Title = "LED driver",
        .Group = "Transistors",
        .Description = "A 2N2222A switches a red LED from a 1 kHz, 0 to 5 V pulse. Run the transient to see the "
                       "input and the LED current.",
        .FileName = "led_driver.imcsim",
    },
    {
        .Title = "NMOS switch",
        .Group = "Transistors",
        .Description = "A 2N7000 switches a 100 Ohm load on 12 V from a 0 to 5 V, 1 kHz pulse at its gate, through "
                       "a 100 Ohm resistor. Run the transient: the drain falls to about 0.6 V and the load draws "
                       "114 mA while the gate is high, and the drain returns to 12 V when it is low. The gate current "
                       "is only a small spike at each edge, the charge of the gate capacitance.",
        .FileName = "nmos_switch.imcsim",
    },
    {
        .Title = "MOSFET output characteristics",
        .Group = "Transistors",
        .Description = "Drain current of a 2N7000 against its drain voltage, one curve per gate voltage from 2.5 V "
                       "to 3.5 V. Run the DC sweep: each curve rises in the ohmic region and flattens in saturation, "
                       "and a higher gate voltage lifts the plateau.",
        .FileName = "mosfet_output_characteristics.imcsim",
    },
    {
        .Title = "BJT output characteristics",
        .Group = "Transistors",
        .Description = "Collector current of a 2N3904 against its collector voltage, one curve per base current "
                       "from 10u to 50u. Run the DC sweep.",
        .FileName = "bjt_output_characteristics.imcsim",
    },
    {
        .Title = "Current mirror",
        .Group = "Transistors",
        .Description = "Two 2N3904 copy the current of the reference branch, a 10k resistor on a supply stepped from "
                       "3 V to 11 V, into the output branch. Run the DC sweep of the output supply: each curve is "
                       "nearly flat at the reference current once Q2 leaves saturation, above about 0.2 V, and rises "
                       "slightly with the voltage because of the Early effect.",
        .FileName = "current_mirror.imcsim",
    },
    {
        .Title = "Common-emitter amplifier",
        .Group = "Transistors",
        .Description = "A 2N3904 biased by a 51k and 10k divider at 1.2 mA, with a 4.7k collector resistor, a 1k "
                       "emitter resistor bypassed by 100u, 10u coupling capacitors and a 10k load. Run the AC sweep: "
                       "the mid-band gain is 43 dB, with corners at 77 Hz, from the coupling and bypass capacitors, "
                       "and 18 MHz, from the transistor capacitances. The transient turns a 10 mV, 1 kHz sine into "
                       "an inverted 1.4 V one around 6 V of collector bias.",
        .FileName = "common_emitter_amplifier.imcsim",
    },
    {
        .Title = "Stability of a common-emitter amplifier",
        .Group = "Transistors",
        .Description =
            "The biased 2N3904 stage of the common-emitter example with a port at its input and one at its output, the "
            "Block pin markers IN and OUT set as 50 Ohm ports, and the S-parameters analysis selected from 1 MHz to 1 "
            "GHz. Run it and open the Stability view of its tab: the sentence above the plots says the amplifier is "
            "potentially unstable up to about 290 MHz, where K stays below 1 (lowest, 0.07, at 10 MHz), and "
            "unconditionally stable above. The gain below is one curve in two kinds: the maximum stable gain MSG "
            "(dashed, 36 dB at 1 MHz) where it can oscillate, and the maximum available gain MAG (solid) where it "
            "cannot. Then pick the Smith chart, check Stability circles: they open at 34 MHz, where mu is lowest, "
            "and the hatching marks the source and load terminations that make the amplifier unstable. Move Circles at "
            "up to about 460 MHz and the source circle leaves the chart, which the note says. Z and Y are in the "
            "Quantity choice "
            "with the Nodalys engine. The two 10 MOhm resistors at the ports only give those nodes a DC path, so the "
            "operating "
            "point is defined.",
        .FileName = "stability_common_emitter.imcsim",
    },
    {
        .Title = "Power sweep of a class-A amplifier",
        .Group = "Transistors",
        .Description =
            "A 2N3904 class-A stage between two 50 Ohm ports: a 100u choke feeds the collector from 3 V, a 390 and "
            "330 Ohm divider biases it at about 40 mA, and a 12 Ohm emitter resistor sets a gain of 15.3 dB. The "
            "Harmonic balance analysis has Sweep the input power on, from -30 to 10 dBm at 1 MHz: port 1 (IN) is "
            "driven and port 2 (OUT) is the load. It runs on the Nodalys engine only (Edit > Preferences > "
            "Simulation). Run it and read the Harmonic balance tab: the output power rises dB for dB, then flattens "
            "near 16.8 dBm, where the 40 mA swing into 50 Ohm runs out; the gain falls by 1 dB at 2.1 dBm in, 16.4 "
            "dBm out, the diamond on the plot. The power-added efficiency peaks at 37 %, below the 50 % a class-A "
            "stage fed through a choke can reach, and the phase of S21 stays near -176 degrees, moving by less than a "
            "degree into compression. The two 10 MOhm resistors at the ports only give those nodes a DC path.",
        .FileName = "hb_power_sweep_amplifier.imcsim",
    },
    {
        .Title = "Load-pull of a class-A amplifier",
        .Group = "Transistors",
        .Description =
            "The class-A stage of the power sweep example, driven at a fixed 5 dBm, a little past its 1 dB compression "
            "point, while the load of port 2 steps over a grid of 15 by 15 points across the Smith chart, out to "
            "|Gamma| = 0.9. The Harmonic balance analysis has Pull the load on; it runs on the Nodalys engine only "
            "(Edit > Preferences > Simulation). Run it and read the Harmonic balance tab: the blue rings are the loads "
            "1, 2 and 3 dB below the most output power, about 16.8 dBm into 50 Ohm, and the green rings those 5, 10 "
            "and 20 points below the best power-added efficiency, about 41 % into near 106 - j33 Ohm: a higher load "
            "lets the collector swing further for the same 40 mA, so less of the supply is lost in the transistor. "
            "Hover over a load to read its impedance, output power, gain and efficiency.",
        .FileName = "hb_load_pull_amplifier.imcsim",
    },
    {
        .Title = "Bias sensitivity of a common-emitter stage",
        .Group = "Transistors",
        .Description =
            "The common-emitter amplifier above with the Sensitivity analysis selected and its output at the "
            "base, where the divider sets the bias. Run it, then tick "
            "Color the schematic at the top of the Sensitivity tab of the Output window (or choose View > Wire "
            "Colors > Sensitivity): the parts are colored by how much a change of their value moves "
            "the DC voltage of the base, hot for the most influential. After the supply, the 51k and 10k "
            "divider resistors R1 and R2 dominate, by about 1.5 V for 100 % more of either (15 mV per 1 %), with "
            "opposite "
            "signs, since a larger R1 lowers the base and a larger R2 raises it; the table of the Sensitivity "
            "tab in the Output window lists every part with its sign, and the capacitors and the collector "
            "and load parts barely matter. The transistor itself is not listed: only the values of "
            "resistors, capacitors, inductors and sources are.",
        .FileName = "bias_sensitivity.imcsim",
    },
    {
        .Title = "Monte Carlo of a transistor bias point",
        .Group = "Transistors",
        .Description =
            "The divider bias of a common-emitter stage, with every resistor within 5%. The operating point runs as "
            "Monte "
            "Carlo: 200 runs with the values drawn from the seed of the settings, plus the nominal one. Run it and "
            "open "
            "the Monte Carlo tab of the Output window: the base stays within about 0.1 V of its 1.9 V, while the "
            "collector, at 6.3 V nominal, spreads from about 5.8 to 6.8 V. A click on a row shows that run on the "
            "schematic.",
        .FileName = "monte_carlo_bias_point.imcsim",
    },
    {
        .Title = "Small-signal model of a BJT",
        .Group = "Transistors",
        .Description = "A 2N3904 common-emitter stage on top and its hybrid-pi model below: rpi = 3.17k and a VCCS "
                       "of gm = 52.3m A/V, worked out at its 1.38 mA operating point, with RC and ro = 57k. Run the "
                       "AC sweep: both gains read 47 dB in the middle band, and only the real transistor rolls off "
                       "at high frequency, since the model has no capacitances. The transient shows the same 2.3 V "
                       "out of a 10 mV sine, around 5.5 V on the real collector and around 0 V on the model, which "
                       "only holds the signal.",
        .FileName = "hybrid_pi_model.imcsim",
    },
    {
        .Title = "Class AB amplifier",
        .Group = "Transistors",
        .Description = "Two push-pull emitter followers, a 2N3904 and a 2N3906, drive a 16 Ohm load from a 1.5 V, "
                       "1 kHz sine and 12 V and -12 V supplies. On the left the bases are tied together, as in a "
                       "class B stage: neither transistor conducts below about 0.6 V, so the output stays flat around "
                       "zero (crossover distortion). On the right two 1N4148 diodes bias both transistors just on, at "
                       "a few mA, and the output follows the input. Run the transient and compare both outputs with "
                       "the input: the net labels IN, OUT_B and OUT_AB name them in the plots, and the two IN labels "
                       "join the input to the class AB stage with no wire between them.",
        .FileName = "class_ab_amplifier.imcsim",
    },
    {
        .Title = "Astable multivibrator started by an initial voltage",
        .Group = "Transistors",
        .Description =
            "Two 2N3904 stages, each driving the base of the other through a 10n capacitor, with 47k base "
            "resistors: an astable multivibrator with a period of about 0.68 ms. Built exactly symmetric, it has a "
            "balance point where both transistors conduct equally, and it would stay there until rounding noise "
            "pushed it away, at a moment nobody chooses. The Initial voltage part, IC 5V, on the first collector "
            "breaks the symmetry on purpose: that node is held at 5 V while the starting point is found, so the "
            "capacitor between it and the second base starts charged to about 4.3 V, and when the node is released "
            "the first collector falls, drags the second base below zero and turns the second transistor off. From "
            "there the circuit oscillates by itself. Run the transient, which lasts 2 ms, about three periods, "
            "and look at both collectors, which swing between about 0.1 V and the 5 V supply. Its 0.2 us step is "
            "short on purpose: the edges are steep, and with a longer one ngspice misplaces them. The plot opens "
            "on its first 10000 points, nearly the whole run; its scroll bar reaches the rest. Only the transient "
            "uses the part: the operating point shows the balance point.",
        .FileName = "astable_multivibrator.imcsim",
    },
    {
        .Title = "Bistable started in the state a nodeset picks",
        .Group = "Transistors",
        .Description =
            "Two 2N3904 stages, each driving the base of the other through a 10k resistor: a bistable, the cell of "
            "a flip-flop. It has two stable states, one with the first transistor on and the second off and the "
            "other the other way round, and an unstable balance point between them, so the circuit alone does not "
            "say which one a solver finds. The Nodeset parts, NS 0.2V on the first collector and NS 5V on the "
            "second, are a starting guess for the operating point: they pick the state with the first transistor "
            "conducting, and the operating point lands in it on both engines, with the first collector near "
            "0.1 V and the second near 5 V. A nodeset only guides the search, it does not hold the voltage, so "
            "the result is a true state of the circuit. Swap the two values, 5 V on the first and 0.2 V on the "
            "second, and run again to get the other state. Use it for any circuit with more than one operating "
            "point, such as a latch or a Schmitt trigger. The net labels C1 and C2 join each collector to the "
            "base resistor of the other stage.",
        .FileName = "bistable_nodeset.imcsim",
    },
    {
        .Title = "Op-amp inverting amplifier",
        .Group = "Op-amps",
        .Description = "An ideal op-amp amplifies a 0.5 V, 1 kHz sine by -10, set by its 1k input and 10k feedback "
                       "resistors, between 15 V and -15 V supplies. Run the transient to see the inverted output; "
                       "raise the input amplitude past 1.5 V to see it clip, then switch U1 to the uA741 model to see "
                       "a real part clip 1 V short of the supplies.",
        .FileName = "op_amp_inverting_amplifier.imcsim",
    },
    {
        .Title = "Op-amp non-inverting amplifier",
        .Group = "Op-amps",
        .Description = "An ideal op-amp with a 1 MHz gain-bandwidth product amplifies a 0.5 V, 1 kHz sine by "
                       "1 + 10k / 1k = 11, or 20.8 dB, between 15 V and -15 V supplies. Run the AC sweep: the gain "
                       "is flat and then falls at 91 kHz, the gain-bandwidth product divided by the gain. The "
                       "transient shows the output in phase with the input, unlike the inverting amplifier.",
        .FileName = "non_inverting_amplifier.imcsim",
    },
    {
        .Title = "Input offset of two op-amps",
        .Group = "Op-amps",
        .Description =
            "Two non-inverting amplifiers with a gain of 101 and their inputs grounded, so all that reaches the output "
            "is the "
            "input offset of each op-amp, amplified. Run the operating point: the LM358, with a typical offset of 3 "
            "mV, "
            "settles near 0.29 V, and the precision OP07, with 60 uV, near 6 mV. Pick Custom in the model list of an "
            "op-amp to set its offset, VOS, by hand.",
        .FileName = "op_amp_input_offset.imcsim",
    },
    {
        .Title = "Op-amp integrator",
        .Group = "Op-amps",
        .Description = "An inverting integrator with a 10k input resistor and a 10n feedback capacitor, plus a 1M "
                       "resistor across the capacitor that keeps the DC gain finite. Run the AC sweep: above the "
                       "16 Hz corner the gain falls 20 dB per decade and crosses 0 dB near 1.6 kHz, which is 1 / "
                       "(2 pi R C). The transient shows a 1 V, 1 kHz sine come out as a cosine of 1.6 V that starts "
                       "at 0 V, so it sits below zero at first and the offset fades slowly through the 1M resistor.",
        .FileName = "op_amp_integrator.imcsim",
    },
    {
        .Title = "Schmitt trigger",
        .Group = "Op-amps",
        .Description = "An op-amp with positive feedback, 1k to ground and 10k from the output, flips its output "
                       "between about 15 V and -15 V only when the input passes +-1.36 V, the output swing over 11, "
                       "and not at 0 V. Run the transient: a 3 V, 1 kHz sine at the inverting input gives a square "
                       "wave, and the voltage on the other input steps between the two thresholds. At rest the "
                       "circuit has two stable states, so the output may start on either supply.",
        .FileName = "schmitt_trigger.imcsim",
    },
    {
        .Title = "Sallen-Key low-pass filter",
        .Group = "Op-amps",
        .Description = "A second-order low-pass filter around a unity-gain op-amp: two 10k resistors, 22n and 10n "
                       "capacitors, with a corner near 1.1 kHz and a quality factor of 0.74, close to a Butterworth "
                       "response. Run the AC sweep: the gain is flat up to 1 kHz, is 3 dB down at 1.12 kHz and falls "
                       "40 dB per decade beyond it.",
        .FileName = "sallen_key_low_pass.imcsim",
    },
    {
        .Title = "Which part sets the corner of a Sallen-Key filter",
        .Group = "Op-amps",
        .Description =
            "The Sallen-Key filter above with the Sensitivity analysis selected, its kind set to AC and its output at "
            "the filter output, driven by Vin1 from 10 Hz to 100 kHz. Run it (it needs the Nodalys engine, chosen in "
            "Preferences) and open the Sensitivity tab of the Output window: the plots show, for each part, how many "
            "dB and degrees the response changes for a 1 % higher value, against frequency, with the five most "
            "influential parts checked. The marker starts at the -3 dB point, 1.1 kHz, where the table ranks the "
            "parts by their influence on the corner: the 10 nF capacitor C2 leads, at -0.089 dB and -0.42 degrees per "
            "1 %, then the two 10k resistors at -0.046 dB, then C1 at about -0.002 dB, since it moves the quality "
            "factor and the phase more than the gain. The four changes add up to twice the slope of the "
            "response, since scaling every R and C by one factor scales the frequency axis by its square. Drag "
            "the marker to read another frequency, and tick Color the schematic to color the parts at that "
            "frequency.",
        .FileName = "ac_sensitivity_sallen_key.imcsim",
    },
    {
        .Title = "Buck converter",
        .Group = "Switching",
        .Description =
            "A voltage-controlled switch, driven by a 10 kHz pulse at 50% duty, chops a 12 V supply. A 1N5819 "
            "keeps the inductor current flowing while the switch is open, and L1 (1 mH) with C1 (100u) "
            "average it into about 5.8 V on a 10 Ohm load. Run the transient: the output overshoots to "
            "about 9 V, rings at the LC resonance near 500 Hz and settles with a ripple of 0.2 V. The step is 0.1 us "
            "so that the ring of the switch node after each edge, which peaks near 19 V, is resolved; the plot "
            "opens on its first millisecond, and its scroll bar reaches the rest.",
        .FileName = "buck_converter.imcsim",
    },
    {
        .Title = "Controlled rectifier (half-wave)",
        .Group = "Switching",
        .Description =
            "A thyristor rectifies a 10 V, 50 Hz sine into a 100 Ohm load: a 5 V gate pulse of half a millisecond, "
            "referenced to the cathode, fires it at 60 degrees of every positive half-cycle, and it latches on "
            "after the pulse ends, until the anode current falls below the 5 mA holding current near the zero "
            "crossing. Run the transient: the load follows the sine from 60 degrees on, and its mean over a period "
            "is about 2.2 V, where a plain diode would give about 3 V. Both engines run it: Nodalys takes every "
            "figure as a parameter of its latching device, while ngspice runs the two-transistor pair of the "
            "imcsim_scr subcircuit. Change the delay of Vin2 to move the firing angle: 90 degrees halves the "
            "mean, and a delay past the zero crossing leaves the load dark. The step is 0.2 ms, fifty points a "
            "period, and the solver lands on the commutation instant itself.",
        .FileName = "controlled_rectifier_half_wave.imcsim",
    },
    {
        .Title = "Controlled rectifier with an inductive load",
        .Group = "Switching",
        .Description =
            "The same thyristor and gate pulse drive a load of 50 Ohm and 0.2 H. The inductor stretches the "
            "current past the zero of the sine, and the 1N4007 across the load carries it while the thyristor "
            "is off: run the transient and watch the anode current of SCR1 stop at the zero crossing while the "
            "load current keeps rippling through D1, waiting for the next gate pulse at 60 degrees. The load "
            "voltage sits at about minus a diode drop for most of the freewheeling, and its mean is about "
            "2 V over a period. The gate pulse is referenced to the cathode, as a real gate drive is, "
            "because the gate current returns through it.",
        .FileName = "controlled_rectifier_inductive_load.imcsim",
    },
    {
        .Title = "Controlled bridge rectifier",
        .Group = "Switching",
        .Description =
            "Two thyristors over a bridge of diodes rectify both half-cycles: SCR1 and SCR2 fire together at 60 "
            "degrees, each on the half-cycle its anode sits positive, and D1 and D2 return the current, so the "
            "100 Ohm load sees a full-wave chopped sine of about 3.8 V mean, nearly twice the half-wave one. The "
            "two gate pulses are referenced to the common cathode rail, where both cathodes meet, and run at the "
            "10 ms of the half-cycle, so each thyristor gets one on its turn; the load side is grounded through "
            "that rail. R2, 1 MOhm from the transformer side to ground, gives the floating source "
            "the DC reference a simulation of a floating bridge needs, carrying 10 uA at the peak. Both engines "
            "run it, and both land on each natural commutation; the step is 0.2 ms. Change the delay of both "
            "gate pulses to move the firing angle, and the mean follows the cosine of it.",
        .FileName = "controlled_bridge_rectifier.imcsim",
    },
    {
        .Title = "TRIAC light dimmer",
        .Group = "Switching",
        .Description =
            "A TRIAC chops both half-cycles of a 10 V, 50 Hz sine into a 100 Ohm lamp, the way a light dimmer does: a "
            "5 V gate pulse of half a millisecond, referenced to MT1, fires it at 60 degrees of every half-cycle, "
            "positive and negative alike, and it latches on after the pulse ends until the main current falls below "
            "the 5 mA holding current near each zero crossing. Run the transient: the load follows the sine from 60 "
            "degrees on in both directions, so it sees a full-wave chopped sine whose RMS is about 6.3 V, where the "
            "whole sine would give 7.1 V; the mean over a period is zero, since the two half-cycles mirror each "
            "other. It runs on Nodalys, which takes every figure as a parameter of its bidirectional latching device; "
            "ngspice refuses the TRIAC. Change the delay of Vin2 to move the firing angle: a later "
            "pulse dims the lamp, and a delay past the peak leaves it dark. The step is 0.2 ms, and the solver lands "
            "on each commutation instant itself.",
        .FileName = "triac_dimmer.imcsim",
    },
    {
        .Title = "DIAC-triggered TRIAC dimmer",
        .Group = "Switching",
        .Description =
            "The classic light dimmer: a 120 V, 60 Hz line feeds a 100 Ohm lamp, and a TRIAC from the lamp to ground "
            "switches it. R2 and C1 across the TRIAC time the firing: C1 charges through R2 behind the line, and when "
            "V(C1) reaches the 32 V breakover of the DIAC, the DIAC snaps back to about 27 V and dumps a short pulse "
            "of the charge into the gate, which fires the TRIAC; the DIAC releases as soon as its current falls "
            "below 1 mA. Both parts conduct both ways, so the same happens on the negative half-cycle. Run the "
            "transient: V(C1) ramps to the breakover and drops by the snapback at each firing, the TRIAC voltage "
            "collapses there, and the lamp current follows the line from that angle to the next zero crossing. "
            "Raise R2 to dim the lamp: C1 charges slower and reaches the breakover later in each half-cycle. It "
            "runs on Nodalys: ngspice refuses the DIAC and the TRIAC.",
        .FileName = "diac_triac_dimmer.imcsim",
    },
    {
        .Title = "GTO chopper",
        .Group = "Switching",
        .Description =
            "A GTO chops a 100 V DC supply into a 10 Ohm load at 1 kHz, which a plain thyristor cannot do: it would "
            "latch on and never let go while the load keeps its current far above the holding current. Two pulse "
            "sources in series drive the gate, referenced to the cathode: Vin3 gives +5 V for 20 us at 0.1 ms of each "
            "millisecond, which fires the GTO and latches it on, and Vin2 gives -15 V for 20 us at 0.5 ms, which "
            "pulls the gate current past the 2 A turn-off current IGQ and releases it while the 9.9 A of the load "
            "still flows. Run the transient: the load voltage is a 100 V square wave of 40% duty, and GTO1.A "
            "drops from 9.9 A to nothing at each turn-off, with the full supply across the device. Raise IGQ above "
            "the 14 A that the pulse draws, or lower the pulse, and the GTO stays on. It runs on Nodalys: ngspice "
            "refuses the GTO, whose gate turn-off it has no model for.",
        .FileName = "gto_chopper.imcsim",
    },
    {
        .Title = "IGBT chopper with an inductive load",
        .Group = "Switching",
        .Description =
            "An IGBT switches a 200 V supply into a 1 mH, 10 Ohm load at 10 kHz, half of each period, through a 10 "
            "Ohm gate resistor, and D1 lets the load current freewheel while it is off. Run the transient: the "
            "load current climbs toward its 10 A mean while Q1 conducts and flows through D1 while it is off, and the "
            "collector sits on the on-state line, about 1 V, then jumps to the supply. Zoom in on a turn-off: as the "
            "gate falls through its threshold, the collector rises at the Miller plateau, and Q1.C does not stop at "
            "once but keeps a tail of 15 % of the current it carried, decaying with 150 ns, which is where an IGBT "
            "loses its switching energy. Pick the 1200V 40A model for a longer tail. It runs on Nodalys: ngspice "
            "refuses the IGBT.",
        .FileName = "igbt_chopper.imcsim",
    },
    {
        .Title = "Relay driver",
        .Group = "Switching",
        .Description =
            "A 2N2222A switches the coil of a 5 V relay (70 Ohm, 50 mH) from a 5 V, 50 Hz pulse, and the contact "
            "switches 12 V into a 100 Ohm load. Run the transient: the contact closes about 0.9 ms after "
            "the base goes high, the time the coil current takes to build up, and opens about 0.85 ms "
            "after it falls, while the 1N4007 across the coil carries the current that is left and holds "
            "the collector a diode drop above 5 V.",
        .FileName = "relay_driver.imcsim",
    },
    {
        .Title = "Fast and slow-blow fuses",
        .Group = "Protection",
        .Description =
            "A 5 V supply feeds two 2.5 Ohm loads, about 1.9 A each, through a 1 A fast fuse (FU1) and a 1 A "
            "slow-blow fuse (FU2), Littelfuse 217 and 218 parts. Run the transient: FU1 blows after about 0.33 s and "
            "FU2 after about 2.1 s, for the same "
            "overload, and each branch loses its current in the same run; the Output window warns when each blew, "
            "and a flash marks it on the schematic. A fuse never blows below its rating, and every run starts with "
            "both whole, so the operating point, a DC sweep and an AC sweep always see them closed.",
        .FileName = "fuse_fast_and_slow_blow.imcsim",
    },
    {
        .Title = "Transformer power supply",
        .Group = "Transformers",
        .Description = "A 2:1 transformer (100 mH primary, 0.999 coupling, 0.1 Ohm windings) steps a 34 V peak, 60 Hz "
                       "sine down to about 16 V. Four 1N4007 and a 470u capacitor turn that into about 15 V of DC, "
                       "with a volt of ripple, across 220 Ohm; the two SB net labels join the bridge to the secondary "
                       "with no wire between them. Run the transient and read the primary current: the capacitor "
                       "recharges in short pulses of about 1.8 A.",
        .FileName = "transformer_power_supply.imcsim",
    },
    {
        .Title = "Ideal transformer",
        .Group = "Transformers",
        .Description = "A 1:2 transformer built from two controlled sources: E1 sets the secondary at twice the "
                       "primary voltage, and F1 draws twice the load current from the primary. Run the transient: "
                       "the 100 Ohm load gets 10 V from a 5 V source. Then measure only I(F1) and I(R1): the primary "
                       "draws twice the load current, so the source sees 100 / 2^2 = 25 Ohm.",
        .FileName = "ideal_transformer.imcsim",
    },
    {
        .Title = "Transmission line reflections",
        .Group = "Transmission lines",
        .Description =
            "A 2 V step through a matched 50 Ohm source resistor drives a lossless 50 Ohm, 2 ns transmission line "
            "into a 150 Ohm load (reflection coefficient +0.5). Switch the backend to Nodalys and run the transient: "
            "the input starts at 1 V (half the 2 V pulse), the wave reaches the load 2 ns later and jumps to 1.5 V, "
            "and the +0.5 V reflection returns to the input 4 ns after launch, settling both ends at 1.5 V with no "
            "re-reflection because the source matches the line.",
        .FileName = "transmission_line_reflections.imcsim",
    },
    {
        .Title = "Quarter-wave transformer",
        .Group = "Transmission lines",
        .Description =
            "A lossless 100 Ohm, 1 ns transmission line matches a 50 Ohm port (P1) to a 200 Ohm load at its "
            "quarter-wave frequency of 250 MHz (1 / 4 ns), where Z0 = sqrt(50 * 200) = 100 Ohm. Switch the backend to "
            "Nodalys and run S-parameters from 10 MHz to 1 GHz: |S11| dips to zero at 250 MHz and 750 MHz (crossing "
            "the center of the Smith chart) and returns to 0.6 at DC and 500 MHz. Add Skin R or Loss tangent in "
            "TL1 properties to see dielectric and skin-effect loss lift the nulls.",
        .FileName = "transmission_line_quarter_wave.imcsim",
    },
    {
        .Title = "Logic gates",
        .Group = "Digital",
        .Description =
            "Pulses A (250 Hz) and B (500 Hz) go through the four input pairs 10, 11, 00 and 01 in 4 ms, and an "
            "AND, an OR, a NAND and an XOR gate each drive a LED through 330 Ohm. Run the transient: AND is high "
            "only for 11, OR for all but 00, NAND for all but 11 and XOR when the inputs differ. A high reads "
            "about 4.6 V at the output, since the 50 Ohm output resistance of the gate and the LED take the rest "
            "of 5 V. The net labels A and B reach every gate with no wires between them. The Output window stacks "
            "the logic signals as lanes.",
        .FileName = "logic_gates.imcsim",
    },
    {
        .Title = "Truth table of the basic gates",
        .Group = "Digital",
        .Description =
            "Two logic inputs, A and B, reach an AND, an OR, a NAND, a NOR, an XOR and an XNOR gate through the A and "
            "B net labels, and the output of each gate is measured. The Truth table analysis is already picked: "
            "press Run, and the Output window lists the four combinations of A and B in counting order with the 0 "
            "or 1 every gate gives, so one table shows all six gates side by side. No Ground or load is needed, "
            "since a circuit of only digital parts has its own reference. Untick A or B in the analysis popover to "
            "vary one input only; the other keeps the High or Low it has in the schematic.",
        .FileName = "logic_truth_table.imcsim",
    },
    {
        .Title = "Half adder",
        .Group = "Digital",
        .Description =
            "An XOR gate gives the sum of two bits and an AND gate their carry. Run the transient through the "
            "pairs 10, 11, 00 and 01: 1 + 0 lights the sum LED, 1 + 1 lights the carry LED alone (10 in binary), "
            "0 + 0 lights neither and 0 + 1 lights the sum again.",
        .FileName = "half_adder.imcsim",
    },
    {
        .Title = "Full adder",
        .Group = "Digital",
        .Description =
            "Two XOR gates add A, B and the carry in: the first gives P = A xor B and the second SUM = P xor CIN. "
            "Two AND gates and an OR give the carry out, COUT = A and B, or P and CIN. The Truth table analysis is "
            "already picked: press Run, and the Output window lists the eight combinations of A, B and CIN in "
            "counting order with SUM and COUT, which read the number of high inputs in binary: 1 + 1 + 1 gives 11, "
            "SUM and COUT both high. Only SUM and COUT are measured, so only they are columns of the table; "
            "measure P, G1 or G2 with the Probe tool and run it again to see them too.",
        .FileName = "full_adder.imcsim",
    },
    {
        .Title = "SR latch from NAND gates",
        .Group = "Digital",
        .Description =
            "Two NAND gates, each fed by the output of the other through the Q and QN net labels, remember one "
            "bit. The inputs are active low: S_BAR low sets Q, R_BAR low resets it, and with both high the latch "
            "holds. Run the transient: S_BAR starts low, so Q is high from the start, R_BAR low at 3 ms resets "
            "it, and S_BAR low again at 6 ms sets it. Both inputs idle at the start would give the latch no state "
            "to begin from, and ngspice gives up on it.",
        .FileName = "sr_latch.imcsim",
    },
    {
        .Title = "3-bit ripple counter",
        .Group = "Digital",
        .Description =
            "Each D flip-flop has QN fed back to D, so it halves the frequency of its clock, and the next stage "
            "is clocked by that QN. From the 1 kHz Clock part, Q0 is 500 Hz, Q1 250 Hz and Q2 125 Hz, and Q2 Q1 Q0 "
            "count the rising edges of the clock in binary, the first at 0.5 ms. SET and RESET are left "
            "unconnected and read 0. The Output window stacks CLK, Q0, Q1 and Q2 as lanes, so the binary count "
            "reads down the edges.",
        .FileName = "ripple_counter.imcsim",
    },
    {
        .Title = "2-to-4 decoder with logic outputs",
        .Group = "Digital",
        .Description =
            "The 2-to-4 decoder block, from the logic blocks of the toolbar, with logic inputs on A0, A1 and EN and "
            "a logic output on each of Y0 to Y3, so the schematic shows the level of every output with no LED, "
            "resistor or Ground. The Truth table analysis is picked and varies A0 and A1 only: EN keeps the High it "
            "has in the schematic, so the table shows one output high per row. Set EN Low and run it again to see "
            "every output stay low.",
        .FileName = "decoder_logic_outputs.imcsim",
    },
    {
        .Title = "Decade counter on a 7-segment display",
        .Group = "Digital",
        .Description =
            "A 4-bit counter block counts the rising edges of a 1 kHz clock, and an AND gate clears it the moment it "
            "reaches ten (Q3 and Q1 high), so it counts 0 to 9 and over again. The BCD to 7-segment decoder block "
            "turns the count into the segments of the display. Run the transient and move the time bar, or turn "
            "Live on, to watch the digit count; the Output window reads the count as the DIGIT bus, in decimal.",
        .FileName = "decade_counter.imcsim",
    },
    {
        .Title = "Two RC filters from one block",
        .Group = "Blocks",
        .Description =
            "RC_LOWPASS is a block drawn once, a resistor and a capacitor whose values follow its parameters R and "
            "C. X1 uses the defaults, 1k and 100n, for a corner at 1.6 kHz; X2 sets R to 10k, which moves its corner "
            "a decade down, to 160 Hz. Run the AC sweep to compare FAST and SLOW, double click a block to see inside "
            "it, or select one and set its parameters in Properties.",
        .FileName = "rc_blocks.imcsim",
    },
    {
        .Title = "8-bit counter from two 4-bit blocks",
        .Group = "Blocks",
        .Description =
            "COUNTER_8BIT is a block that holds two 4-bit counter blocks: the high one steps when Q3 of the low one "
            "falls, through a NOT gate, as each stage of a ripple counter steps when the one before it falls. Double "
            "click it to go inside, and double click one of its counters to go a level further. The Output window "
            "reads Q7 to Q0 together as the COUNT bus, in hexadecimal, over the lanes of each bit.",
        .FileName = "counter_8bit_blocks.imcsim",
    },
    {
        .Title = "Precision rectifier with vendor models",
        .Group = "Blocks",
        .Description =
            "An op-amp kept as SPICE text, as a vendor's library gives one, drives a BAT54 Schottky diode whose "
            ".model came from a library too; File > Import SPICE Library brings both in. With the diode inside the "
            "feedback loop, the op-amp makes up for its drop: VOUT follows the positive half of the 1 V sine to the "
            "millivolt and stays at 0 V for the negative half. Double click the op-amp for its pins and text.",
        .FileName = "precision_rectifier.imcsim",
    },
    {
        .Title = "Multiplexed LED cube driver slice",
        .Group = "Blocks",
        .Description =
            "Two cascaded 74HC595 shift registers shift frame data through Q7S -> SER and drive physical "
            "COL[0..3] and LAYER[0..1] buses to an octal N-channel VDMOS column sink array and a quad P-channel VDMOS "
            "layer source array. Switching OE_N high during frame latching lets pull-up and pull-down resistors turn "
            "off all VDMOS gates between layers, suppressing ghosting across the 2x4 LED matrix. Runs natively on "
            "Nodalys: run the transient to compare layer rails, gate switching, and peak vs. average LED currents.",
        .FileName = "led_cube_driver_slice.imcsim",
    },
    {
        .Title = "555 timer astable oscillator",
        .Group = "Blocks",
        .Description =
            "The 555 timer (NE555) analog macromodel wired as a classic astable oscillator on 9 V with RA = 10 kOhm, "
            "RB = 10 kOhm and C1 = 100 nF (Initial = 0 V, so transient starts cleanly with uic), giving "
            "f = 1.44 / ((RA + 2 RB) C) = 480 Hz and a 66.7% duty cycle. C2 (10 nF) bypasses CTRL to ground and R3 "
            "loads OUT. Run the transient on Nodalys or ngspice to watch VC ramp between 3 V (1/3 VCC) and 6 V "
            "(2/3 VCC) as OUT switches between 0 V and 9 V.",
        .FileName = "timer_555_astable.imcsim",
    },
    {
        .Title = "Single-ended Class-A tube guitar amplifier",
        .Group = "Audio",
        .Description =
            "A 12AX7 triode preamp stage drives an EL84 power pentode through a coupling capacitor and passive RC "
            "tone network into a 25:1 output transformer (5 kOhm to 8 Ohm speaker load). Runs natively on Nodalys: "
            "switch the backend to Nodalys and run the transient to inspect the preamp gain, power-tube swing, "
            "warm filament glow and audio output across the 8 Ohm speaker.",
        .FileName = "tube_guitar_amplifier.imcsim",
    },
    {
        .Title = "Guitar tone stacks (Fender, Marshall, Vox)",
        .Group = "Audio",
        .Description =
            "Compares three classic passive guitar tone stacks — Fender Blackface TMB, Marshall Plexi/JCM800 TMB, "
            "and Vox AC30 Top Boost — driven through 38 kOhm source resistors into 1 MOhm loads. Run the AC sweep "
            "from 20 Hz to 20 kHz to see each mid-scoop and treble voicing on OUT_FENDER, OUT_MARSHALL, and OUT_VOX, "
            "or open any block to tweak its potentiometer wipers.",
        .FileName = "guitar_tone_stacks.imcsim",
    },
    {
        .Title = "Guitar distortion pedal",
        .Group = "Audio",
        .Description =
            "A single-supply 9 V overdrive/distortion pedal with a 4.5 V mid-rail reference (VREF), a 2N5458 JFET "
            "source-follower input buffer, an ideal 12 MHz op-amp clipping stage (switch U1 to NE5532, LM358 or TL072 "
            "to compare real macromodels), a passive RC tone control and audio-taper (A) Drive (RV1), Tone (RV2) and "
            "Level (RV3) potentiometers. SW2 selects between symmetrical 1N4148 silicon diodes (Throw A, tighter "
            "compression) and red LEDs (Throw B, higher headroom that light up on peaks), and SW1 is a DPDT "
            "true-bypass switch routing IN straight to OUT on Throw B. Run the transient to inspect the clipped 440 Hz "
            "waveform, check its harmonics in Spectrum, audition it with Listen or export it via Export > Save WAV..., "
            "or switch to AC sweep (20 Hz to 20 kHz) and Noise. Toggle SW1/SW2 or adjust RV1-RV3 wipers live while "
            "running on Nodalys.",
        .FileName = "guitar_distortion_pedal.imcsim",
    },
    {
        .Title = "Guitar BBD chorus pedal",
        .Group = "Audio",
        .Description =
            "A 9 V analog bucket-brigade chorus pedal inspired by the Boss CE-2: a 2N5088 emitter-follower input "
            "buffer, pre-emphasis and anti-aliasing low-pass filter (JRC4558), a 1024-stage MN3207 BBD in internal "
            "VCO mode with a dual-output clock-cancel trimpot (RV3), a reconstruction low-pass filter with dry/wet "
            "summing (JRC4558), and a single-supply LM358 triangle LFO with Rate (RV1, ~0.3-3.7 Hz) and Depth (RV2) "
            "controls. Runs natively on Nodalys: run the transient to hear the modulated 440 Hz tone (or export WAV / "
            "Listen), or run the AC sweep to see the comb-filter notches on OUT.",
        .FileName = "guitar_chorus_pedal.imcsim",
    },
    {
        .Title = "Guitar BBD analog delay pedal",
        .Group = "Audio",
        .Description =
            "A 9 V analog bucket-brigade delay pedal inspired by the Boss DM-2: a JRC4558 anti-aliasing low-pass "
            "and feedback summer, a 4096-stage MN3205 BBD in internal VCO mode with a clock-cancel trimpot (RV4), "
            "a JRC4558 reconstruction low-pass filter, and Time (RV1, ~21-205 ms), Repeats (RV2) and Mix (RV3) "
            "controls. Runs natively on Nodalys: run the transient to see decaying echo repeats after the input pulse "
            "(and export WAV or audition with Listen), or run the AC sweep to inspect the comb-filtered frequency "
            "response.",
        .FileName = "guitar_analog_delay_pedal.imcsim",
    },
    {
        .Title = "Guitar companded BBD analog delay pedal (MN3005 + SA571)",
        .Group = "Audio",
        .Description =
            "A 9 V compander-equipped analog bucket-brigade delay pedal using an SA571 2:1 compressor (U1), a "
            "JRC4558 anti-aliasing low-pass filter and AC-coupled feedback summer (U2), a 4096-stage MN3005 BBD (U3) "
            "biased near 4.05 V in internal VCO mode with a clock-cancel trimpot (RV4), a JRC4558 reconstruction "
            "low-pass filter (U4), an SA571 1:2 expander (U5), and Time (RV1, ~21-205 ms), Repeats (RV2) and Mix "
            "(RV3) Easy Controls. Runs natively on Nodalys: run the transient (50 us step, 280 ms) to compare DRY, "
            "compressed BBD_IN, expanded WET, and mixed OUT after the 440 Hz tone burst, or export WAV / Listen.",
        .FileName = "guitar_mn3005_compander_delay_pedal.imcsim",
    },
    {
        .Title = "Guitar BBD flanger pedal",
        .Group = "Audio",
        .Description =
            "A 9 V analog bucket-brigade flanger pedal inspired by the Boss BF-2: a 2SC1815 NPN emitter-follower "
            "input buffer, a JRC4558 anti-aliasing low-pass and resonance feedback summer, a 1024-stage custom Boss "
            "BF-2 style BBD (40-400 kHz, 1.28-12.8 ms) in internal VCO mode with a clock-cancel trimpot (RV5), a "
            "JRC4558 reconstruction low-pass filter and "
            "phase inverter driving an SPDT Positive/Negative phase selector (SW2), a 1:1 dry/wet output summer "
            "(JRC4558), and an LM358 triangle LFO with Rate (RV1), Depth (RV2), Manual delay bias (RV3), Resonance "
            "(RV4), and Filter Matrix switch (SW1, Throw B freezes CV at MANUAL_CV). Runs natively on Nodalys: run "
            "the transient to hear the modulated flanger sweep (or export WAV / Listen), or run the AC sweep to "
            "compare positive and negative comb-filter notches on OUT.",
        .FileName = "guitar_flanger_pedal.imcsim",
    },
    {
        .Title = "Guitar phaser pedal (MXR Phase 90)",
        .Group = "Audio",
        .Description =
            "A 9 V single-supply 4-stage JFET all-pass phaser inspired by the MXR Phase 90: a TL072 input buffer, "
            "a switchable feedback summer (SW2, closed = Block Logo, open = Script Logo), four TL072 all-pass stages "
            "modulated by matched 2N5952 JFETs, an SPDT Phase 90 / Phase 45 selector (SW1, 4 stages / 2 notches vs "
            "2 stages / 1 notch), a 1:1 dry/wet summing mixer (TL072), and a TL062 triangle LFO with a reverse-log "
            "Speed potentiometer (RV1), 2N5088 emitter follower, and 5.1 V Zener-regulated Bias trimpot (RV2). "
            "Runs natively on Nodalys: run the transient to hear the swept phaser notches (or export WAV / Listen), "
            "or run the AC sweep to inspect Phase 90 and Phase 45 notches on OUT.",
        .FileName = "guitar_phaser_pedal.imcsim",
    },
    {
        .Title = "Guitar 7-band graphic EQ pedal (Boss GE-7)",
        .Group = "Audio",
        .Description =
            "A 7-band active gyrator graphic EQ inspired by the Boss GE-7 with selectable 9 V / 18 V internal "
            "charge-pump headroom: a 1N5817 reverse-polarity Schottky diode, a TC1044SCPA voltage doubler with "
            "18 V Zener rail protection and an SPDT 18 V / 9 V selector (SW1), a 2N5088 + TL072 input buffer, a "
            "TL072 differential EQ bridge summer, six active gyrator bands (100 Hz, 200 Hz, 400 Hz, 800 Hz, 1.6 kHz, "
            "3.2 kHz), a 6.4 kHz passive RC shelf, and an active Master Level stage (RV8, TL072, 2N5088). Default "
            "faders form a classic V curve; centering all faders at 0.5 yields a flat 0 dB response. Runs natively "
            "on Nodalys: run the AC sweep to inspect the EQ curve, or run the transient to compare 18 V vs 9 V "
            "headroom on OUT.",
        .FileName = "guitar_graphic_eq_pedal.imcsim",
    },
    {
        .Title = "Guitar OTA compressor pedal (Ross/Dyna Comp)",
        .Group = "Audio",
        .Description =
            "A 9 V single-supply closed-loop OTA compressor inspired by the Ross and MXR Dyna Comp: a 1N5817 "
            "reverse-polarity Schottky diode and RC-filtered 4.5 V reference (VREF), a 2N5089 emitter-follower input "
            "buffer, an input attenuator keeping the differential swing inside the linear range of a native LM13700 "
            "OTA core (U1), an LM13700 Darlington output buffer (U1B) with external pull-down resistor (R13), a "
            "closed-loop feedback sidechain envelope detector with Sustain "
            "(RV1), Attack (RV3), 1N4148 clamp/rectifier diodes and a 2N5089 shunt controlling I_ABC with a minimum "
            "bias trickle floor, a logarithmic Level pot (RV2), a linear dry/wet Blend control (RV4), and a TL072 "
            "output buffer. Runs natively on Nodalys: run the transient to inspect envelope compression on OUT and "
            "I_ABC (or export WAV / Listen), or sweep input amplitude and adjust RV1-RV4 live.",
        .FileName = "guitar_ota_compressor_pedal.imcsim",
    },
});

} // namespace

/**
 * @brief   Lists the examples in menu order.
 * @return  Every example, grouped by topic, each group from the simplest circuit to the most involved.
 */
std::span<const Example> GetExamples() {
    return EXAMPLES;
}

/**
 * @brief   Lists the submenus the examples are sorted into.
 * @return  The name of each group once, in the order of its first example.
 */
std::vector<const char *> GetExampleGroups() {
    std::vector<const char *> groups;
    for (const Example &example : EXAMPLES) {
        if (std::ranges::none_of(groups,
                                 [&example](const char *group) { return std::string_view(group) == example.Group; })) {
            groups.push_back(example.Group);
        }
    }
    return groups;
}

/**
 * @brief   Reads an example as if it were opened from a file.
 * @param[in] example  One of GetExamples().
 * @return  The schematic and its settings, or an error when the file is missing from the build.
 */
std::expected<LoadedSchematic, std::string> LoadExample(const Example &example) {
    const auto file =
        std::ranges::find(EXAMPLE_FILES, example.FileName, &std::pair<std::string_view, std::string_view>::first);
    if (file == EXAMPLE_FILES.end()) {
        return std::unexpected(std::format("The example {} is missing from this build", example.FileName));
    }
    return LoadSchematic(file->second);
}

} // namespace GUI
