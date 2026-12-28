<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Philips SCC68070

A 68000 with a UART, an I2C bus, three timers, two DMA channels, a memory manager and a controller for interrupts on
the same chip; the processor of the CD-i players. Ported from MAME (`src/devices/machine/scc68070.cpp`, BSD-3-Clause,
@ db241df3f0).

- `Scc68070` has the registers from 80000000h on and what is behind them. The processor is the machine's own copy of
  Moira (`../../cpu/m68000/`): the machine passes on the addresses whose upper two bits are 10b, sets the interrupt level
  to `level()` and answers the interrupt cycle with `acknowledge()`.
- **Its processor isn't quite a 68000.** Exceptions leave four words on the stack, as a 68010's do, but reading the
  status register is allowed to everyone, and there is no loop mode. A machine takes Moira's 68010 and mends these two;
  see `cores/cdi/`. The frame of a bus error is the 68010's, not the 68070's of 17 words: a program that goes on after
  one takes the frame away without looking.
- **Time** (`cycles.cpp`): the chip needs seven cycles for what a 68000 does in four. The table is MAME's, as rules.
  Where MAME's list has what look like slips (`OR.B Dn` in 4 cycles, `SUB.W` to memory in those of a long word, two
  more for `ADDA.L` of a register, which only the 68000 needs), the rule of the instructions beside it is used. Lines A
  and F take the time of an illegal instruction.
- **DMA**: the device does the transfer, at once; the chip keeps the addresses and tells that it is over.
- **Left out**: the second and third timer's counting, events at the timers' pins, the memory manager's translation,
  and devices on the I2C bus, where nothing answers. No CD-i player with the first board uses them.

Tests: `[scc68070]`.
