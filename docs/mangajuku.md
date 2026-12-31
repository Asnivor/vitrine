<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Design Master Denshi Mangajuku

Core `mangajuku`, one model. Bandai's drawing toy of March 1995: a liquid crystal display under a touch panel, a pen, a
drawing program in the processor's own ROM, design cartridges with pictures to draw with, and a few games.

Nobody has documented the machine. MAME @ db241df3f0 `src/mame/bandai/design_master.cpp` names the chips and has no
picture and no keys yet. What follows was read out of the console's program and its nine dumped cartridges; the
processor comes from Hitachi's manuals.

## The machine

- Hitachi H8/328 at 8 MHz (a crystal of 16 MHz) with 24K of ROM and 1K of RAM.
- A gate array, Hitachi HG62G010, that makes the picture and moves the cartridges' windows.
- 32K of RAM, kept by the batteries.
- An operational amplifier at the touch panel, an infrared transmitter and receiver, a switch.

| Address | What |
|---|---|
| 0000h | the processor's ROM, or with a game a window of 32K on the cartridge (the chip's mode pins) |
| 8000h | the 32K of RAM. The picture is its first 2400 bytes: 120 lines of 20 bytes, bit 7 at the left |
| FB80h | the processor's RAM |
| FF80h, FF81h | the display's registers: number, value |
| FF84h | which 32K of a game's cartridge are at 0000h |
| FF86h | which 32K of the design cartridge are at 8000h while bit 0 of port 4 is high |
| FF90h | the processor's registers |

The programs keep further pictures in the RAM and copy them, never moving the display's start.

Port 7: bits 0 to 3 are the touch panel, 4 the batteries (low is good), 5 the infrared receiver, 6 is low with a design
cartridge, 7 is high when the RAM can be used. Port 6, bits 0 to 3, puts the two films between the poles: 9 for across,
read by channels 2 and 3, and 6 for down, read by channels 0 and 1. The programs add the two. Port 5, bit 2, is the
switch that asks for the pen to be adjusted. The first byte timer sounds at 1.95 kHz; the second one makes 37.7 kHz for
the infrared light.

The Battery setting selects full or low batteries.

### The panel is larger than the display

The programs know seven places outside the picture: five side by side above it, and one each to the left and the right.
In the core they are the keys "Key 1" to "Key 5", "Key Left" and "Key Right".

### The pen's adjustment

A new console asks for two crosses to be touched and keeps the result at FB0Ch, with the word BANDAI at FB02h as a sign
that the RAM is good. With "Pen adjusted" on, which is the default, the RAM begins with both. "Adjust Pen" is the
console's own switch.

### Cartridges

All nine have 128K. A game begins with the processor's vectors; its first window is there after a reset. A design cartridge
has a table and pictures, and no program. The console's slot takes both, and the games ask for a design cartridge too, so
their cartridges have a slot of their own for one: that is the second slot here.

## Guesses

- The panel's scale: 44 at the display's left and upper edge, and one step of the converter to a dot. The programs only
  know what the adjustment told them.
- That the RAM is always ready. The programs wait for bit 7 of port 7 before each access, so how long the picture
  keeps them waiting changes their speed; nobody has measured it.
- Where a game's cartridge puts its second slot, and that the mode pins are how it hides the processor's ROM.
- The picture's rate. A frame here is 1/50 s, two ticks of the program's clock.
- The display's registers. All programs set them once, to values that go with 160 by 120 dots. Writing something else
  changes nothing here.

## Checked

- `tests/roms/mangajuku` has a stand-in for the ROM, a design cartridge and a game.
- By eye: the drawing program's list, the four design cartridges' titles, and the five games past their two notices into
  their menus with the pen.

## Open items

In the issue tracker, under [`core: mangajuku`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+mangajuku%22).
