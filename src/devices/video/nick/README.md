<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Nick, the Enterprise's video chip

The Enterprise 64/128's video display processor: the line parameter table that defines every display
line, the pixel, attribute and character modes, the 8-bit palette with its fixed colour bias, the
border and the video interrupt.

## Where it comes from

Ported from MAME's `nick.cpp` (Curt Coder, BSD-3-Clause; `licenses/MAME-enterprise-BSD-3-Clause.txt`), a scanline at
a time: the main session replaced the worker's own frame-at-once renderer (2026-12-13), which drew the character
modes with a built-in font, so EXOS's own characters and its logo never showed.

## The model

- **A scanline at a time** (`line()`, every 64 us: 256 Z80 cycles). Nick re-reads the current 16-byte LPT entry on
  every line; LD1 reloads on the entry's first line (or every line with VRES clear); LD2 counts the character rows.
- **The frame is the display list's**: a vertical-sync entry starts a new picture (`new_frame()`). EXOS's list is
  312 lines (50.08 Hz). The raster is 1024 x 312 (64 slots of 16 pixels); a TV shows 800 x 280 of it (MAME's
  visible area).
- **Modes**: vertical sync, pixel, attribute, 256/128/64-character and LPIXEL; 2, 4, 16 and 256 colours; the fixed
  bias for palette entries 8-15; the left margin's MSB/LSB alternate-colour bits and the right margin's ALTIND bits
  in the character modes; the border outside the margins.
- **VINT** is the mode byte's bit 7, line by line (Dave's INT1).
- **The palette** is the board's resistor DAC (MAME's weights): R from 470R/220R/100R on bits 6/3/0, G on 7/4/1, B from
  220R/82R on 5/2.

## Tests

`tests/nick_tests.cpp` (`[nick]`): the palette; a display list's frame length and VINT lines; pixel and character
modes drawn inside the margins.
