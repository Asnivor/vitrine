<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# CSG 4171-F011

The Commodore 65's MFM disk controller, with its 512-byte buffer and the 3.5-inch drive's signals.

- **Origin:** Vitrine's own, from Commodore's "C64DX System Specification" (1991), section 2.5 (the F011C). Xemu's was
  read for how the DOS uses it. No code comes from there.
- **Used by:** `src/cores/c65`.

## How it works

It works on the cells of the track under the head (`media/flux_disk.h`), at the disk's speed. Syncs and bytes come out of
them one at a time, a header is compared as it passes, and a sector's data field is laid into the track where the head is.
The buffer is a ring with a pointer for the processor and one for the disk.

- The motor, light and side go to drive 0. Drives 1 to 7, on the expansion port, aren't there: they read as
  being at track 0, by which the C65's ROM knows (it steps the first one in and looks).
- Commands that find nothing end after six turns of the disk with "record not found". With no disk turning, six turns' time.
- "Write track" goes from index to index, with the clock register leaving out the syncs' clocks. The software supplies the CRCs.

**Not modelled:** the algorithm bits (the data separator's choice), the protect code (reads 0) and the "time" command's
precision below 62.5 microseconds.

## Tests

`tests/f011_tests.cpp`: a sector read and written, unbuffered reading, a sector that isn't there, write protection, a track
formatted by its own program, stepping, the two pointers, and what RES and the power leave.
