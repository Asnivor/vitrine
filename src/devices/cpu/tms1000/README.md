<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Texas Instruments TMS1000 family

The four-bit processor with its program and memory on the same chip that most of the electronic games of 1977 to 1982 were made
with. `Tms1000<Link>` is a class template over the machine's pins, an instruction at a time.

| File | |
|---|---|
| `tms1000.h` | the processor: TMS1000, TMS1000C, TMS1100, TMS1200, TMS1370, TMS1400, TMS1670, TMS1700, and the calculator chips TMS0970 and TMS0980 |
| `tms1000_instructions.*` | how the chips differ, their instructions as micro-instructions and wired jobs, a chip's files put together (`Tms1000Program`), the disassembler |

Derived from MAME's `src/devices/cpu/tms1000/` (BSD-3-Clause, Wilbert Pol and hap); see `THIRD-PARTY-NOTICES.md`.

A customer could change the array that turns opcodes into micro-instructions. Every TMS1000 and TMS1100 array that we have (three
kinds each, and that of Tiger's Ditto) does the same for each opcode, so the standard instructions are built in and only the
program and the output array are wanted. The TMS0970 and TMS0980 always read theirs from files.

Not here: the variants with other pins and voltages (the program is the same), the second set of inputs that the TMS1600 and TMS1670 have, the TMS2100 and
the CMOS chips.

Tests: `tests/tms1000_tests.cpp` (`[tms1000]`). The games of `src/cores/tms1000` run it too.
