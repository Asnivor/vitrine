<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Thomson EF9367

A graphic display processor that draws lines and characters in a bitmap of its own, used by the Iskra Delta Partner and LJN's Video Art.

## Where it comes from

Ported from MAME's `src/devices/video/ef9365.cpp` and `ef9365.h` (BSD-3-Clause, Jean-Francois DEL NERO): the registers and the
drawing of lines and characters. Checked against Thomson's data sheet. Notices are in `THIRD-PARTY-NOTICES.md`.

Changed from MAME: the machine holds the bitmap and is told of each dot; the time is counted in the chip's clocks, a dot for
each one that showing the picture leaves free.

## The model

- **Time:** a line has 96 clocks and a frame 312 lines, of which 256 show, or 262 and 208 at 60 Hz. The picture takes 64 clocks
  of each that shows, unless the high-speed mode turns it off.
- **Commands:** the pen, the clears and the fill, lines by the registers or in the command itself, characters in 256 sizes,
  upright or on their side, straight or tilted.
- **Interrupts and status:** vertical blanking, ready and the pen outside the picture.
- **Font:** the chip's own 96 characters, which the caller supplies.

A drawing's dots are all set when its command is given; only the busy flag waits.

## Not done

The light pen.
