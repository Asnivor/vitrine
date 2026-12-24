<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Signetics 2650

The processor of the Signetics Instructor 50. `S2650<Link>` is a class template over the machine's bus, an instruction at a
time, three clocks to a processor cycle.

- `s2650.h`: the CPU. What each instruction does, its flags and its time come from MAME's
  `src/devices/cpu/s2650/s2650.cpp` (BSD-3-Clause, Juergen Buchmueller), checked against Signetics' *2650
  Microprocessor* manual.
- `s2650_disassembler.*`: Signetics' mnemonics, with the addresses worked out. Vitrine's own.

What differs from MAME, by the manual: RETC takes three processor cycles whether or not it returns; DAR sets the condition
code from the adjusted register; the registers keep their contents through a reset, which clears only the program counter
and the interrupt inhibit bit.

A halted CPU leaves only by an interrupt or a reset. The sense bit is the pin, whatever is written to it.

Tests: `tests/s2650_tests.cpp` (`[s2650]`). The Instructor 50's monitor runs it in that core's tests.
