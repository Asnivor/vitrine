<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Hector and Interact cassettes (.k7, .cin, .for)

The Micronique Hector's and Interact Family Computer's cassette images: `.k7` (Hector 2HR, 2HR+,
HRX, MX) and `.cin` (the Interact family's, the same format) hold byte blocks, and `.for` holds
Forth screen dumps as 822-byte blocks. The machine's ROM loader reads the image as a pulse-width
signal: a 1 bit is one cycle of 50 samples at 44.1 kHz, a 0 bit 13+13 samples, a synchronising
cycle 38+38 samples, with a long synchronising tone at the start of the tape and a short gap before
each block (150 cycles after a block ending in `FE`, with MAME's off-by-one kept).

Ported from MAME's `src/lib/formats/hect_tap.cpp` (JJ Stacino; BSD-3-Clause,
`licenses/MAME-hector-BSD-3-Clause.txt`). Vitrine turns the waveform into pulse periods in the
shared deck's 3.5 MHz T-state unit, one `TapeBlock` per image block, with bounds checks that
throw `TapeFormatError` on a truncated file. The `.for` format's size must be a multiple of 822.

WAV, CSW and WavPack are read by the shared tape format readers when the core is given those
files; recording writes the Deck's recorded block out as CSW.

## Tests

`tests/hector_tape_tests.cpp`: a two-byte `.k7`/`.cin` becomes a positive pulse train with the
long leader; a truncated block or an unknown extension throws; a `.for` file becomes 822-byte
blocks.
