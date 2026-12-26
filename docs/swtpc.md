<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# SWTPC 6800

Core id `swtpc`: Southwest Technical Products' 6800 Computer System, a kit of November 1975. A 6800 on the SS-50 bus,
no front panel, a monitor in ROM that talks to a terminal, and from 1977 floppy disks with FLEX.

## 1. Status

Written 2026-12-26. The tests are in `src/cores/swtpc/tests/`, our own ROM in `tests/roms/swtpc/`.

The machine here: the MP-A2 processor board with SWTBUG, 16K to 32K of RAM and 16K more at A000h, an MP-S serial card
with a terminal (the Heath H19 that the Altair and the Heathkits have here), and a disk card with two 5.25-inch drives.

Tried and working:

- **SWTBUG**: its prompt, memory changed with `M`.
- **FLEX 2.0** from `FLEX2-35.DSK`, `6800FLEX.DSK` and `FL2_0SWT.DSK`: the date, `CAT` of both drives.
- **TSC BASIC** from `TSCBASF2.DSK`: a program runs, and `SAVE` puts it on the disk.

Open:

- **MIKBUG**, the first monitor, sends its bits through a PIA by loops of its own. It is not offered.
- **The 6809 machines** (MP-09 with SBUG, FLEX 9) are not written: no FLEX 9 system disk for them was found yet.
- Programs on cassette or paper tape (S-records through the serial line, the AC-30) have no slot.
- The games disks hold BASIC programs; with two drives, FLEX and BASIC must be on one disk to run them from the other.
  `6800BAS.DSK` is not a system disk.
- The disk card's motor timer isn't modelled: the drives turn all the time. Disks are single density only.
- The MP-T timer and the MP-L printer card are absent.

## 2. Use

- The monitor's prompt is `$`. **D** starts the disk in drive 0; a disk chosen at the start does that by itself.
- FLEX asks for the date as `12,26,79`. Its prompt is `+++`. What is typed while it works is lost.
- Capitals only: the terminal starts with CAPS LOCK down.
- `1.BASIC` starts BASIC from drive 1; `FLEX` in BASIC returns.
- Disks are plain FLEX images (`.dsk`) of 35 or 40 tracks with ten sectors of 256 bytes a side.

## 3. Hardware

| Address | What |
|---|---|
| 0000-7FFF | RAM |
| 8000-8FFF | eight port cards of four addresses, repeated wherever A5 is low |
| 8004 | the MP-S's 6850: the terminal |
| 8014 | the disk card's register: bits 0 and 1 the drive, 6 the side; read, bit 7 is DRQ and bit 6 INTRQ |
| 8018 | the disk controller |
| A000-DFFF | RAM; SWTBUG's own is at A000 |
| E000-FFFF | the monitor's 1K, repeated |

The processor's clock is half of the baud rate crystal's 1.8432 MHz.

**A 6800's boot sector is numbered 0.** SWTBUG reads on from sector 0 of track 0 until a number is missing, so FLEX
numbers the boot sector 0 and the next 2. A plain image doesn't say so: one whose first sector loads the stack pointer
and branches is taken for such a disk, as MAME does.

## 4. Sources

- [MAME's swtpc.cpp](https://github.com/mamedev/mame/blob/master/src/mame/swtpc/swtpc.cpp) and the SS-50 cards'
  `dc5.cpp` (BSD-3-Clause, 68bit), partly ported: see `THIRD-PARTY-NOTICES.md`.
- [Michael Holley's SWTPC pages](https://deramp.com/swtpc.com/) and the
  [FLEX disk images](https://deramp.com/downloads/swtpc/software/FLEX/) kept at deramp.com.
