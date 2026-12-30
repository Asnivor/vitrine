<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Pyldin-601 (`pyldin`)

**Status:** both models start UniDOS from the ROM disk and from floppies, run UniBASIC and the games disk's programs,
and write to their disks. Not there: a printer, the serial and parallel ports, a cassette, the 601A's 40-column mode.

The Пълдин 601 (1988) was Bulgaria's school and home computer, built round the CM601, a copy of the 6800. Its system
is UniDOS, which looks and behaves like MS-DOS 2 (drives, directories, `DIR`, `COPY`, `.CMD` programs, FAT disks), with
UniBASIC and a Pascal that compiles to "Ycode".

| Model | Processor | Picture |
|---|---|---|
| Pyldin-601 | CM601 at 1 MHz | 40 columns by 25, or 320 by 200 dots |
| Pyldin-601A | CM601 at 2 MHz | 80 columns by 25, or 640 by 200 dots |

## The machine

| Address | |
|---|---|
| 0000-BFFF | RAM |
| C000-DFFF | RAM, or 8K of a ROM disk chip |
| E000-E5FF, E700-EFFF | RAM |
| E600-E6FF | the ports (below) |
| F000-FFFF | the BIOS; writes go to the RAM beneath, which holds the text on the screen |

| Port | |
|---|---|
| E600, E601 | the 6845 (CM607); E604 and E605 too |
| E628 | the code of the key that the scan found, read once |
| E629 | the picture's mode: bit 5 chooses dots, read from memory at eight times the 6845's address |
| E62A | read: the keys' scan (bit 7 changes with each one found); write: the lamps |
| E62B | read: bit 7, a 50 Hz field has gone by; write: bit 3, the speaker |
| E680-E683 | the 512K RAM disk: its 64K page, two bytes of address, and the data, which moves on by itself |
| E6C0 | the drives: bit 0 low resets the uPD765, bit 1 its terminal count, bit 2 the drive, bit 3 the motor |
| E6D0, E6D1 | the uPD765 |
| E6F0 | the ROM disk: bit 3 puts a chip's page at C000, bits 4 to 6 choose the chip, bits 0 to 2 its 8K page |

The interrupt comes with each field and is held until the processor takes it.

**The keys** go through a 2K ROM. Its address is made of Shift and Ctrl, the line of the first key found, and a bit for
each of the five rows with nothing pressed; its byte is the code the BIOS gets. So the ROM, not the BIOS, decides what
Shift, Ctrl and the Cyrillic keys give.

**The picture** is drawn as the 6845 counts: 320 dots across on the 601 and 640 on the 601A, 200 lines, with no border.
The 601's characters are looked up with their code turned one bit to the left, and its cursor is drawn two characters
before the 6845's own (as MAME found). The monitor is taken to be a green one.

**The disks** are 720K, 80 tracks, two sides, nine sectors of 512 bytes (`.img`, also `.dsk`, `.imd`, `.td0`). UniDOS's
drive A is the one that the controller calls 1 and B its 0; the first slot is A.

## Using it

With no disk, UniDOS starts from the ROM disk and asks for the date and the time: Return twice gives `C:\>`. `DIR`
lists the ROM disk; `BASIC` starts UniBASIC (`SYSTEM` leaves it). With a system disk in the first drive it starts from
there and ends at `A:\>`. A disk that isn't a system disk is read from the ROM disk's prompt: `A:`, `DIR`, and a
program's name to run it. Lat/Cyr is the host's Alt.

## Firmware

| Id | |
|---|---|
| `pyldin.bios`, `pyldin.video` | the 601's BIOS (4K) and characters (2K) |
| `pyldin.bios_a`, `pyldin.video_a` | the 601A's BIOS and characters (4K) |
| `pyldin.keyboard` | the keys' ROM (2K), the same in both |
| `pyldin.rom0` to `pyldin.rom4` | the ROM disk's chips; without them the machine wants a system floppy |

## Tests

- `src/cores/pyldin/tests/pyldin_tests.cpp`: with the real ROMs and MAME's software list disks (local): UniDOS from the
  ROM disk and from a floppy, UniBASIC's arithmetic, a floppy's directory and a file copied to it, the 601A's columns.
- `tests/roms/pyldin/`: our own BIOS, characters and key table; it reports the RAM, the paging, the RAM disk, the
  controller's status, the field interrupt and the keys' codes.

## Sources

MAME's `src/mame/pyldin/pyl601.cpp` (BSD-3-Clause) for the memory map, the ports and the keys' wiring; the software
list `pyl601` for the disks.

## Open items

In the issue tracker, under [`core: pyldin`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+pyldin%22).
