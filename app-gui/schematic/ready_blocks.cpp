/**
 * @file    ready_blocks.cpp
 * @brief   The logic blocks that come with imcsim, such as a counter or a multiplexer, built from its gates and
 *          flip-flops.
 */

#include "schematic/ready_blocks.h"

#include "ready_block_files.h"
#include "schematic/element_factory.h"
#include <algorithm>
#include <array>
#include <format>

namespace GUI {

namespace {

constexpr auto READY_BLOCKS = std::to_array<ReadyBlock>({
    {
        .Title = "4-bit counter",
        .Name = "COUNTER_4BIT",
        .Description = "A ripple counter of four D flip-flops: Q3 Q2 Q1 Q0 count the rising edges of CLK in binary, "
                       "from 0 to 15 and over again. RESET high clears it. Its logic level is 5 V.",
        .FileName = "counter_4bit.imcsim",
    },
    {
        .Title = "4-bit shift register",
        .Name = "SHIFT_REGISTER_4BIT",
        .Description = "Four D flip-flops in a row: each rising edge of CLK moves IN into Q0 and each Q on to the "
                       "next. RESET high clears it. Its logic level is 5 V.",
        .FileName = "shift_register_4bit.imcsim",
    },
    {
        .Title = "74HC595 8-bit shift register",
        .Name = "SHIFT_REGISTER_74HC595",
        .Description = "8-bit serial-in parallel-out shift register with storage latch, active-low SRCLR_N, "
                       "tri-state OE_N, and push-pull Q7S cascade output (Nodalys). Its logic level is 5 V.",
        .FileName = "shift_register_74hc595.imcsim",
    },
    {
        .Title = "TPIC6B595 power shift register",
        .Name = "SHIFT_REGISTER_TPIC6B595",
        .Description = "8-bit power logic shift register with storage latch, active-low SRCLR_N, active-low G_N "
                       "enable, open-drain VDMOS sink outputs DRAIN0..DRAIN7, and Q7S cascade (Nodalys).",
        .FileName = "shift_register_tpic6b595.imcsim",
    },
    {
        .Title = "4-to-1 multiplexer",
        .Name = "MUX_4TO1",
        .Description = "Y follows the input among D0 to D3 that S1 S0 select in binary. Its logic level is 5 V.",
        .FileName = "mux_4to1.imcsim",
    },
    {
        .Title = "2-to-4 decoder",
        .Name = "DECODER_2TO4",
        .Description = "With EN high, the output among Y0 to Y3 that A1 A0 select in binary is high and the others "
                       "low; with EN low, all of them are low. Its logic level is 5 V.",
        .FileName = "decoder_2to4.imcsim",
    },
    {
        .Title = "4-bit adder",
        .Name = "ADDER_4BIT",
        .Description = "Adds A3..A0, B3..B0 and the carry CIN into S3..S0 and the carry COUT, through four full adders "
                       "in a ripple. Its logic level is 5 V.",
        .FileName = "adder_4bit.imcsim",
    },
    {
        .Title = "4-bit comparator",
        .Name = "COMPARATOR_4BIT",
        .Description = "Compares A3..A0 with B3..B0 as binary numbers: GT is high when A is greater, EQ when they are "
                       "equal and LT when A is less. Its logic level is 5 V.",
        .FileName = "comparator_4bit.imcsim",
    },
    {
        .Title = "1-to-4 demultiplexer",
        .Name = "DEMUX_1TO4",
        .Description = "D goes to the output among Y0 to Y3 that S1 S0 select in binary; the others are low. Its logic "
                       "level is 5 V.",
        .FileName = "demux_1to4.imcsim",
    },
    {
        .Title = "BCD to 7-segment decoder",
        .Name = "BCD_TO_7SEG",
        .Description = "Lights the segments a to g of a display for the digit D3..D0 reads in binary, 0 to 9; codes "
                       "past 9 leave every segment off. Its logic level is 5 V.",
        .FileName = "bcd_to_7seg.imcsim",
    },
    {
        .Title = "Low-side MOSFET gate driver",
        .Name = "GATE_DRIVER_LOWSIDE",
        .Description = "Non-inverting low-side push-pull MOSFET gate driver (~2 A peak from 10 V VDD) with EN and "
                       "break-before-make dead-time (Nodalys).",
        .FileName = "gate_driver_lowside.imcsim",
    },
    {
        .Title = "Half-bridge MOSFET gate driver",
        .Name = "GATE_DRIVER_HALF_BRIDGE",
        .Description = "High-side and low-side half-bridge MOSFET gate driver with floating VB/VS high-side stage, "
                       "shoot-through interlock, and ~200 ns dead-time (Nodalys).",
        .FileName = "gate_driver_half_bridge.imcsim",
    },
    {
        .Title = "ULN2803 8-channel Darlington driver",
        .Name = "DRIVER_ULN2803",
        .Description =
            "8-channel NPN Darlington low-side sink array (5 V inputs, 2.7 kOhm base resistors, freewheeling "
            "clamp diodes to COM).",
        .FileName = "driver_uln2803.imcsim",
    },
    {
        .Title = "Octal NMOS VDMOS array",
        .Name = "MOSFET_ARRAY_NMOS_8CH",
        .Description = "8-channel logic-level N-channel VDMOS array (AO3400, 30 V, ~27 mOhm) with shared SRC and "
                       "100 kOhm gate pull-downs (Nodalys).",
        .FileName = "mosfet_array_nmos_8ch.imcsim",
    },
    {
        .Title = "Quad PMOS VDMOS array",
        .Name = "MOSFET_ARRAY_PMOS_4CH",
        .Description = "4-channel logic-level P-channel VDMOS high-side array (AO3401, 30 V, ~50 mOhm) with shared "
                       "SRC and 100 kOhm gate pull-ups (Nodalys).",
        .FileName = "mosfet_array_pmos_4ch.imcsim",
    },
    {
        .Title = "555 timer (NE555)",
        .Name = "TIMER_555",
        .Description = "Analog NE555 timer macromodel: 3 x 5 kOhm divider (VCC to CTRL to 1/3 VCC to GND), threshold "
                       "and trigger comparators, SR latch with active-low RESET override, push-pull OUT, and "
                       "open-drain DISCH. Runs on both Nodalys and ngspice.",
        .FileName = "timer_555.imcsim",
    },
    {
        .Title = "Fender Blackface tone stack",
        .Name = "TONE_STACK_FENDER",
        .Description = "Passive Fender Blackface TMB tone stack (100k slope, 250p treble, 100n bass, 47n mid, 250kA "
                       "treble/bass and 10kB mid potentiometers). Pins: IN, OUT, GND.",
        .FileName = "tone_stack_fender.imcsim",
    },
    {
        .Title = "Marshall Plexi/JCM800 tone stack",
        .Name = "TONE_STACK_MARSHALL",
        .Description = "Passive Marshall Plexi/JCM800 TMB tone stack (33k slope, 470p treble, 22n bass/mid, 250kB "
                       "treble, 1MA bass and 25kB mid potentiometers). Pins: IN, OUT, GND.",
        .FileName = "tone_stack_marshall.imcsim",
    },
    {
        .Title = "Vox AC30 Top Boost tone stack",
        .Name = "TONE_STACK_VOX",
        .Description = "Passive Vox AC30 Top Boost tone stack (100k slope, 50p treble, 22n bass/mid, 1MA treble/bass "
                       "potentiometers and 10k tail resistor). Pins: IN, OUT, GND.",
        .FileName = "tone_stack_vox.imcsim",
    },
});

} // namespace

/**
 * @brief   Lists the blocks that come with imcsim.
 * @return  Every ready block, in the order the part search shows them.
 */
std::span<const ReadyBlock> GetReadyBlocks() {
    return READY_BLOCKS;
}

/**
 * @brief   Finds the ready blocks whose titles or definition names hold what was typed in the part search.
 * @param[in] query  What was typed; case, spaces and dashes do not count.
 * @return  The blocks that match, in list order; every one for an empty query.
 */
std::vector<const ReadyBlock *> FindReadyBlocks(const std::string_view query) {
    const std::string normalized_query = NormalizeSearchText(query);
    std::vector<const ReadyBlock *> found;
    for (const ReadyBlock &block : READY_BLOCKS) {
        if (NormalizeSearchText(block.Title).contains(normalized_query)
            || NormalizeSearchText(block.Name).contains(normalized_query)) {
            found.push_back(&block);
        }
    }
    return found;
}

/**
 * @brief   Reads a ready block as a group to place, which follows the cursor until a click puts it down.
 * @param[in] block  One of GetReadyBlocks().
 * @return  One instance of the block with its definition, which joins the schematic when it is placed, as a pasted
 *          block does; the reason otherwise, which only a broken build can give.
 */
std::expected<PastedGroup, std::string> MakeReadyBlock(const ReadyBlock &block) {
    const auto file =
        std::ranges::find(READY_BLOCK_FILES, block.FileName, &std::pair<std::string_view, std::string_view>::first);
    if (file == READY_BLOCK_FILES.end()) {
        return std::unexpected(std::format("The ready block {} is missing from this build", block.Title));
    }
    return ParseCopiedSchematic(file->second);
}

} // namespace GUI
