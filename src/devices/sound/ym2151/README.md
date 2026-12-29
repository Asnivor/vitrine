<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Yamaha YM2151 (OPM)

Vitrine's timing and state around Aaron Giles' BSD-licensed ymfm (`external/ymfm`, unmodified), as `ymopn` is for the
OPN family. ymfm's OPM output already includes the YM3012's floating-point rounding.

- Time is the chip's clock from power-on. One sample is 64 clocks. The timers are to the clock.
- BUSY lasts until 64 clocks after a data write, and shows from 8 clocks after it. The 8 is a guess: software shows only
  that the flag isn't there 4 clocks after the write (Akumajou Dracula on the X68030).
- CT1 and CT2 (register 1Bh) are read with `outputs()`; a machine looks at them after each data write.
- The gain is the machine's: `set_gain()`. `set_mono()` is for a board that adds the two sides up (Capcom's CPS-1).
- A machine whose synth runs at another rate than the chip gives the ratio with `set_synth_clock()`.

Used by the Sharp X68000, the Commander X16 and the CPS Changer.
