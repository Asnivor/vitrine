<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# SWTPC 6800 and 6809

Core id `swtpc`: Southwest Technical Products' 6800 Computer System, a kit of November 1975. A 6800 on the SS-50 bus,
no front panel, a monitor in ROM that talks to a terminal, and from 1977 floppy disks with FLEX. From 1979 the same
cabinet took the MP-09 board, with a 6809.

## 1. Status

Written 2026-12-26, the 6809 on 2026-12-28. The tests are in `src/cores/swtpc/tests/`, our own ROM in `tests/roms/swtpc/`.

The machine here: the MP-A2 processor board with SWTBUG, 16K to 32K of RAM and 16K more at A000h, an MP-S serial card
with a terminal (the Heath H19 that the Altair and the Heathkits have here), and a disk card with two 5.25-inch drives.

Tried and working:

- **SWTBUG**: its prompt, memory changed with `M`.
- **FLEX 2.0** from `FLEX2-35.DSK`, `6800FLEX.DSK` and `FL2_0SWT.DSK`: the date, `CAT` of both drives.
- **TSC BASIC** from `TSCBASF2.DSK`: a program runs, and `SAVE` puts it on the disk.
- **The 6809** (the `mp09` model): S-BUG 1.8, and FLEX 9 2.8:3 with 56K from `FLEX9-2.83-40.DSK`; its `CAT` of a
  single-density and of a double-density disk.
- **MIKBUG** on the MP-C card (the `model` setting): its prompt, the memory command and the card's echo, at 300 baud.

Open:

- Programs on cassette or paper tape (S-records through the serial line, the AC-30) have no slot.
- The games disks hold BASIC programs; with two drives, FLEX and BASIC must be on one disk to run them from the other.
  `6800BAS.DSK` is not a system disk.
- The disk card's motor timer isn't modelled: the drives turn all the time. The 6800's DC-3 card is
  single density only.
- The MP-T timer and the MP-L printer card are absent. FLEX 9 says "Timer not available" and goes on.
- The 6809 has the one memory size, and neither UniFLEX nor OS-9 has been tried on it.

## 2. Use

- The monitor's prompt is `$`. **D** starts the disk in drive 0; a disk chosen at the start does that by itself.
- FLEX asks for the date as `12,26,79`. Its prompt is `+++`. What is typed while it works is lost.
- Capitals only: the terminal starts with CAPS LOCK down.
- `1.BASIC` starts BASIC from drive 1; `FLEX` in BASIC returns.
- Disks are plain FLEX images (`.dsk`) of 35 or 40 tracks with ten sectors of 256 bytes a side; on the 6809 also with
  eighteen, in double density. Track 0 of those is in single density, as FLEX's driver wants it.

### The 6809

S-BUG's prompt is `>`. **U** starts the disk in drive 0; a disk chosen at the start does that by itself. FLEX 9 asks
`Date (MM,DD,YY)?`. Its disks aren't the 6800's: each FLEX has programs for its own processor.

### MIKBUG

The `model` setting's other choice is the first kits' computer: Motorola's MIKBUG in place of SWTBUG, and the MP-C
serial card in place of the MP-S. MIKBUG has no UART to talk to: it makes each bit on a pin of the card's 6820 and
times it by the card's counter of the 300 baud clock, so the terminal runs at 300 baud (30 characters a second) whatever
its own setting says. Its prompt is `*`. `M` and four digits show a byte: a space and two digits change it, any other
key goes on to the next. `G` runs from the address kept at A048; `L` loads a tape of S-records, `P` punches one, `R`
prints the registers. MIKBUG knows nothing of disks: FLEX wants SWTBUG.

The card passes what arrives straight back to the terminal (the echo), and MIKBUG answers a key before the key's own
stop bit has ended; the terminal's UART takes such a character all the same, and so does the line here
(`cores/shared/bit_serial_line.h`).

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

The 6809's board moves the cards up and has all the memory below them:

| Address | What |
|---|---|
| 0000-DFFF | RAM |
| E004 | the MP-S's 6850: the terminal |
| E014 | the DC-4 disk card's register: bits 0 and 1 the drive, 6 the side, 7 no drive; read, as above |
| E018 | the disk controller, an FD1797. Its side output (bit 1 of a command that reads or writes) chooses the density |
| F800-FFFF | S-BUG |
| FFF0-FFFF, written | the address translation: for each 4K of the processor's addresses, which 4K of memory answers |

The board's 6809 runs at 1 MHz. Memory from FF00 on isn't translated.

**A 6800's boot sector is numbered 0.** SWTBUG reads on from sector 0 of track 0 until a number is missing, so FLEX
numbers the boot sector 0 and the next 2. A plain image doesn't say so: one whose first sector loads the stack pointer
and branches is taken for such a disk, as MAME does.

## 4. Sources

- [MAME's swtpc.cpp](https://github.com/mamedev/mame/blob/master/src/mame/swtpc/swtpc.cpp) and the SS-50 cards'
  `dc5.cpp` (BSD-3-Clause, 68bit), and `swtpc09.cpp` and `swtpc09_m.cpp`, partly ported: see `THIRD-PARTY-NOTICES.md`.
- The DC-4's schematic, and FLEX's own disk driver (`DISK2.0.TXT`), both at deramp.com.
- [Michael Holley's SWTPC pages](https://deramp.com/swtpc.com/) and the
  [FLEX disk images](https://deramp.com/downloads/swtpc/software/FLEX/) kept at deramp.com.
