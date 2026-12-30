<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# SC-01-A

Votrax's voice of 1980: it is given phonemes, 64 of them, and moves from one to the next. Tiger's [K-2-8 of 1981](../../../../docs/k28o.md)
has one, as had several arcade machines.

- `sc01a.h`, `sc01a.cpp`: `write()` is the strobe with a phoneme on the pins, `request()` the A/R pin, `run()` its clock, `sample()` the output,
  which changes every 18 clocks.
- The 64 phonemes are in the chip's ROM of 512 bytes, which a machine declares as firmware.

## Origin

Ported from MAME @ db241df3f0 `src/devices/sound/votrax.cpp` and `votrax.h` (BSD-3-Clause, Olivier Galibert;
`licenses/MAME-consoles-BSD-3-Clause.txt`). The logic and the areas of the capacitors were read from the die. MAME's file explains how the filters
are worked out, and three places where it follows recordings instead: the last filter's 4 kHz, the closure's delay and the noise's way.

The filters differ in their arithmetic. MAME counts in `double`. Here every setting's factors are worked out once, rounded to 28 bits behind the
point, and the sound counts in whole numbers with 24: the state is the same on every system.

## Not here

The first SC-01 (without the A), whose ROM has other phonemes; it needs only that ROM. The clock's changes while it speaks.

## Tests

`tests/sc01a_tests.cpp`, with sounds of our own: a phoneme's length, a strobe that comes early, buzz, hiss and silence.
