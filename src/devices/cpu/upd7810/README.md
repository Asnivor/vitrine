<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# NEC uPD7810 family: the uPD78C11

`upd7810.h` is the uPD78C11, of the microcomputers that NEC called 87AD: the [uPD7801](../upd7801/README.md)'s way of skipping instructions, with other
codes for many of them, a sixteen bit accumulator EA with its own arithmetic, multiplication and division, five ports, two timers of 8 bits that can turn a
pin, and an event counter with two more pins. The machine provides the 4K of ROM and 256 bytes of RAM inside it, with the rest of its memory.

Used by Hartung's Game Master (`cores/gamemaster`). `upd7810_disassembler.h` is for its debugger.

**Ported from** MAME's `src/devices/cpu/upd7810/` at db241df3f0 (BSD-3-Clause, Juergen Buchmueller): the codes, what they do, their times, the timers.

**Different from MAME:**
- the operations are decoded from an instruction's bits;
- a timer turns its pin at the right state within an instruction;
- the half carry of an addition with a carry counts that carry;
- STOP stands still until /NMI, as NEC's manual has it, where MAME goes on with the timers;
- the uPD7807's instructions EXR and the like aren't here.

**Left out:** the serial port, the analogue inputs, and the pins TI and CI as clocks: those clocks stand still, and the registers read as nought. An instruction
runs as a whole.

**Tests:** `tests/upd7810_tests.cpp`.
