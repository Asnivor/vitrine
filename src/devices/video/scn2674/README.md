<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Signetics SCN2674

An advanced video display controller for text, used by the Iskra Delta Partner's graphics card and the LSI Octopus.

## Where it comes from

Ported from MAME's `src/devices/video/scn2674.cpp` and `scn2674.h` (BSD-3-Clause, Carl): the registers, the commands and the
row table. Checked against Signetics' data sheet. Notices are in `THIRD-PARTY-NOTICES.md`.

Changed from MAME: the machine gives it the scan lines and draws the characters, in place of MAME's screen and timers. The
delayed commands wait for a blanking interval, whose length limits how much a block write does. An external frame signal and
double height rows were added.

## The model

- **The independent buffer mode** only: the processor writes a character and its attributes into a latch, and a command puts them
  into the display memory at the cursor or the pointer. The shared, transparent and row buffer modes aren't done.
- **Rows** follow one another in memory, or a table names each one's address. The table's start is taken again at the start
  of each frame. The data sheet has the software do that, but the Partner's system writes it only once.
- **Double width and height** come from the row table or, by the split registers, for part of the screen.
- **Smooth scrolling** of the rows between the two splits: the first row starts so many lines down, and a partial row of as many
  lines follows the last. The new row can be shown blank, as its scan line zero.
- **Interrupts and status:** vertical blank, line zero, the two splits and ready.

## Not done

The light pen and the memory's other modes.
