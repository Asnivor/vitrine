<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NEC uPD7801

`upd7801.h` is the microcomputer of 1980: registers in pairs with a second set, instructions that skip the next one
when something is so, a working page at V, three ports, a timer of 12 bits, a serial port and five interrupts. The
machine provides the 4K of ROM and 128 bytes of RAM inside it, with the rest of its memory.

Used by the Casio FP-1100 (`cores/fp1100`), whose keyboard, picture, beeper, cassette and printer go through one, and by the
Super Cassette Vision (`cores/scv`). `upd7801_disassembler.h` is for its debugger.

`Upd78c06<Link>` is the uPD78C06 of the Game Pocket Computer (`cores/gamepock`): the same but for its times and its timer, which has 8
bits, a mode register (TMM) and an output pin. What it lacks of the uPD7801's instructions (TABLE, BLOCK, BIT, the second set of registers,
shifts, IN and OUT, and most with a register other than A) isn't refused: they do what a uPD7801 does.

**Ported from** MAME's `src/devices/cpu/upd7810/` (BSD-3-Clause, Juergen Buchmueller): the codes, what they do to the
flags, and their times.

**Different from MAME:** the operations are decoded from an instruction's bits rather than from tables of functions;
the serial port works, by either clock; WAIT is a pin of its own; EI takes effect after the next instruction.

**Not known for sure:** an instruction that is skipped takes as long as one that isn't. Every emulator does this, and no
data sheet was found that says so. The timer counts one for each 8 states.

**Left out:** the timer's output, the hold and the address lines on ports C and E, whose instructions (PEN, PEX, PER)
do nothing; ports B and C take the machine's word for which pins are inputs; an instruction runs as a whole, and its
accesses to memory happen at its start.

**Tests:** `tests/upd7801_tests.cpp`.
