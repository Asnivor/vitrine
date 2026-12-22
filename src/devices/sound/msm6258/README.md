<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Oki MSM6258

A 4-bit ADPCM converter. The step table and decoding are from MAME's `src/devices/sound/okim6258.cpp` (Barry Rodewald, BSD-3-Clause);
the timing, byte latch, DMA request and output are Vitrine's.

Differences from MAME, which marks its own version unfinished:

- **The accumulator is 12 bits** and the converter shows the top 10. MAME clamps the accumulator to 10 bits, though the largest step is
  1552, which would clip any loud sound.
- **A data request** stands from the moment a byte is taken until the next is written. MAME's driver uses a timer.
- **Stop holds the output level**; the next start returns it to the middle (*Inside X68000*, p. 294). A machine that lets a stream run dry
  hears the last byte repeated.

Recording gives requests and silence: there is no input. Used by the Sharp X68000.
