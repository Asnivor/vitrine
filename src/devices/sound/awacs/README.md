<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# AWACS

The sound converter of the Power Macintoshes and the Pippin, with the registers that Apple's input and output chip has for
it: 16-bit stereo at eight rates from 7.35 to 44.1 kHz, a volume of 16 steps for each side, and mute. The samples come from
a channel of `io/dbdma`; the machine asks for a pair each time one is due.

**Ported from** MAME's `src/mame/apple/awacs_macrisc.cpp` (BSD-3-Clause, R. Belmont).

**Left out:** its inputs, to which nothing is connected here, and the headphones' own volume.

**Tests:** `tests/awacs_tests.cpp`.
