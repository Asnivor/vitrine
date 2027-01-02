<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Atari Jaguar (`jaguar`)

Atari's last console, sold from November 1993 in America and from 1994 in Europe. Two chips, Tom and Jerry, hold a RISC processor each; a 68000 starts
them.

## The models

| Model | Clock | Pictures a second |
|---|---|---|
| America (NTSC) | 26.590906 MHz | 60 |
| Europe (PAL) | 26.593900 MHz | 50 |
| with the Jaguar CD, America or Europe | the same | the same |

A cartridge runs in both, and can ask which it is in.

## Using it

- **The controller**: the cross, A, B and C, Option and Pause, and a pad of twelve keys. A gamepad has the cross, the three buttons, Option on Start, Pause
  on Back, 0 on Y, and Star and Hash on the shoulders. On the keyboard the digits are the digits. There are two controllers.
  The settings `port1` and `port2` plug in something else. A Team Tap has four controllers, each at four of the sixteen codes of the port's lines, and the
  players count on from the first port's sockets to the second's. A rotary controller is an ordinary one with a knob on the lines of Left and Right, in
  a Gray code; it tells what it is in row 3. The mouse turns it, or Left and Right. The steps are spread over the frame, since *Tempest 2000* looks six
  to eight times in each.
- **Star and Hash together** go back to the title in most games.
- **Saves** are in the cartridge's EEPROM. Nearly all have a 93C46 of 128 bytes; the setting
  "Cartridge EEPROM" gives a larger one, up to the 93C86.
- **The Jaguar CD** takes discs as `.cue` files that name their sessions (`REM SESSION 02`), as Redump's do. A cartridge goes on top of the unit and then
  starts instead of the disc. The disc has to be in when the console is turned on. The unit's own settings are kept as a cartridge's saves are.
- **The Memory Track** is a cartridge for the saves of the discs' games, and goes in the cartridge slot with a disc in the unit. Its ROM is Atari's. The unit's
  ROM calls it, it puts its routines at 2400h, and the disc starts. With Option held it opens its manager instead. Its 128K of flash memory
  ([at29c010](../src/devices/nvram/at29c010/README.md)) is on the bus's lines D16 to D23 and its ROM on D0 to D7, so that the ROM is read with the
  cartridge's width at 8 bits and the flash with it at 32, a byte in each long word. This is from the cartridge's own program, which also knows an AMD
  chip and a memory at 900000h; here it has the Atmel one. *Baldies* saves and loads with it.
- **Programs without a cartridge's first 8K** (`.rom`, `.cof`, `.abs`, `.jag`) go in the same slot. The boot ROM can't check them, so they start at once,
  without its title, and the chips are as it leaves them (`program_file.h`, `be_booted` in `jaguar.cpp`). A whole cartridge that has one of these names
  is known by the address in its header.
- `jaguar.cd`, the unit's ROM, is needed for the models with it.
- `jaguar.boot` is needed. `jaguar.wave`, the table of waves in Jerry, isn't: a few sounds are missing without it.

## The machine

Everything goes in ticks of the one clock, two to a cycle of the 68000.

- **Who has the bus** (`board.h`): time goes in slices of at most 64 ticks. In each the bus is given out in the order of the chip's priorities: refresh, the
  object processor, the DSP, the GPU, the blitter; the 68000 gets what is left. From an interrupt until the 68000 has served it, it goes before the GPU
  and the blitter. What an access costs, with a DRAM row to change or not, is from the almanac's measurements.
- **A blit keeps the 68000 from the bus** until it is done, the ticks between its rows included. The Memory Track's manager sets up its next blit while the
  one before still runs, and relies on it.
- **The object processor** (`object_processor.h`) goes through its list on every line and draws into a line buffer: pictures of 1 to 24 bits a pixel, scaled
  ones, transparency, mirroring, adding to what is there, branches, and stops with an interrupt. It writes the list back as the chip does.
