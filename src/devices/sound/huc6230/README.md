<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# HuC6230 "SoundBox"

The PC-FX's sound chip: the six wave voices of the HuC6280 (`huc6280_psg`, with a gain of its own here), two voices of 4-bit ADPCM that the
HuC6272 feeds twice a line, and the disc's sound with a volume that glides to its new value.

Ported from MAME @ db241df3f0 `src/devices/sound/huc6230.cpp` (cam900, BSD-3-Clause).

Volumes go down by 1.5 dB a step. How loud the three parts are against each other isn't measured. Tests: `[huc6230]`.
