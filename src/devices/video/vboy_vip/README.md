<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The Virtual Boy's picture processor (VIP)

`VboyVip` has the 256K of picture memory, the registers, the drawing and the display with its mirrors.

What it does is from the "Virtual Boy: Sacred Tech Scroll" by Guy Perfect (perfectkiosk.net, edition of 21 May 2026):
the memory, the four kinds of world, which way the depth goes, the objects' groups, the times within a frame of the
mirrors, the light of a dot. How long the drawing takes and how the game's frames follow the mirrors' is from
beetle-vb-libretro @ 3d8052cfee `mednafen/vb/vip.c` (GPL-2.0-or-later, Mednafen Team).

- The drawing goes in 28 rows of eight lines. A row is drawn in one go as it begins, so what a program changes when it
  sees a row's number counts from the next one on.
- The display takes the picture four columns at a time, when the mirrors are there. A program that draws into the
  picture memory by itself, behind the mirrors or ahead of them, gets what it would on the machine.
- `picture()` has light, not colour: a dot's pulses, their number from the column table, the pauses between them, all
  within the time that the column has. From 128 on it looks no brighter.
- `interrupt()` is the line to the processor.

## Open

- Nobody has measured how long worlds take to draw. A row takes 100 microseconds with nothing in it, which is known, and
  Mednafen's 224 with anything. The machine is slower with large affine worlds.
- The columns' lengths change nothing but how many pulses fit: the mirrors' uneven speed isn't drawn.
- CTA is fixed at the middle of the column tables. The machine moves it a little to follow its mirrors, which LOCK stops.
- The parts of worlds and affine entries that the chip uses as its own notes stay as the program left them.
