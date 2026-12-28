<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Neo Geo CD

SNK's Neo Geo with a CD drive in place of the cartridges, core id `neogeocd`: the front loader and the top loader of 1994 and the CDZ of 1995. The
picture, the sound and the controllers are the Neo Geo's ([`neogeo.md`](neogeo.md)); this page is about the rest.

## What it is

A game is loaded from the disc into RAM: 2M for the 68000, 4M for the sprites, 1M for the samples, 128K for the characters, 64K for the Z80, which
has no ROM at all. The console's own ROM of 512K has the loader, and the games call it for each stage.

- **The window** at E00000h shows one of the four RAMs behind the video and sound chips, a megabyte at a time. A program asks for one before it writes to
  it, and gives it back. While it has the sprites', there are none in the picture; while it has the Z80's, that stands.
- **The DMA** does what nine words tell it, a program of its own. How those work isn't known. The three ROMs hold eleven of them, which are known here by
  their first word: a copy, a copy with each byte in a word of its own, the same two from the disc's decoder, a fill, and two that write addresses.
  The 68000 waits meanwhile: 16 cycles a word (1.5M in a second, measured on a front loader), 8 on the CDZ (a guess).
- **The drive** talks with the console in nibbles, ten in and ten out, by an interrupt: 75 times in a second while it plays, 64.65 when it stands, and 150 on
  the CDZ as it reads data. It is of the kind of the Mega-CD's, with some more commands and another sum.
- **The decoder** is an LC8951 (`src/devices/storage/optical/lc8951`), with an interrupt of its own.
- **Interrupts**: the drive and the decoder on level 2, the video chip's timer on 3 and the blank on 1, each with a vector of its own. One that a mask keeps
  out as it comes is lost. The start's interrupt of the Neo Geo isn't there.
- **The watchdog** resets the console after 0.135 seconds without a write to 300001h, once it is switched on.
- **8K of RAM with a battery** keep the scores.

## The discs' two tricks

- Track 1 has an index for each four seconds. The ROM compares what the drive says with the time while it loads, and counts. No image keeps them, so
  the drive says them for every disc.
- One byte is wrong on the disc on purpose in a sector with SNK's copyright, and a console's decoder puts it right by the sector's ECC. The decoder
  does the same here, for one byte in each vector, when it is asked to. An image made from a drive's corrected sectors has it right already.

## Times that were measured

From neocd_libretro's comments: the clock of 12.084 MHz and 59.598 blanks a second, the drive's 64.6466 interrupts a second, the watchdog, the DMA, and
the interrupts' levels.

## Open

- The DMA's words as a program, its speed on the CDZ, and the 68000's waits.
- Bus errors in the holes of the map: they read as whatever was on the bus.
- The drive's time for a seek, which is the Mega-CD's, and for the tray.
- The answer to the CDZ's question about the disc: 2 here, which most discs want. Twinkle Star Sprites is said to want 15.
- The two consoles' link, and the memory card, which this console doesn't have.
- A disc's subcode with graphics.

## Checked

- `tests/roms/neogeocd`: a ROM and a disc of our own, a track of data with a wrong byte and one of sound: the memories, the window, the DMA, the watchdog, the
  interrupts, the drive's answers, the decoder, the sound of both kinds, the controllers.
- `[neogeocd]`: the drive by itself, and discs with the real ROMs (local).

## Sources

- neocd_libretro @ b1e04c738c (LGPL-3.0): the registers, the DMA's words, the drive's commands, the times.
- MAME @ db241df3f0 `src/mame/snk/neogeo.cpp` (BSD-3-Clause), for what it shares with the Neo Geo. Its Neo Geo CD wasn't used.
- The Neo Geo Development Wiki, for the map and the decoder's registers.
- The three ROMs, for what they ask the drive and what they do with the answers.
