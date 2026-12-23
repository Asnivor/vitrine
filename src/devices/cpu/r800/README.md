<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# ASCII R800

The MSX turbo R's second processor: a Z80's instructions on a 16-bit ALU at 7.16 MHz, with `MULUB` and `MULUW`.
Written for Vitrine. `step()` runs one instruction and counts its clocks.

**Sources**
- The [MSX Assembly Page](https://map.grauw.nl/resources/z80instr.php)'s table: each instruction's clocks with and
  without the bus's waits, and how those waits come about. The tests hold the core to it.
- ASCII's preliminary R800 User's Manual (1991), as translated there.
- The MSX Wiki's R800 page for the refresh: the processor stops for 4 µs every 30.
- MAME's `r800.cpp` and `z80.lst` (Wilbert Pol, AJR; BSD-3-Clause) for the multiplications' flags. No code is taken.

**How the time is made up**
- A byte from the fast DRAM is a clock, and one more when it is in another 256-byte page than the last. Data always
  opens its page again, and so does the fetch after it: that gives the table's two waits for a read or a write, three
  for both.
- A byte from the machine's own ROM waits 3 clocks. One from a cartridge slot starts on the 3.58 MHz bus's clock and
  waits 4; a port starts there too and waits 6.
- `CALL` and `RST` cost the longer of the table's two figures. Why a `RET` straight after one is a clock quicker isn't
  known.

**Differences from the Z80:** opcodes CB 30 to 37 shift a zero in, as SLA does. Bits 3 and 5 of F are known to differ
too, but not how: here they are the Z80's.

**Not there:** the internal registers behind /CSREG (the 24-bit memory mapper, the DMA channels, the interrupt levels).
The turbo R doesn't bring them out.
