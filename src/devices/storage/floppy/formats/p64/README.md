<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# P64

A 1541 disk as flux: the format of VICE's P64 reference implementation by Benjamin 'BeRo' Rosseaux. `p64.{h,cpp}`
read and write it, and turn it into a `GcrDisk` (`floppy/media/gcr_disk.*`) the 1541's head reads, as a G64 would be.

**Ported from:** VICE 3.10's `src/lib/p64/p64.c` and `p64.h` (zlib licence, © 2011-2012 Benjamin Rosseaux;
`licenses/p64-zlib.txt`), rewritten in C++: the range coder, the pulse streams' models, the chunks, and the two
conversions, kept as the reference has them. Its linked lists of pulses became sorted vectors.

**The format:**
- **The header:** "P64-1541", version 0, flags (bit 0 write protected, bit 1 two sides), the size of the chunks
  that follow and their CRC-32.
- **The chunks:** a signature, a size and a CRC-32 each. "HTP" and a half-track number (2 for track 1, to 85; bit 7
  the second side) hold a track; "DONE" ends the image; others are skipped.
- **A track:** the pulse count, the coded size, then the pulses range coded: for each, a flag and (when it changed)
  the delta from the last pulse's place, and a flag and (when it changed) the change of strength. Places are 16 MHz
  ticks on a revolution of 3,200,000 (300 rpm); a strength of $FFFFFFFF is a sure pulse.

**To the 1541's bits** (`load_p64`, the reference's `P64PulseStreamConvertToGCRWithLogic`, as VICE reads a P64
into its GCR tracks): the pulses at or above half strength pass through a model of the drive's read logic. A
16 MHz counter is loaded with the speed zone; each time it reaches 16 a 4-bit counter steps, and every fourth step
gives a bit (1 if a pulse came since). A pulse resets both 40 ticks (2.5 µs) after it. So bits come at the zone's
rate, and the drive's own resynchronising on each pulse is kept: a track whose pulses wander (a long or short
track, a duplicated disk's speed) reads as the 1541 would read it. Each whole track takes its standard zone (VICE's
speed map); a half-track with no pulses stays empty (noise).

**From the 1541's bits** (`to_p64`, `P64PulseStreamConvertFromGCR`): a pulse in the middle of each 1 bit's cell,
the track's bits spread evenly over the revolution. A written disk goes back as a P64 this way (decision 20).

**Not kept:** a pulse's strength below half (a weak bit) is skipped, as VICE's GCR path skips it; the strengths are
kept in `P64Image` for a later flux-level drive.

**Checked against VICE:** a disk written here (`to_p64`) and read by VICE's own `p64.c`, and the other way round,
give the same pulses (see the C64 plan, docs/c64.md).

## Tests

`src/devices/storage/floppy/formats/p64/tests/p64_tests.cpp`: header flags, half-track and side values, a rotation
wrap, duplicate and weak pulses, and damaged input.
`src/devices/storage/floppy/tests/p64_tests.cpp`: pulses (runs of equal spacing, changing strengths, a wrap, a pulse
put twice) written and read back; a damaged image refused; a D64's disk to pulses and back through the read logic
gives every sector, on both sides of a D71's. `src/cores/c64/tests/c64_disk_tests.cpp`: a P64 in a C64's 1541
lists, LOADs, RUNs and is SAVEd to, coming back as a P64.
