<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Quick Disk

Mitsumi's 2.8" Quick Disk drive, its image formats, and the Z80 SIO interface that Sharp (the MZ-1E14 for the
MZ-700, built into the MZ-800 and MZ-1500) and Radofin (the Aquarius Quick Disk) both built around it.

## The drive

One side of the disk is a single spiral track, recorded in MFM at 101,562.5 bits a second (6.5 MHz / 64) and passed
once in about eight seconds while the motor runs. There are no sectors and no seeking: the head starts at the
outside when the motor starts and follows the spiral in, and the drive reports ready while the head is inside the
recording window. Turning the motor off parks the head back at the start.

## The images

The drive holds the spiral as the data bits the interface's data separator recovers, in recording order (each
character least significant bit first, as the SIO shifts it). It reads three formats:

- **`.qd`**, FlashFloppy's (Keir Fraser, `src/image/qd.c`, public domain under the Unlicense): the raw MFM cells of
  the whole spiral, least significant bit first, a 1 a flux reversal, 4.917 us apart; "QD" at offset 3; at 512 the
  track's byte offset and length and the recording window's start and end (bytes of cells). The data cell of each
  pair is found by which phase breaks the MFM clock rule least. Writes back as `.qd`, its header kept.
- **`.qdf`** ("-QD format-" and five &FF, then 81,920 bytes): the recording window's data bytes, as Sharp MZ
  emulators and TOSEC keep them. Writes back as `.qdf`.
- **`.mzq`**, Unicard's: the blocks alone (`00 16 16 A5`, the block, the text "CRC"). They're rebuilt into a spiral
  the way the MZ's ROM records one (TOSEC's `.qdf` images show it): a gap of zeros, eight &16 sync characters, the
  &A5 mark and block, its CRC, six &16, the gap to the next (2,800 bytes, or less where there are too many blocks
  for that). Writes back as `.qdf`.

`blank_quick_disk()` rebuilds FlashFloppy's `Blank.qd` (a track of &11 bytes: alternating data bits) for a new disk
the machine formats itself.

The block CRC is CRC-16 (x^16 + x^15 + x^2 + 1) from zero, least significant bit first, over the mark and the block,
sent low byte first: checked against every block of TOSEC's MZ-800 images.

## The interface

A Z80 SIO ([`devices/io/z80sio`](../../../io/z80sio)) whose channel A carries the data and whose modem lines carry the
drive's, as Bernd Krueger-Knauber's disassembly of the MZ-1E14 documents and AQ-DOS's code confirms:

| SIO | Drive |
|---|---|
| RxD A, RxC A | read data and the recovered clock |
| TxD A (TxC A at 6.5 MHz / 64) | write data |
| RTS A | write gate |
| CTS A | write protect (active: writable) |
| DCD A | disk in |
| DCD B | ready (MZ: HOME) |
| DTR B | motor on |

Its four ports from the base are channel A data, channel B data, channel A control, channel B control: &F4-&F7 on the
MZ-1E14, &E4-&E7 (drive 1) and &E8-&EB (drive 2) on the Aquarius. The two machines differ only in their sync
characters (the MZ uses &16 &16, AQ-DOS &55 &7E) and their block marks (&A5 and &AA).

The host calls `advance()` with its CPU cycle count before each access and at the end of each frame; the timing is an
exact integer fraction of the CPU clock.

## Tests

`tests/quickdisk_tests.cpp` (`[quickdisk]`): the CRC against a real block; the blank disk and a `.qd` round trip;
`.qdf` round trip; the drive's window and writes; and, with local media, TOSEC's MZ-800 `.qdf` and Unicard's `.mzq`
read through the SIO exactly as the MZ-1E14's ROM reads them, every block's CRC good.

## Not built

The drive's mechanical timings beyond the window (spin-up, the head's return), a second side (an image is one side),
and the MZ-800/1500's own wiring (its Quick Disk is the same circuit, at different ports).
