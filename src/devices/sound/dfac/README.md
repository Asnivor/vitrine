<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple DFAC

The Digitally Filtered Audio Chip of the Macintosh LC, LC II and later: the sound passes through it to the speaker, and a
byte sent over three wires (clock, data, latch) sets the volume in eight steps and whether playback is heard at all.

**Ported from** MAME's `src/mame/apple/dfac.cpp` (BSD-3-Clause, R. Belmont).

**Left out:** the filters and the microphone's converter.

**Tests:** `tests/dfac_tests.cpp`.
