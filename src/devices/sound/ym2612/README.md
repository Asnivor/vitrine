<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Yamaha YM2612 (OPN2) and YM3438 (OPN2C)

Vitrine's timing and state around Aaron Giles' BSD-licensed ymfm (`external/ymfm`, unmodified), as `ym2151` and `ymopn` are
for their families. The two parts differ in the converter: the YM2612's has a step round zero, the CMOS YM3438's hasn't.

- Time is the chip's clock from power-on. One sample is 144 clocks. The timers are to the clock.
- Channel 6 can play what is written to its converter register.
- The gain is the machine's: `set_gain()`.

Used by the Fujitsu FM Towns (YM3438) and the Mega Drive (both).
