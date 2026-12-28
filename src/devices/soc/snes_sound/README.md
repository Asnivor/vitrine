<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Super Nintendo's sound unit

The S-SMP (an SPC700 with three timers, a boot program and four ports in each direction), the S-DSP and their 64K. Ported from ares (`ares/sfc/smp`,
ISC).

- **Time** is in halves of the processor's cycle, by the unit's own clock. `run_to()` ends before the first access that isn't before the given moment, so
  the console and the unit see each other's writes in their true order.
- **Boot program**: Sony's 64 bytes aren't ours to ship. A program of our own takes their place; it follows the same exchange with the console
  and has the same places to come back to (FFC0h, FFC9h). `set_boot_rom()` puts in the real one.
- The test register's two slowest speeds make the processor lose more time than the timers, as in the chip.

Tests: `[snes_sound]`.
