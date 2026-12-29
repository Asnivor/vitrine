<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PIC1650 and PIC1655

General Instrument's 8-bit microcontrollers of 1977, which became Microchip's PICs: `Pic165x<Link>`. The games of
`src/cores/pic165x` have one each.

## Origin

Ported from MAME's `src/devices/cpu/pic16c5x/pic16c5x.cpp` (BSD-3-Clause, Tony La Porta;
`licenses/MAME-handhelds-BSD-3-Clause.txt`), of which only the NMOS members are here: no OPTION, TRIS, SLEEP or
watchdog, which came with the CMOS ones.

- `pic165x.h`: the CPU, header-only over the machine's wiring (no virtual calls). `step()` runs one instruction and
  returns its cycles, of four clocks each: 1, or 2 where it jumps or skips.
- `Pic165xModel`: the PIC1650 has four ports; the PIC1655 has four inputs on A, eight outputs on B, and C, with memory
  where D would be. The 1650A and 1655A are the same to a program.
- A pin reads low when the chip or the board holds it low, so an instruction that changes one bit of a port also
  stores what the board does to the others.
- RTCC counts falling edges on its pin, which `rtcc()` passes on. Where a board ties the pin to CLKOUT, `step(true)`
  counts the cycles.
- `pic165x_disassembler.h`: the mnemonics that Microchip kept.

Different from MAME: a reset sets the ports high, as General Instrument's data sheet has it, and the opcodes $010 to
$01F and $050 to $05F, which MAME calls illegal, do what their bits say (nothing, and CLRW).

## Tests

`tests/pic165x_tests.cpp`: arithmetic and its flags, the carry, skips, calls and jumps with their times, FSR, both
kinds of ports, and the counter.
