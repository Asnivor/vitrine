<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# PCD3311

Philips's tone generator for telephones, used by the Psion Series 3 to dial and to play tones.

- `pcd3311.h`: the whole chip as its parallel port sees it. `write()` chooses the tones, `tick()` moves them on by one
  clock of the caller's, and `level()` is what comes out.

Which code gives which tone, and the measured frequencies, are from MAME's `src/devices/sound/pcd3311.cpp` (Curt Coder,
BSD-3-Clause). MAME plays them as square waves; the chip makes sine waves of steps, so this does too. How many steps the
chip's are isn't documented; these have 32 to a wave.

Not modelled: the I²C port, which no machine here uses, and the two tones' slightly different loudness.
