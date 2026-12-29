<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Video Art (`videoart`)

LJN's console of 1987, which isn't for games: children draw with it on the television, and colour the outlines that its nine cartridges have.

## The console

A Thomson EF6805R2 with its program inside (895 kHz, 64 bytes of RAM), an EF9367 that draws lines, and a chip of LJN's own between that and 16K of
memory, which makes 128 by 208 dots in sixteen colours. No sound. A cartridge has 8K or 16K of pictures and no program.

## How it works here

- **The stick** stays where it is left, so the host's pointer over the picture is the natural way to draw: its left button draws, its right one erases.
  The arrow keys or a gamepad's stick move it too.
- **The slider** with the sixteen colours is a button for each on the on-screen keyboard (keys 1 to 0, A, S, D, F, G, J), and Q and W or a gamepad's
  shoulders move it by steps. The console starts with the pen in the paper's colour, so choose one first.
- **Clear** is two buttons on the console that are pressed together, one here. On the title it starts an empty picture; after a colour is chosen it
  makes that the background.
- **Page** goes to a cartridge's next picture. **Horizontal** and **Vertical** draw straight lines.
- After some minutes without a touch the console blanks its picture.

## Open

- The colours are MAME's, taken from photographs and films: the chip's own aren't known.
- The EF9367's characters, which the console's ROM doesn't use: it has no font here.
- Which part of its way the slider needs for each colour is taken as equal.

## Checked

- `tests/roms/videoart`, a ROM of our own in the processor's place: the RAM, a cartridge, both interrupts, a colour read back, the converter, every
  button, blocks and lines by the eraser and the pen.
- `[m6805]`: the processor by itself. `[videoart]`: the nine cartridges (local).

## Sources

MAME's `src/mame/ljn/videoart.cpp` (BSD-3-Clause, hap, with thanks to Sean Riddle).
