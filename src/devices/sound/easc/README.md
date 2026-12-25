<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Enhanced Apple Sound Chip

`EnhancedSoundChip`: the EASC (343S1063) of the Macintosh Quadra 700, 900 and 950.

- **Two FIFOs** of 1 KB, one a side, played at 44.1 kHz. The older chip's (`sound/asc/`) status bits and interrupts, with
  a mask for each side. There are no wavetables.
- **A rate converter** a side: a 16-bit step, so that 22,254.5 Hz sound needs no help from the processor.
- **A decoder** a side for compressed sound in the manner of a CD-ROM XA: 2, 4 or 8 bits a sample, in blocks of 28, with
  four filters whose coefficients are registers.

The machine calls `tick()` 44,100 times a second and mixes `levels()`; `volume()` is the three bits that go to the
amplifiers on the board.

**Ported from** MAME's `src/devices/sound/asc.cpp` (BSD-3-Clause, R. Belmont and Tim Douglas). An empty FIFO leaves the
output at its last level: that is our own judgement, where MAME plays the old byte that comes next, which makes a loud
click at the end of the start-up chime. Compressed sound does run on through the old bytes.

**Not modelled:** the volume registers for each side, recording, and what the converter puts between the samples (they are
repeated).

**Tests:** `tests/easc_tests.cpp` (`[easc]`).