- **Tom's picture** (`tom.h`): the four ways to make a colour (CRY, RGB16, 24 bits, direct), the borders, the background, fields that are interlaced or not,
  the interrupts and the timer. The view is 1408 ticks wide, so a picture keeps its place whatever its pixels' width.
  It has the 238 rows (NTSC) or 283 (PAL) that the boot ROM leaves between the vertical blanks, which nearly every game keeps; in those nothing is shown.
- **The blitter** (`blitter.h`) goes a pixel or a phrase of 64 bits at a time: the sixteen logic functions, shading, a Z buffer, comparisons, the window. The
  first of the four registers for intensities and for depths is the rightmost pixel's in a phrase, and the only one when it goes by pixels. The
  steps and the adders come from Virtual Jaguar's account of the chip's netlist.
- **The RISC processors** ([jrisc](../src/devices/cpu/jrisc/README.md)): the scoreboard's waits as measured.
- **Jerry** (`jerry.h`): two timers, the serial output to the converter, six interrupts, the controllers and the EEPROM on their port.
- **The CD unit** (`cd_unit.h`): Butch, the chip between the drive and the console, with its queue of sixteen long words, its interrupt on the cartridge
  port's line and the path of the samples to Jerry; the drive's controller, with the commands that the unit's ROM uses; the settings' memory.
  A pair of samples goes over at a time, 44100 or 88200 a second, whichever way they go. The discs have a long word's upper half in the right channel and its
  lower in the next pair's left: so the queue puts them together, and so Jerry's serial port has them at the edge between the two samples. The unit's ROM
  runs as it is, and checks the disc's signature with the DSP. It is at 800000h until something is written to DFFF00h without the bit 40000h; then the
  cartridge is there, or nothing. The ROM looks that way whether there is a cartridge to start, and sets the bit when it calls itself again.
- **The boot ROM** runs as it is, and checks the cartridge with the GPU.

## Notes

- Within a slice the order of the accesses is the priorities', not the real one, to 64 ticks (2.4 µs).
- The Jaguar CD's subcode registers keep what is written and do no more; nothing in the unit's ROM reads them back. Reading errors don't happen.

## Open items

In the issue tracker, under [`core: jaguar`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+jaguar%22).

## Checked

- `tests/roms/jaguar`, a boot ROM and a cartridge of our own: 2M of RAM, results of the instructions on both processors, the blitter, the EEPROM, every
  interrupt, how much of the bus the others leave the 68000, both controllers, a picture of each kind; and with a disc of ours the CD unit's memory, the
  drive's answers, a read through the queue by its interrupt, sound through the DSP.
- Baldies and Primal Rage (local), played: both start from the disc, with their films, and get as far as the first level and the first fight.
- `[jaguar]`: the blitter's rectangles and shading, the long registers' halves, and nine cartridges (local). `[jrisc]`: the processors.

## Sources

- Atari's "Technical Reference Manual: Tom & Jerry" and "Software Reference Manual".
- Budfolk's Atari Jaguar Almanac, read on 28 December 2026 (CC BY 4.0): measurements on consoles, and faults of the chips that the manuals don't have.
- MAME @ db241df3f0, `src/mame/atari/jaguar*`, `jagobj.ipp`, `src/devices/cpu/jaguar/` (BSD-3-Clause, Aaron Giles).
- Virtual Jaguar @ 96f7edcc74, `src/tom/blitter.c` (GPL-3.0-or-later, James Hammons).
- asterick/jag-docs @ 6feed689e1: the manuals' text.
- MAME @ db241df3f0, `src/mame/atari/jaguar_butch.cpp` (BSD-3-Clause, Angelo Salese): the unit's registers and the commands' numbers.
- The Jaguar CD's own ROM, taken apart: what each command has to answer, how the registers are used and in what order.
- Virtual Jaguar @ 96f7edcc74, `src/cd/cdrom.c`: read in part and **not ported**, because its comments point at a core for the MiSTer that is under the GPL's
  version 2 only. Nothing here rests on it alone.
