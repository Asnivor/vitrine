<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Files of an Exelmemoire

What is in Exelvision's cartridge of battery-backed memory (`cores/exl100/exelmemoire.h` is the cartridge itself).

- **`.cram`**: the bytes from 8000 on, a program or all of it. The machine starts a program itself if the byte at 8000 is AA
  (or 55: the title picture first). One that begins with a branch (8C) is started from BASIC with `CALL EXEC(32768)`. One that
  begins with neither (TOSEC's *Kamicar*) is what lies behind such a start: it goes to 8010, after `AA 8C 80 10`.
- **`.bkp`**: a file of ExelDOS's `CRAMDISK`, 17,408 bytes. First 512 with ExelDOS's descriptor (`FD 00 0040 0100`: 64 records
  of 256), then the records, the last one first; each is `01 00` and its 256 bytes back to front. The rest isn't used.

The layout was worked out from TOSEC's files: ten games are there in both, and nine of the `.cram` are in their `.bkp` byte for byte
at 8000, *Kamicar* at 8010.
