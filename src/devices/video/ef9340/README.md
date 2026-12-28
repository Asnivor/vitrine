<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Thomson EF9340 and EF9341

A pair of 1981 for videotex: the EF9340 makes a display of 40 characters by 24 rows and a service row, the EF9341 has the characters and stands
between the CPU and the memory. The Videopac+ has them behind its 8245.

- `write()` and `read()` are the EF9341's four places, by its two address lines: the bytes A and B, as data or as a command. A command or an
  access is over when B has been written or read.
- `draw_line()` makes one line of the display, counted from the service row's first. They have to come in order, for the characters of double
  height. A dot is a colour, a bit each for red, green and blue, and `kSolid` unless it is transparent.
- Attributes: colours, double width and height, inverse, blinking, underlining, concealing, boxes, and a graphic set. Delimiters (80h to 9Fh)
  change the ground.
- Codes from A0h up have their shapes in RAM. How its address lines are folded is the Videopac+'s wiring.
- The character set is not in the source: 2560 bytes, ten for each of 256, the leftmost dot in bit 0. The known one was made from the data sheet.

Ported from MAME's `ef9340_1.cpp` and, for the RAM's wiring, `odyssey2.cpp` (BSD-3-Clause: Wilbert Pol, hap).

Not there: the time that an access takes (it is never busy), the interrupt output, and changes within a line.

`tests/`: `[ef9340]`.
