<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Fujitsu MB8840 family

Fujitsu's 4-bit microcontrollers of the late 1970s: `Mb8841<Link>`, on which Selchow & Righter's Scrabble Lexor runs.

## Origin

Ported from MAME's `src/devices/cpu/mb88xx/` (BSD-3-Clause, Ernesto Corvi; `licenses/MAME-handhelds-BSD-3-Clause.txt`).

- `mb88xx.h`: the CPU, header-only over the machine's wiring (no virtual calls). `step()` runs one instruction and
  returns its cycles, of six clocks each.
- `mb88xx_disassembler.h`: the mnemonics.

The outputs O get the accumulator and the carry; a chip whose table turns them into something else needs that from the
machine. Guesses of MAME's are the timer's prescaler (32 cycles), the serial port's speed (a bit in each cycle) and the
three cycles that an interrupt takes to begin. The other chips of the family have less memory, and aren't here.

## Tests

`tests/mb88xx_tests.cpp`: arithmetic and flags, jumps and calls, the memory, the ports, the timer, the serial port and
the interrupts.
