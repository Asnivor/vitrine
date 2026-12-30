<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Sega 315-5313

The video chip of the Mega Drive (1988) and, as part of larger chips, of its later models: two planes and a window of 8 by 8 tiles, 80 sprites
of up to 4 by 4 tiles, 64 of 512 colours with shadow and light, and its own copying from the 68000's bus.

## Where it comes from

Ported from ares' accurate Mega Drive video chip (`ares/md/vdp/`, ISC licence), rewritten as one class template over its bus. ares in turn rests
on the measurements that Nemesis and others published on real consoles.

## The model

- **Time** goes by the chip's accesses to its memory: `step()` ends the one under way, begins the next and gives its length in clocks of the
  console's crystal. A line has 3420 clocks and 171 accesses with 256 dots or 210 with 320, some of them longer in the sync.
- **In a line** every access has its purpose: the scroll table, a plane's names and patterns two columns at a time, the sprites' names and
  patterns, refresh, or one that the processor may have. The queue of four writes and the copies use only those, so a program that sends
  too much is held up as on the console.
- **Drawing** is by the dot as the patterns come in, so changes in the middle of a line show there. Colours written during the picture make dots of
  their own colour, as on the console.
- **Copies**: from the bus, fills and within the video memory, with the queue's quirks (a fill's first word, its use of the queue's data).
- **The picture** (`picture()`) has lines of 347 dots with the border or without it. `wide_rows()` says which lines have 320 dots and which 256.
  With both fields woven it has twice the lines.
- The tone generator inside the real chip is `devices/sound/sn76489`, which the machine has.

## Left out

- The Master System's modes, which need the Power Base Converter.
- The 128K mode of a memory that no console has.

Tests: the console's own test cartridge (`tests/roms/megadrive`), which tries all three memories, each kind of copy, both interrupts, the planes, window,
sprites, shadow and light.
