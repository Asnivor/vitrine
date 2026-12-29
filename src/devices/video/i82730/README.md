<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Intel 82730

Intel's text coprocessor of 1984, which reads its commands and its rows of characters from the computer's memory by
itself. Regnecentralen's RC759 Piccoline has one (`cores/rc759`).

`I82730<Bus>` works a scan line at a time: `scan()` gives each character's data word, its line, and the BLANK and CRVV
pins. What the bits mean, how wide a character is and where the shapes are belongs to the machine.

Here are the channel commands, both kinds of address (16 and 32 bits), list switching, automatic line feed, every
datastream command, the status row, slow scrolling, superscripts and subscripts, both cursors, both underlines, blinking
and the end-of-frame interrupt.

Not here: the virtual display (windows), the light pen, interlaced frames, the tests of the row buffers, and what
happens when the bus gives the words too late.

## Where it comes from

Written for Vitrine from Intel's data sheet (210931-004). MAME's `src/devices/video/i82730.cpp` (Dirk Best,
BSD-3-Clause) was read as a second opinion; no code comes from it.
