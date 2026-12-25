<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Philips MEA 8000

The speech synthesiser of the BraiLab, the Hungarian HomeLab for blind people. TMPI's boxes for the Thomson, Oric and
Amstrad computers had it too.

A sawtooth, or noise, goes through four filters one after the other. The computer sends the pitch and then frames of four
bytes: each filter's bandwidth, the frequencies of three of them, the loudness, the pitch's change and how long the frame
lasts (8, 16, 32 or 64 ms). Everything glides from one frame's values to the next's. When no frame comes in time the last
one fades out, or repeats if the command register says so. The status byte's top bit is set while a byte is accepted.

The machine calls `sample()` every 60 clocks of the chip: 64 kHz at 3.84 MHz. The filters run at 8 kHz, and the samples
between are on the line from one to the next.

## Where it comes from

Ported from MAME's `src/devices/sound/mea8000.cpp` and `.h` (BSD-3-Clause, Antoine Mine; see
`licenses/MAME-mea8000-BSD-3-Clause.txt`), its version with whole numbers. The differences:

- The noise comes from a fixed sequence, where MAME fills its table from its own random numbers.
- The filters multiply in 64 bits, so that no sound overflows them.
- The request pin is left out: no machine here has it wired. The status byte says the same.

## Tests

`tests/mea8000_tests.cpp`. What a BraiLab says is tested with its core (`src/cores/homelab/tests/`).
