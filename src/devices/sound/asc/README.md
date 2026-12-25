<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Apple Sound Chip

The ASC (344S0063) of the Macintosh II, IIx, IIcx, IIci and SE/30, and the reduced one inside the Macintosh LC's V8.

- **FIFO mode:** two 1 KB queues of unsigned 8-bit samples, one per side (or one for both), each sample taken in turn.
  An interrupt comes as a queue falls below half and as it fills. Reading the status clears the interrupt and, on the
  chip itself, the status.
- **Wavetable mode:** four waveforms of 512 bytes, each with a 9.15 fixed-point phase and increment, added together.
- **The V8's:** version `$E8`, one queue and no wavetables; its status always tells how the queue stands, and holds the
  interrupt while it is below half.

The machine calls `tick()` once per sample (15.6672 MHz / 704 = 22,254.5 Hz) and mixes `levels()`; `volume()` is the
three bits that go to the amplifiers on the board.

**Ported from** MAME's `src/devices/sound/asc.cpp` (BSD-3-Clause, R. Belmont and Tim Douglas), whose status and
interrupt behaviour follows Apple's ASCTester on a IIci and an LC. Two differences, both from its register comments:
writes to the mode register empty the queues when the mode changes, and bit 7 of the FIFO mode register empties them. A
third is our own judgement: an empty queue leaves the output at its last level, where MAME plays the old byte that comes
next, a click after each sound.

**Not modelled:** the clock rate register's 22,050 and 44,100 Hz, and the later chips (Sonora, IOSB; the EASC is in `sound/easc/`).

**Tests:** `tests/asc_tests.cpp`.
