<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Wren Executive

Core id `wren`: the portable CP/M computer of 1984 from Transam and Thorn EMI, with an amber screen, two drives and a set of
programs on disk.

## 1. Status

Written 2026-12-28 from MAME's driver (`misc/wren.cpp`, which works since November 2025), and tried with the real ROMs and
eight disks. CP/M Plus starts, lists disks, copies files and
reads them back; the system disk's menu and the Executive Desktop run. The tests are in `src/cores/wren/tests/`, and
`tests/roms/wren` is our own test ROM.

- **Memory:** 64K, or 256K in four banks.
- **Media:** two 5.25-inch drives, 40 tracks, one side, ten sectors of 512 bytes, as `.img` and the flux formats.
- **Controls:** the whole keyboard with its function keys; the paddles' converter reads its middle, as nothing is plugged in.
- **Settings:** the clock's date at power-on, the memory, the monitor (its own amber one, or a colour one on the RGB socket)
  and the volume.
- **Printers:** on the parallel port, and on the serial one (the 68681's channel A). CP/M prints on the parallel one; no
  program that uses the serial one has been tried. The modem and the paddles are left out.

## 2. Loading

| File | What to do |
|---|---|
| A system disk (WRENOS, OS1) | put it in the first drive; its menu comes by itself. `F5` goes to CP/M |
| A program's disk (DESKTOP, PWRITER, PCALC, PFILER) | start the system disk, choose the program in the menu, and change disks when it asks |
| Any other CP/M disk | start the system disk, `F5`, put the disk in the second drive, and type `B:` |

## 3. The disk images

The disk controller's bus is upside down, so a disk's bytes are the inverse of what the processor reads. Images exist in both
ways: WRENOS holds the bytes as they are on the disk, and the others as the processor sees them. The core counts empty
bytes (E5h and 1Ah) in the third track in both readings to tell which one it has, and writes an image back the way it was.

## 4. The hardware

- A Z80 at 6 MHz. A picture has 312 lines of 384 cycles.
- Port 00h chooses the bank: 0 to 3 RAM, 4 the ROM U120, 8 the ROM U105, where it starts. 0xF000 to 0xFFFF is always bank 0's.
- The picture's three memories lie at 4000h (colours), 8000h (codes) and C000h (the characters' shapes), 16K each. A 6845
  makes 80 or 40 columns of 24 lines, or 64 x 16 cells that the ROM draws in dots.
- Ports: 05h drives and motor, 18h the paddles' converter, 1Ah/1Bh the 8279 keyboard chip, 1Ch/1Dh the MC146818 clock,
  1Eh/1Fh the 6845, 20h/21h the AY-3-8912, 28h to 2Bh the WD2791, 30h to 3Fh the 68681.
- Interrupts are vectored (mode 2): keyboard, disk, clock and serial chip each have their own.
- The clock's year counts from 1900. The ROM tests the serial chip by its own loop-back at power-on, and blinks an error number
  with the lamp when a part fails.

## 5. Firmware

Two ROMs of 8K, `wren.u105` and `wren.u120`, both required ([`firmware.md`](firmware.md)).

## Open items

In the issue tracker, under [`core: wren`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+wren%22).
