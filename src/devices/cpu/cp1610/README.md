<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# General Instrument CP1610

The 16-bit processor of the Unisonic Champion 2711 and the Mattel Intellivision. `Cp1610<Link>` is a class template over
the machine's bus, an instruction at a time. Addresses are of words.

- `cp1610.h`: the CPU. The instructions, their flags and most times come from MAME's
  `src/devices/cpu/cp1610/cp1610.cpp` (BSD-3-Clause, Frank Palazzolo). Which instructions let an interrupt or a bus
  request in after them comes from BizHawk's `src/BizHawk.Emulation.Cores/CPUs/CP1610` (MIT).
- `cp1610_disassembler.*`: General Instrument's mnemonics. Vitrine's own.

What differs from MAME:

- SETC takes four cycles, as CLRC does, and SARC by two places eight, as every shift by two does. BizHawk has the same.
- HLT stops the processor until a reset. MAME goes on.
- An interrupt takes seven cycles: those of PSHR R7 without its fetch, and the bus phase that brings the address.
- SDBD with R1, R2 or R3 reads the same byte twice, as in BizHawk.

SIN does nothing: neither machine has its pin wired.

Tests: `tests/cp1610_tests.cpp` (`[cp1610]`).
