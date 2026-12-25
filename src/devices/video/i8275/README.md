<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Intel 8275 CRT controller

The 8275 programmable CRT controller of the Radio-86RK family (`src/cores/radio86rk`): the row
buffers, DMA requests, attributes, cursor and blink, and the character output to the machine's
character generator.

## Where it comes from

Ported from MAME's `src/devices/video/i8275.cpp` and `i8275.h` (BSD-3-Clause, Curt Coder and AJR;
the commands, register parameters, status flags, character/field/line attributes, row-buffer and
DMA state machine, and the character attribute table). The licence and origin are recorded in
`licenses/MAME-radio86-BSD-3-Clause.txt` and `THIRD-PARTY-NOTICES.md`.

Changed from MAME: one 8275 driven in character clocks (`run_to(char_clock)`) rather than MAME's
screen timers and delegates; the output lines and the character drawing go through `I8275Host`.
The 8276's differences and double-spaced rows are not implemented; the preset-counters command holds
the counters until the next command and then sets the scanline to the VRTC's DMA line.

## The model

- **Time** is the chip's CCLK (the Radio-86RK's 16 MHz / 12): one scanline is
  `characters_per_row() + hrtc_count()` character clocks; a frame is
  `(character_rows_per_frame() + vrtc_row_count()) * scanlines_per_row()`.
- **Row buffers**: two 80-character buffers. A row's characters are fetched through DMA into one
  while the previous row is displayed from the other; the last line of the frame starts the fetch
  for row 0. A row whose fetch did not finish sets DU and ends the display.
- **No requests** before the first Start Display, nor from a Reset until the next one: they begin with the next
  frame's first row. (MAME's begin again with the next frame after a Reset, which cost the Zorba's DMA controller,
  started before the display, one byte of every frame.)
- **DMA** requests one byte (or a burst, by the Start Display command's burst count and space);
  `dack_write()` takes the 8257's byte, with the FIFO for field attributes.
- **Attributes**: field attributes, character attributes (`C4`/`C5`/`C6`/`C7`), line attributes
  (LA0/LA1), underline, reverse video, video suppression and highlight are passed on as the 8275's
  eight attribute pins (`attr_code`); the machine turns them into pixels.
- **Cursor**: the loaded cursor column/row, its blink and format (inverted video, underline or both).
- **Status**: IE, IR, LP, IC, VE, DU and FO. Reading the status clears IR, LP, IC, DU and FO and
  drops the IRQ line; reading parameters increments the index and sets IC past the selected group.

## Tests

`tests/i8275_tests.cpp`: registers, commands and geometry; row-buffer DMA and drawing with status
and interrupt; the state round-trip.
