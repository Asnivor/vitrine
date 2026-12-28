<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Yamaha YM2610 (OPNB)

Vitrine's timing and state around Aaron Giles' BSD-licensed ymfm (`external/ymfm`, unmodified), as `ym2612` is for its family: four FM channels,
three tones with noise, six channels of samples at 18.5 kHz and one at any rate, the samples from two ROMs.

- Time is the chip's clock from power-on. One sample is 144 clocks, and the tones are averaged to it. The timers are to the clock.
- `interrupt()` is the chip's line; `next_event()` says when a timer can next change it.
- The gains are the machine's: `set_gain()`, one for the tones and one for the rest, which leave the chip separately.

Used by the Neo Geo. Tests: `[ym2610]`.
