<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# CSG 4510 (65CE02)

The Commodore 65's processor: the CSG 4502, which is a 65CE02, and the memory mapper that the 4510 adds. `csg4510.h` runs one instruction a `step()` and makes every bus cycle through a link supplied by the machine (a template parameter, so no virtual calls). `csg4510_disassembler` gives the listing.

**Origin**: our own, from Commodore's "C64DX System Specification" (1991), sections 2.3.5 (the mapper) and 2.3.7 (the processor). The order of the bus cycles inside an instruction was checked with MAME's `om65ce02.lst`, and PHW's byte order with Xemu; no code is taken from either.

What it does:

- the whole instruction set at the specification's cycle counts, with one access a cycle;
- no interrupt after an instruction of one cycle, none between MAP and EOM (NOP), and one straight after CLI;
- at the C64's speed (`cpu_slow()`), the 6502's dead cycles for the 6502's own instructions. The specification says that the video chip takes clocks away to that effect without saying how; where in an instruction they fall is our choice (before the access they delay).

Known gaps:

- The specification gives ROW as two bytes and six cycles. Its operand is a word, so it is three bytes and seven cycles here, as ASW.
- An RMW instruction writes once, as the 65CE02 does: C64 programs that acknowledge the VIC with `INC $D019` fail here as they do on the machine.
- The 6502's undocumented opcodes do not exist on this chip.

Tests: `tests/csg4510_tests.cpp`. Used by [the C65](../../../../docs/c65.md).
