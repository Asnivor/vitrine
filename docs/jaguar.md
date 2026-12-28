<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Atari Jaguar (`jaguar`)

Atari's last console, sold from November 1993 in America and from 1994 in Europe. Two chips, Tom and Jerry, hold a RISC processor each; a 68000 starts
them.

## The models

| Model | Clock | Pictures a second |
|---|---|---|
| America (NTSC) | 26.590906 MHz | 60 |
| Europe (PAL) | 26.593900 MHz | 50 |

A cartridge runs in both, and can ask which it is in.

## Using it

- **The controller**: the cross, A, B and C, Option and Pause, and a pad of twelve keys. A gamepad has the cross, the three buttons, Option on Start, Pause
  on Back, 0 on Y, and Star and Hash on the shoulders. On the keyboard the digits are the digits. There are two controllers.
- **Star and Hash together** go back to the title in most games.
- **Saves** are in the cartridge's EEPROM of 128 bytes, which is kept.
- `jaguar.boot` is needed. `jaguar.wave`, the table of waves in Jerry, isn't: a few sounds are missing without it.

## The machine

Everything goes in ticks of the one clock, two to a cycle of the 68000.

- **Who has the bus** (`board.h`): time goes in slices of at most 64 ticks. In each the bus is given out in the order of the chip's priorities: refresh, the
  object processor, the DSP, the GPU, the blitter; the 68000 gets what is left. From an interrupt until the 68000 has served it, it goes before the GPU
  and the blitter. What an access costs, with a DRAM row to change or not, is from the almanac's measurements.
- **The object processor** (`object_processor.h`) goes through its list on every line and draws into a line buffer: pictures of 1 to 24 bits a pixel, scaled
  ones, transparency, mirroring, adding to what is there, branches, and stops with an interrupt. It writes the list back as the chip does.
- **Tom's picture** (`tom.h`): the four ways to make a colour (CRY, RGB16, 24 bits, direct), the borders, the background, fields that are interlaced or not,
  the interrupts and the timer. The view is 1408 ticks wide, so a picture keeps its place whatever its pixels' width.
- **The blitter** (`blitter.h`) goes a pixel or a phrase of 64 bits at a time: the sixteen logic functions, shading, a Z buffer, comparisons, the window. The
  steps and the adders come from Virtual Jaguar's account of the chip's netlist.
- **The RISC processors** ([jrisc](../src/devices/cpu/jrisc/README.md)): the scoreboard's waits as measured.
- **Jerry** (`jerry.h`): two timers, the serial output to the converter, six interrupts, the controllers and the EEPROM on their port.
- **The boot ROM** runs as it is, and checks the cartridge with the GPU.

## Open

- The debugger follows the 68000 only.
- The Team Tap (four controllers on a port), the rotary controller, the light gun, the keyboard, the network and the voice modem.
- EEPROMs of 256 bytes and more, which some later cartridges have.
- Interlaced pictures: the two fields are shown one after the other, not woven.
- Within a slice the order of the accesses is the priorities', not the real one, to 64 ticks (2.4 µs).
- The Jaguar CD is an entry of its own (111).

## Checked

- `tests/roms/jaguar`, a boot ROM and a cartridge of our own: 2M of RAM, results of the instructions on both processors, the blitter, the EEPROM, every
  interrupt, how much of the bus the others leave the 68000, both controllers, a picture of each kind.
- `[jaguar]`: the blitter's rectangles and shading, the long registers' halves, and nine cartridges (local). `[jrisc]`: the processors.

## Sources

- Atari's "Technical Reference Manual: Tom & Jerry" and "Software Reference Manual".
- Budfolk's Atari Jaguar Almanac, read on 28 December 2026 (CC BY 4.0): measurements on consoles, and faults of the chips that the manuals don't have.
- MAME @ db241df3f0, `src/mame/atari/jaguar*`, `jagobj.ipp`, `src/devices/cpu/jaguar/` (BSD-3-Clause, Aaron Giles).
- Virtual Jaguar @ 96f7edcc74, `src/tom/blitter.c` (GPL-3.0-or-later, James Hammons).
- asterick/jag-docs @ 6feed689e1: the manuals' text.
