<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# S-DSP

The Super Nintendo's voices: eight channels of samples packed to four bits, with a bell over four of them between their steps, envelopes, noise, and an
echo with a filter of eight taps. 32,000 samples a second, each in 32 steps.

- **Where it comes from**: ported from ares (`ares/sfc/dsp`, ISC), which rests on the measurements of blargg and others. A table says which voice is at
  which of its nine stages in a step, and each reads and writes the shared memory there.
- `gaussian_table.h` is ares' formula worked out once, so that it can't differ between computers.
- The memory belongs to the machine; `step()` is one step and says when a sample is done.

**Left out**: the small pulse when the output is muted.

Tests: `[s_dsp]`, in `devices/soc/snes_sound/tests`.
