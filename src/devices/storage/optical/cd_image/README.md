<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# CD image

A CD as an image, for the CD-based machines to come (the CD32 and CDTV first; docs/research/amiga-expansion.md):

- **Cue sheets** with their `BINARY`, `MOTOROLA` (big-endian audio) or `WAVE` files: `TRACK` types `AUDIO`,
  `MODE1/2048`, `MODE1/2352`, `MODE2/2336` and `MODE2/2352`; `INDEX 00`/`01`, `PREGAP` (a pause the files don't hold)
  and `POSTGAP`. LBA 0 is the first track's INDEX 01.
  `REM SESSION` begins a session: the tracks after it stand as far on as the lead-out, the lead-in and the pause between
  two sessions are long, 11400 sectors after the first and 6900 after a later one. A sheet without such lines, or with
  only the first session named, is read as it always was. If the file holds the gap itself, which `REM LEAD-OUT` before
  the next session shows, nothing is added.
- **ISO** images: one Mode 1 track of 2048-byte sectors.
- **CHD** (MAME's compressed format) through libchdr (`external/libchdr`, BSD-3-Clause): the tracks from its CHT2 (or
  CHTR) metadata, each track's frames one after another (2352 bytes and 96 of subcode, padded to four frames), a
  pregap in the frames when its type starts with V; hunks decoded as they are read, the last one kept; audio
  byte-swapped from the CHD's big-endian.
- **Reading:** a data sector's 2048 user bytes (Mode 1, Mode 2 form 1), or the whole 2352-byte sector. A Mode 1
  sector the image keeps as 2048 bytes is rebuilt whole: the sync, the header (its MSF in BCD), the EDC and the P and Q
  parity of the ECC.
- **The Q subcode** a drive reports (track, index, the times relative to the track and absolute), made from the table
  of contents: the pregap counts down to INDEX 01, and past the end is the lead-out (track 0xAA).

`disc_file.h` is what the tracks are read from: bytes in memory, a file on the disk, a part of either, or silence.
`CdImage::from_cue_streams` takes a cue sheet with such files, as a LaserDisc's image has them inside (`../laserdisc/`).

`cd_bundle.h` makes one medium of a cue sheet and its files, as the cores' CD slots take it, and reads any of these back.

The image has no timing: a drive reads it at its own pace (seek, spin-up, read rate, audio latency), which
belongs to the drive component (docs/research/amiga-expansion.md, "CD drives").

Not yet: CloneCD's `.ccd/.img/.sub` with the R-W subchannels CD+G
needs, the sessions of a CHD.

## Where it comes from

Vitrine's own, written from ECMA-130 (*Data interchange on read-only 120 mm optical data disks*, 2nd edition, 1996):
the sector layout (14), the EDC polynomial (14.3) and the Reed-Solomon product code of Annex A, and the Q channel's
mode 1 (22.3.3). The cue sheet format is CDRWIN's, as commonly documented. Tests (`tests/cd_image_tests.cpp`) check
the EDC by its remainder and the ECC by each P and Q codeword's syndromes, computed apart from the encoder.
