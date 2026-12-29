<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# NEC PC-FX

Core `pcfx`, in `src/cores/pcfx/`: the console that NEC sold in Japan from 23 December 1994, made with Hudson's chips. One model.

## The machine

| Part | Where |
|---|---|
| V810 at 21.477272 MHz with 2M | `devices/cpu/v810`, `pcfx.cpp` |
| HuC6261: the lines, the colours, seven layers over each other | `devices/video/huc6261` |
| two HuC6270 with 128K each: tiles and sprites, as the SuperGrafx has them | `devices/video/huc6270` |
| HuC6272 "King" with 1M: four layers, the SCSI bus, samples, packed pictures | `devices/video/huc6272` |
| HuC6271 "Rainbow": unpacks the pictures | `devices/video/huc6271` |
| HuC6230 "SoundBox" | `devices/sound/huc6230` |
| the CD drive | `devices/storage/scsi/nec_cd_fx` |
| interrupts, the timer, the sockets | `ports.h` |

A line is 1365 clocks and a picture 262 or 263 lines. The processor's map is at the head of `pcfx.cpp`.

**Origin.** Ported from MAME @ db241df3f0 (BSD-3-Clause), whose driver is marked as not working; each chip's README names its file. The time that a
pad takes to answer, 1536 clocks, is a fact from beetle-pcfx-libretro @ c1650bad5f. No code of it is used, and its files without a licence
header weren't read. Nor was the core for MiSTer, which is GPL-2.0-only.

**BIOS.** One of two, needed: `docs/firmware.md`. The core takes a file of any power of two up to 1M, which is how the test ROM stands in for it.

**Discs** are cue sheets with their files, ISOs and CHDs. The BIOS shows its own screen first and starts the disc from there.

**Saved games.** 32K in the console, and 128K more on an FX-BMP card, which is a setting. Both are kept by Vitrine for the console, for all games
together, as the real one does.

**Pads** have two switches (Mode 1 and Mode 2) that stay where they are put; pressing the button turns them over.

## Checked

- `tests/roms/pcfx`: our own BIOS stand-in and a disc: memories, interrupts, both HuC6270s, the four layers, packed pictures, the drive, the
  transfer, samples, subcode, both pads; without a disc the narrower dots, 262 lines and a mouse.
- `[pcfx]`: the interrupt levels, the timer, the sockets, a state's replay, and three local discs.

- Thirteen discs, a look at each on 29 December 2026: Battle Heat, Boundary Gate, Zeroigar, Farland Story, Der Langrisser, Lunatic Dawn, Miraculum,
  Return to Zork, Shanghai, Sparkling Feather, Super Power League and Team Innocent reach their titles or go into the game. Same Game FX says that it
  needs an adapter, as it is for the PC-FXGA.

## Open

- Chip-chan Kick! can be played, but its title screen is split in the wrong places, and there are lines of noise where the
  menus split the picture.

- What the processor waits for the picture's memories, and the drive's seek times, which are a guess.
- The smoothing of a packed picture's colours, and moving it against the sync.
- The PC-FXGA, the card for PCs, with its 3D chip HuC6273.
- A multitap: none is known to have been sold.
