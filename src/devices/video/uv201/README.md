<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# UV201

The VideoBrain's own video chip (Umtech's UV201), with the bus side of its companion, the UV202. The only machine with
one is the VideoBrain (`src/cores/videobrain/`).

## What it does

- Sixteen objects, each one colour's dots of 8 to 256 across and up to 64 lines high, read from anywhere in the chip's
  8K as the beam comes to them. The registers from 00h to 8Fh describe them; there are two lists of places, to choose from
  by a bit. As an object is drawn, its pointer and height count on, so that the program must set them again each field.
- A queue of ten bytes between the memory and the beam: too many objects on a line come late, and the picture shows it.
- A background, a final modifier that inverts colours, zoom in both directions.
- An interrupt at a chosen line, and a latch of the beam's place, with which the joysticks are read.
- `request_bus()`: how long the CPU waits when it wants the memory.

The class runs one cycle of the colour clock at a time. The picture is 189 dots by 242 lines, one field over the other.

A place of 0 on the line is the first visible dot, 27 to the left of MAME's: *Tennis*, whose court has its net in the
middle, and *Lemonade Stand*, whose longest line would be cut, need that.

## Origin

Ported from MAME's `src/mame/vidbrain/uv201.cpp` (BSD-3-Clause, Curt Coder;
`licenses/MAME-usgames-BSD-3-Clause.txt`).
