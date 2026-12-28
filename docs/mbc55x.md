<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sanyo MBC-550 and MBC-555

Core id `mbc55x`: Sanyo's cheap 8088 computers of 1983, which run their own MS-DOS and few of IBM's programs. The picture
is all dots, there is no text screen, and the processor does every byte of a disk itself.

## 1. Status

Written 2026-12-26. The tests are in `src/cores/mbc55x/tests/`, our own ROM in `tests/roms/mbc55x/`.

| Model | Drives |
|---|---|
| MBC-550 | one, 160K |
| MBC-555 | two, 160K |
| MBC-555-2 (the default) | two, 360K |
| MBC-555-3 | two, 720K |

Tried and working:

- **MS-DOS** 1.25 and 2.11: DIR, CHKDSK, COPY, FORMAT, and printing with Ctrl+P.
- **Sanyo BASIC** 1.1, 1.31 and 1.33.
- **Programs:** WordStar 3.30 (its menu), CalcStar 1.47a, Easy-Draw and Picasso (their first screens), Slideshow 002.
- **Games:** Zork I, Galactic Empire, Cash Man, Demon Seed, Time Bandit 1.1.

Open:

- The dumps of Time Bandit, Major Motion and Mudpies marked `[cp]` are DOS programs, to be run from drive B under Sanyo's
  DOS. They load, and stop at their protection: it wants track 1, of which TeleDisk kept only pieces (three sectors, two
  of them with bad checksums). Other sectors of these dumps are damaged or missing too.
- The CGA board is not built. "Video Board Boot Disk" wants it.
- The serial card and the 8087 are not built either.
- No software for the MBC-555-3's 720K drives was found. A 360K disk starts in them.
- The keyboard's own program is known only from a bad dump. The codes here are MAME's, and those of the GRAPH key were
  read off the pictures in the user's guide.
- The sound was measured, not listened to.

## 2. Use

- A disk starts by itself. DOS asks for the date and the time: press Enter twice.
- In BASIC, a program's name on the command line wants a quote before it: `BASIC "DEMO`.
- DOS reads its disks with interrupts off and keeps seven keys, so keys typed while it loads are lost. So they were.
- PF1 to PF5 are F1 to F5, and GRAPH is the left Alt.
- Cash Man: PF2 chooses the sailor, who listens to the keypad. The sheik listens to the joystick.

**Memory** stops at 256K, as on Sanyo's board. Sanyo's DOS has a part for more that was never finished: it tells MS-DOS
that there is one paragraph, and all three versions crash.

## 3. Hardware

The 8088 runs at 14.31818 / 4 MHz and never waits. The 8K ROM is at FC000h and again at FE000h.

| Ports | Chip |
|---|---|
| 00, 02 | 8259: IRQ 0 and 1 the timer, 3 the keyboard, 5 the floppy disks |
| 08 to 0E | WD1793 |
| 10 | the green plane's page |
| 18 to 1E | 8255: the joysticks, the printer's data, and the drives with the printer's lines |
| 20 to 26 | 8253 |
| 28, 2A | the serial card (absent) |
| 30, 32 | 6845 |
| 38, 3A | 8251: the keyboard in, the loudspeaker out |

- **Picture.** Red is at F0000h and blue at F4000h. Green is in the main memory, in the upper 16K of one of eight 32K
  pieces. The 6845 has 80 cells of a byte across and 50 rows of four lines down; a cell's four lines are four bytes in a row.
  A frame is 904 dots by 264 lines, 60 a second.
- **The monochrome socket** makes red blink and everything without blue dimmer, if its two switches say so.
- **Keyboard.** 1200 baud with even parity. CTRL is said by the wrong parity. The codes were compared with John Elliott's
  list (seasip.info/VintagePC/sanyo.html, 28 December 2026): they agree, but for his 01, End, which no key sends here. The
  keypad's 1 sends 0A, as in MAME; what the real one sends isn't known.
- **Loudspeaker.** It hangs on the 8251's sending line: a program sends bytes, and their bits are the sound.
- **Joysticks.** Bit 7 of the printer's port starts four timers, which the program watches until they end.
- **Floppy disks.** There is no DMA. FORMAT's program waits for a command to be under way *before* the controller asks for
  its first byte, so the controller keeps the real one's times (`paced_reads`, `paced_writes`).

Where this differs from MAME, it follows Sanyo's own drawing: the green plane's place in pages 4 to 7, the monochrome
socket, and the motor's delay of 1.68 seconds.

## 4. Sources

- [SAMS' drawings of the MBC-55x](https://archive.org/details/sams-computerfacts-sanyo-mbc-55x-schematics-only)
- [Sanyo's user's guide, November 1983](https://archive.org/details/SanyoMBC550SeriesUsersGuideNovember1983)
- [MAME's `mbc55x.cpp`](https://github.com/mamedev/mame/blob/master/src/mame/sanyo/mbc55x.cpp)
- [Disks](https://archive.org/details/mbc-550-software-disks), and
  [Time Bandit 1.1](https://archive.org/details/time-bandit-1.1-for-sanyo-mbc-55x)

The ROM, `mbc55x.rom-1.20`, is Sanyo's and isn't shipped.
