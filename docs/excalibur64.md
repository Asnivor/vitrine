<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Excalibur 64

Core id `excalibur64`: a kit computer designed and sold in Australia by BGR Computers in 1984. It has a BASIC like the
TRS-80's in ROM and starts CP/M from a disk.

## 1. Status

Written 2026-12-23. The hardware was first tried in a prototype with the machine's own ROM; the tests of the core are in
`src/cores/excalibur64/tests/`.

- **Media:** two disk drives (`.dsk` and raw `.img`: 80 tracks, two sides, five sectors of 1024 bytes); cassettes as
  `.wav` and `.csw`; saving to both.
- **Controls:** all the keys, the four function keys on the PC's keypad. A parallel printer.

Open: the serial interface answers but isn't connected; 8-inch drives; the colours are MAME's reading of the colour PROM,
as the schematic, the PROM and the manual contradict each other.

## 2. Loading

| File | What to do |
|---|---|
| A system disk | put it in the first drive before or after switching on; at `INSERT DISK` it starts by itself |
| A program on a disk | the system disk first, then `B:` and the program's name (`DIR` lists them) |
| A tape | at `INSERT DISK` press Return, at `Memory Size?` Return again; then `CLOAD`, Play, and `RUN` |

The programs for it known today are CP/M programs on disks without a system, so they go in the second drive.

## 3. The hardware

- **CPU:** Z80A at 4 MHz.
- **Memory:** port &70 says what the CPU sees: bit 0 the picture's memory from &2000 to &BFFF, bit 1 RAM everywhere, bit 5
  the second half of the first ROM at &0000. &C000 up is always RAM. Bits 2 and 3 are 80 columns and the second set of
  colours. Port &50 reads them back, with the picture's two sync pulses in bit 4.
- **Picture:** a 6845 at 1 MHz (40 columns) or 2 MHz (80). Each cell has a character, an attribute (four bits of ink,
  three of paper, and whether the character is a defined one) and the number of its set. There are six sets of 256
  characters of 8 x 16 in RAM, enough for a whole picture. 25 rows of 12 lines and 12 more make 312, 50.08 Hz.
- **Sound:** an 8253, counter 0 at 1 MHz. The schematic says 2 MHz, which gives notes an octave too high (MAME).
- **Disks:** a WD2793 whose bytes go through a Z80 DMA; port &E4 the drive, the side and the motors, which run on for 3.6
  seconds; &E8 reads whether they do.
- **Keyboard:** port B of the 8255 picks lines (low), port &00 reads them. CAP LOCK stays down until it is pressed again.
- **Tape:** out on bit 7 of port C, in on bit 3. **Printer:** port A, its strobe on bit 4 of port C.

**The byte at &9FFF.** The ROM reads it with the picture's memory in and starts again from nothing unless it is &FE. MAME
calls it a protection and changes the ROM; here the ROM stays as it is and the byte reads &FE. What the real circuit does
there isn't known. MAME also changes the ROM where it clears the screen (it leaves the last byte of the attributes);
Vitrine doesn't.

## 4. Compatibility

BASIC 1.1; CP/M 2.2 with BIOS 2.0 (`DIR`, `PIP`); Cross Chase of 2020 and of 2021.

## 5. Sources

MAME's `src/mame/homebrew/excali64.cpp` (BSD-3-Clause, Robbbert); the machine's ROM and CP/M; a photograph of the machine
for the keyboard.
