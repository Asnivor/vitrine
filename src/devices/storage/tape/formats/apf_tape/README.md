<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# APF Imagination Machine tapes

`read_apf_tape()` reads the machine's cassette images. `CSAVE` writes one block: the screen's 512 bytes, then memory
from A400h to the end of RAM, then a byte with their sum. On an 8K machine that is 1E00h bytes in all, and 3E00h on
one of 16K. Bits go out highest first, with nothing between bytes: a 1 is a cycle of 1 ms, a 0 one of 0.5 ms. A leader
of ones, some ten seconds long, ends with a single 0.

| File | Contents |
|---|---|
| `.cas`, `.cpf` | the block's bytes |
| `.apt` | a leader of FFh bytes ending in FEh, the block, and leftovers |

A file whose last byte isn't the sum gets one added. A recording goes in as WAV or CSW.

The layout and the timing are from MAME's `src/lib/formats/apf_apt.cpp` (BSD-3-Clause, Robbbert), checked against the
BASIC ROM's routines (8516h, 8549h) and recordings of real tapes. `tests/apf_tape_tests.cpp` checks both.
