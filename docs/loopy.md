<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Casio Loopy

Core `loopy`, in `src/cores/loopy/`: Casio's console of October 1995, sold in Japan only and to girls. One model, eleven cartridges, and a printer of
stickers in the case.

## The machine

| Part | Where |
|---|---|
| SH7021 (an SH-1) at 16 MHz with 32K of ROM and 1K of RAM inside | `devices/cpu/sh1` |
| RH-7500: the picture | `devices/video/rh7500` |
| uPD937 with a ROM of 512K: the sound of Casio's small keyboards | `devices/sound/upd937` |
| 512K of dynamic RAM, the board's registers at 0C05D000h, the printer | `loopy.cpp`, `seal_printer.h` |
| Cartridges of 1M to 3M with 8K or 32K of RAM and a battery | `devices/storage/cartridge/loopy` |

A frame is 267970 of the processor's clocks, 59.7 in a second. The frame that the core counts begins in the picture's pause, sixteen lines before the first.

**Accuracy.** What each access takes, when the picture's registers are taken over and how the sound chip works is ported from Gloopy @ a87f853d21, whose
authors measured consoles with test ROMs of their own (`timing-lab`, `video-lab`).

**ROMs.** Casio's two, or Gloopy's replacements for them. Those are in the public domain (CC0) and come with Vitrine, so the Loopy runs without anything of
the user's. With Casio's ROMs in the firmware folder it takes those. The replacement's instruments are its own, so the music sounds different.

**The controller.** The console has one socket. The pad is read by the picture's chip, in the line that the program chooses; a program can also drive the
lines itself, of which only an idle pad's answer is known. The mouse counts its way until the program looks.

**The printer.** The mechanism isn't there. When the program enters the ROM's routine for printing (06D4h, the same in both ROMs), the core takes the picture
that it is asked to print, up to 256 by 224 dots or half of that in dots of twice the size, and reports success at its end. The routine that moves the motor
is skipped. The picture goes to the host as `emu::Printer::printed_picture()`: the GUI writes `userdata/printer/loopy-<date>-<time>-<number>.png`, the CLI's
`--printer seal.png` writes `seal-1.png`, `seal-2.png` and so on. Without "Stickers loaded" the ROM finds the printer empty by itself.

**Cartridges** are taken in either order of their bytes, and a set of MAME's with its chips apart as it is (the zip).

## Checked

- `tests/roms/loopy`: our own ROM in the place of the processor's, and a cartridge of 4K. `[loopy]` starts the eleven dumped cartridges.
- The eleven cartridges by eye: each comes to its title and answers the pad, Magical Shop too.
- Gloopy's two laboratories against the console's values in `TIMING-LAB.md` and `VIDEO-LAB.md`, a line right when both its numbers are within 3% or one unit:
  182 of 202 lines of the first and 221 of 312 of the second. The first's others are mostly the converter's readings and how single accesses are spread.
  Of the second's, most are again how the waits of single accesses are spread within a line, where the console's own ten runs differ too; the rest are
  accesses that the console loses or spoils while the picture is drawn (N2, N3, P1, the S and U groups), which don't happen here.

## Open

- Accesses to the picture's memories that a console loses while it draws, as `VIDEO-LAB.md` has them.
- Wanwan Aijou Monogatari's cartridge has a voice chip of its own, whose ROM isn't dumped. The game runs without its voices.
- Magical Shop's cartridge takes a video signal, to print stickers of what is on the television. There is no signal here.
- The sound chip's demo tune and its rhythms, which no cartridge needs as far as Gloopy's authors know.
- The colours of a printed sticker are those of the screen.
