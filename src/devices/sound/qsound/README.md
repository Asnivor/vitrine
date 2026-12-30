<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Vitrine contributors -->

# Capcom QSound (DL-1425)

`QSound`: the chip on Capcom's QSound boards, among them that of Warriors of Fate for the CPS Changer (`cpschanger`). It is an
AT&T DSP16A with a program in its ROM. Ported from MAME's `qsoundhle.cpp` (BSD-3-Clause, superctr and Valley Bell), who
took the program apart and wrote it again: the DSP itself isn't emulated.

- `run_sample()` is one turn of the program, 1248 cycles of the DSP: 24038 Hz from a crystal of 60 MHz.
- Sixteen voices of 8-bit samples with their own rate, loop, volume and place; three of ADPCM at a third of the rate; an
  echo; then for each side a filter of 95 taps on one part and a delay on both.
- The tables for the places, the ADPCM and the filters are the chip's own: `set_rom()` wants `dl-1425.bin`. Without it the
  chip says that it is ready, so that a game goes on, and plays nothing.

Different from the source: sums are made in 64 bits before they are limited, as the DSP's 36-bit accumulators do, and what
runs over in 32 bits does so in a defined way.
