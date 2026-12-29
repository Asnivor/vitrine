<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# YM7128

Yamaha's "surround processor": a delay of a tenth of a second with nine taps. One goes back in through a filter, the other eight have a level for each
side. Yamaha's [Copera](../../../../docs/pico.md) has two; the AdLib Gold's surround module has one.

- `set_pins()` is the serial port, `step()` one sample in and two out, 23,550 times a second.

Ported from 86Box @ be2200c23e `src/sound/snd_ym7128.c` (GPL-2.0-or-later). There the result is twice as loud; the chip's own levels stop at 1, so
that isn't copied. The chip's digital filter behind the output isn't here.

`tests/ym7128_tests.cpp`: a tap's delay and level, and the sound that comes back.
