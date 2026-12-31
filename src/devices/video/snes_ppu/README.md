<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Super Nintendo PPU

The Super Nintendo's picture: the S-PPU1 (5C77), which fetches layers and objects, and the S-PPU2 (5C78), which mixes them and has the colours.

## Where it comes from

ares' accurate `ares/sfc/ppu` (ISC), commit 620acad1fa. Rewritten, in four parts: the beam's counters (`snes_beam.h`), the layers, objects and windows
(`layers.cpp`), rows of dots (`rows.cpp`, our own), and the registers with the screen (`snes_ppu.cpp`).

## The model

- **Dot by dot.** Each layer's fetches are where they are in the line, so a register that changes in the middle of a line shows there.
- **Many dots in one go** where no register changes between them (`rows.cpp`): each layer gives a row, eight dots at a time, and the rows are put
  over each other. Half dots, a turned layer with a mosaic and colours straight from the characters are still drawn dot by dot. A test compares the
  two ways with random registers, whole states against each other.
- **All eight modes**, with offsets for each column, half dots, the turned layer with its second one, mosaic, and colours straight from the characters.
- **Objects**: 32 on a line and 34 pieces, and the marks that tell when there were more.
- **Interlace**: two fields are woven into one picture. A row with half dots makes the picture 512 wide.
- **The beam's place** can be held by a program, by the second controller port and so by a light gun.
- The lines after the picture don't search for objects, which nothing can see.

Tests: `[snes_ppu]`, and the console's own test cartridge (`tests/roms/snes`).
