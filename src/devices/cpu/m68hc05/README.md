<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MC68HC05E1

Motorola's HC05 processor (`cpu/m6805/`) as the MC68HC05E1 microcontroller has it: `M68hc05<Link>`. Apple's Egret (`io/egret/`), the
power, clock and Desktop Bus chip of the Macintosh LC and later, is one with Apple's program in it.

- Every HC05 instruction with the flags and cycles of Motorola's *M68HC05 Applications Guide*. An instruction's time
  passes first and then it acts, so everything on the pins happens at its last cycle.
- 368 bytes of RAM at $90, 4352 bytes of ROM at $0F00, the stack in $C0 to $FF.
- Three ports with their direction registers, the timer's overflow flag and interrupt, its counter, and the one-second
  flag and interrupt, which the machine ticks.
- WAIT and STOP both wait for an interrupt with the timers running.

**Ported from** MAME's `src/devices/cpu/m6805/m68hc05e1.cpp` (BSD-3-Clause, R. Belmont) for the registers, the
interrupts and the PLL's speeds, with its correction: Apple's programs set the third speed and are timed for the fourth.
The instructions are written from Motorola's book, and are in `cpu/m6805/m6805_processor.h`, which the 6805 shares.

**Left out:** the interrupt pin (always high), the real-time interrupt, the watchdog and the PLL's effect on the
processor's own speed.

**Tests:** `tests/m68hc05_tests.cpp`.
