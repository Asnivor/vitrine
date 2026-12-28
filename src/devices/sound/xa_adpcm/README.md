<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# XA ADPCM

The packed sound of CD-i and CD-ROM XA discs, which plays while the disc is read: 4 or 8 bits for a sample, mono or
stereo, 37.8 or 18.9 kHz ("levels" A, B and C). In the CD-i players, and later in the PlayStation.

- Origin: MAME's decoder in the CD-i's CDIC (`src/mame/philips/cdicdic.cpp`, BSD-3-Clause, @ db241df3f0).
- `decode()` turns a sector's 2304 bytes into samples at 37.8 kHz; at 18.9 kHz there is one in the middle between each
  two.
- The filter that takes the emphasis away is in whole numbers, so that every platform gives the same samples; it is
  within a step or two of MAME's.
- Tests: `tests/xa_adpcm_tests.cpp` (`[xa_adpcm]`).
