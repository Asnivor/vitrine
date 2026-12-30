<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# PolyMorphic's disk controller

The Poly-8813's own (1977): up to three 5.25-inch drives of one side, 35 tracks and ten hard sectors of 256 bytes, in FM.

- An 8255 has the drives. Port A chooses one (1 to 3). Port B is strobed by every sector's hole and then holds the
  sector's number (bits 0-3), track 0 (bit 4) and the protected notch (bit 5); the strobe asks for an interrupt until
  port B is read. On port C are the motors (bit 3), write (4), read (5), step inwards (6) and the step itself (7); the
  program sets and clears them one at a time.
- An MC6852, a synchronous serial chip, has the bytes: a control register that says which of its registers the data
  port writes, two sync bytes that it finds by itself, and three bytes of buffer each way. It is worked here two bytes
  at a time, as the ROM does.
- **Reading and writing begin at the hole after they are asked for**, and end at the next one. The ROM asks for a write
  in the sector before, and waits for the chip to have room: that room comes with the hole.
- A sector is ten zeros, E6 E6, its number with bit 7 set, the track, 256 bytes, and the complement of the bytes' sum
  taken as words. 312 bytes pass between two holes, 20 ms.
- `PolyMiniDisk` has nothing to run but the holes: `next_hole()` says when, and every other answer is worked out from
  the time of the question.
- `read_pm` and `write_pm`: a `.pm` image, Bob Bybee's emulator's, is the sectors' 256 bytes in order. It may stop
  after the last sector in use. That emulator has disks of up to 1,000 sectors, which the real drive hasn't: they are
  refused.

Not there: the controllers for double density, two sides and 8-inch drives that PolyMorphic sold later.

Written from what the machine's own ROM does (disassembled) and the MC6852's and 8255's data sheets; the image's layout
and the directory from PolyMorphic's *System Programmer's Guide*. No code was taken.

Tests: `tests/poly_mini_tests.cpp`, tag `[poly_mini]`.
