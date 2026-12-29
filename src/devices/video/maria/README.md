<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# MARIA

The picture chip of Atari's 7800 (1986), by General Computer. It has neither sprites nor tiles. For each zone of up to sixteen lines the program
gives it a list of objects in memory, and in every line it halts the processor, reads that list and puts the objects' dots into one of two line
memories while the other is shown.

## Where it comes from

Written for Vitrine after BizHawk's `Consoles/Atari/A7800Hawk/Maria.cs` (MIT), for when things happen in a line and what the DMA costs, and MAME's
`src/mame/atari/maria.cpp` (BSD-3-Clause; Dan Boris, Fabio Priuli, Mike Saarna, Robert Tuccitto), for the lists and the colours of each mode.

## The model

- **Time** is the chip's clock of 7.16 MHz, 454 to a line. The machine calls `next_line()` at each line's start, and `draw()` up to the present clock
  before it writes to a register, so that a change in the middle of a line shows from there.
- **The DMA** begins at clock 28 of the lines 20 and on. `dma()` does all of a line's reading at once, by a function that the machine gives, and tells
  how many clocks it held the bus. In line 20 it reads only the first zone's entry.
- **Costs**, in clocks: 2 to begin, 8 for an object's short header and 10 for a long one, 3 for each byte of dots and 3 for a letter's number, 8 for the
  end of the list, 6 for the end of a line and 12 for that of a zone. What isn't done by the end of the line isn't shown.
- **Modes**: 160 dots of two or four bits, 320 of one or two in their odd arrangements, all from cells of five bits, of which a line memory has 160.
- **Holes.** Objects at 8000h and above can have the odd 2K or 4K blocks left out, which is how they slide over a zone's edge.

## Left out

- The colour that a set shows between dots of the 320 modes (its artefacts).
- Registers changed while the DMA of the same line goes on: it sees what they were at its start.

`tests/` has `[maria]`.
