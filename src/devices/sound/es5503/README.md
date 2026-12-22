<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Ensoniq 5503 DOC

The Digital Oscillator Chip of the Apple IIGS (and Ensoniq's Mirage and ESQ-1): 32 wavetable oscillators with their
own rate, volume, table and channel, in free-run, one-shot, sync/AM and swap modes, with an interrupt when one ends.

It is served slot by slot, as the chip does: eight clocks an oscillator, then two slots of memory refresh, so the
output's rate is clock / 8 / (oscillators + 2), and what the processor writes takes effect at the oscillator's next
slot. The machine passes slot numbers (`run_to`), and each round's channel levels go to its sink.

**Ported from** MAME's `src/devices/sound/es5503.cpp`, version 3.1 (BSD-3-Clause, R. Belmont), whose mode, interrupt
and halt behaviour follows measurements on an Apple IIGS. Kept from it:

- the highest enabled oscillator is heard three times over;
- a zero sample stops an oscillator, and the data register never shows it;
- the swap and one-shot pairings, and the late rewind of a halted oscillator;
- the analogue volume curve, here a table of integers;
- registers nobody refreshes are lost after 1.5 seconds.

**Left out:** the A/D converter's input (it reads mid-range).

**Tests:** `tests/es5503_tests.cpp`.
