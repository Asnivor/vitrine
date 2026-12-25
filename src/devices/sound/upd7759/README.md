<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# NEC uPD7759

A speech chip that plays 4-bit ADPCM, from up to 128K of its own ROM or a byte at a time from the computer. The Sega AI
Computer has one.

- **Origin:** MAME's `src/devices/sound/upd7759.cpp` (BSD-3-Clause): the chip's states with the clocks that each takes,
  and the ADPCM tables. Vitrine's runs in the machine's own time, makes a step in the synth for each sample, and has one
  state machine for both modes where MAME drives the slave's from a timer.
- **The /DRQ pulse** is reported when it ends, which is when MAME's Sega AI has its interrupt.
- **Not known:** MAME's own comments call several of the lengths guesses (36 clocks after a header), and nobody has
  measured the converter's range; the sum of the steps isn't limited here either.
