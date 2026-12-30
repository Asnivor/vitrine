<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Mega Duck (`megaduck`)

Welback's Mega Duck of 1993, a handheld from Hong Kong that was sold in the Netherlands, Germany and France, and as the Cougar Boy in South America. Some
two dozen cartridges were made for it. It is a [Game Boy](gameboy.md) inside, but its cartridges don't fit the Game Boy, nor the Game Boy's this.

## The machine

The Game Boy's chip, 8K of RAM and 8K for the picture. What is different:

- There is no first program and no logo: the cartridge starts at 0000.
- The registers lie in another order. The picture's are at FF10 to FF1B: LCDC, STAT, SCY, SCX, OBP0, OBP1, WY, WX, LY, LYC, DMA, BGP. The sound's
  are at FF20 to FF2E, in the order NR10, NR12, NR11, NR13, NR14, NR21, none, NR22, NR23, NR24, NR30, NR31, NR32,
  NR34, NR33, and at FF40 to FF46: NR41, NR43, NR42, NR44, NR50, NR52, NR51.
- The bits of LCDC, from the lowest: objects, their size, the background's map, the window's map, the letters' place, the window, the background, the
  panel.
- NR12, NR22, NR42 and NR43 have their halves swapped, and NR32's level goes from a quarter up to all.
- A cartridge has up to 32K, or banks: writing to 0001 changes the upper 16K, or writing to B000 all 32K. An image doesn't say which, so both
  work. A 0 in 0001 chooses bank 1: *Duck Adventures* does that for its first world, whose maps lie there.

**Settings:** the slow panel, the volume.

## Playing

The arrow keys, X and Z for A and B, Return for START, Backspace for SELECT; or a gamepad.

## Open items

In the issue tracker, under [`core: megaduck`](https://github.com/Asnivor/vitrine/issues?q=is%3Aissue+label%3A%22core%3A+megaduck%22).

## Checked

- `tests/roms/megaduck`, a cartridge of our own: the memories, both ways of changing banks, the timer and the lines' interrupts, the picture with
  objects and window, the four voices, each button.
- `[game_boy]` has the registers' order.

## Sources

MAME's `src/mame/nintendo/gb.cpp` and `src/devices/bus/gameboy/rom.cpp` (BSD-3-Clause; Wilbert Pol, Vas Crabb); SameDuck's `Core/gb.h` (MIT,
Lior Halphon) and GBDK's page on the consoles it knows, for the third voice, where MAME
is wrong: the cartridges put 80h into FF2D, which starts it.
