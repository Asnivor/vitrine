<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Jaguar's RISC processors

`JaguarRisc<Link, kDsp>` in jrisc.h is the processor that the Atari Jaguar has twice: the GPU in Tom (`kDsp` false, 4K of
memory) and the DSP in Jerry (`kDsp` true, 8K). Each has two banks of 32 registers and 64 instructions of 16 bits. The
DSP has sums of 40 bits, additions in a ring and a sixth interrupt instead of the GPU's 64-bit loads, `sat8`, `sat16`,
`sat24` and `pack`.

What the instructions do comes from Atari's "Technical Reference Manual: Tom & Jerry" and, where that is silent, from
MAME @ db241df3f0 `src/devices/cpu/jaguar/jaguar.cpp` (BSD-3-Clause, Aaron Giles).

## Time

One tick of 26.6 MHz an instruction, and what Budfolk's Atari Jaguar Almanac (CC BY 4.0, read on 28 December 2026)
measured on consoles beyond that:

- A result is there two ticks after its instruction, a move's after one, a load's from the chip's own memory after two
  (four with an index). An instruction that wants it sooner waits.
- A late result needs one of the registers' two ports, so an instruction that reads two others in that tick waits one more.
- A divide takes 16 ticks beside the program. Its remainder isn't put right, so it can be short of a divisor. A store with an index doesn't
  wait for a divide's result and stores what the register had before.
- A load from outside holds up the program only where its result is wanted. One access begins at a time.
- The instruction after a jump is always executed.
- What the program writes to its own flags' register reaches the bank and the mask an instruction late.

`run(end)` goes on until the processor's own time is at `end`, and may be a few ticks over. The Link says what an access
outside costs and takes that from the bus. The comment above the class lists its functions.

## Loops that wait

Programs wait for an interrupt or for a word in the chip's own memory in a short loop, the DSP of most games for 65 to 90%
of its instructions. When a round leaves everything as it was, or only adds the same amounts to some registers, `run`
passes over whole rounds until something comes from outside (an interrupt, a write, somebody who looks at the registers).
It then executes the last two, and the state is the one that executing them all would have left, to the clock and the last
note on the scoreboard. While a step hook is set every round is executed. `jrisc_tests.cpp` compares the two.

## Open

- A jump in the place after a jump: here the first one's target counts.
- The chips' faults that the manual only warns about, beyond the two above.
- The debugger's views for these two; the disassembler (`jrisc_disassembler.h`) is there.

Tests: `tests/jrisc_tests.cpp`, and `tests/roms/jaguar/checks.asm`, which compares results on both processors.
