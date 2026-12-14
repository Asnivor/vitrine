<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# TI TMS3556 video display processor

The TMS3556 VDP of the Exelvision EXL 100 and Exeltel (`src/cores/exl100`). It is a 336 x 252 visible
picture (8-pixel margins each side of 320, one scanline above and below 250) with a 3-bit RGB palette,
64K of VRAM, text cells of 40 x 25 (each cell has an attribute and a character byte, with a trailing
CM4 byte per row), and bitmap/mixed modes with bit planes in VRAM.

## Origin

Ported from MAME's `src/devices/video/tms3556.cpp`, `tms3556.h` (BSD-3-Clause; Raphael Nabet; see
`licenses/MAME-tms3556-BSD-3-Clause.txt` and `THIRD-PARTY-NOTICES.md`). MAME's own notes say the
register and VRAM interfaces were partly guesswork; the drawing rules, address arithmetic and frame
layout are kept.

Changed from MAME: a standalone device with the ports `vram_r`, `vram_w`, `reg_r`, `reg_w` and
`initptr_r`, a fixed 336 x 252 RGBA `pixels()` buffer (alpha 0xFF), `tick_line()` called by the core
for each scanline, and Vitrine's StateArchive (`"tms3556"` section). The 313-line 50 Hz field is the
default; bit 6 of BT2 selects the 262-line 60 Hz timing. The palette maps palette index bits 0/1/2 to
R/G/B (black, red, green, yellow, blue, magenta, cyan, white). Text, bitmap and mixed modes draw the
active area; the surrounding margin is the border colour.

## Model

- `reg_w(value)` takes the control/address register write sequence: pointer/column/row and address
  registers with their +1/+2 increments; `vram_w`/`vram_r` move through the 64K VRAM with the
  BAMP/BAMTF address pointers wrapping as on the chip; `initptr_r` reads the initialisation pointer.
- `tick_line()` advances one scanline and draws the line into the framebuffer; the frame's scanline
  count comes from BT2. The core schedules the 313 lines evenly across its 49,152-cycle frame.
- `power_on()` clears the chip state including VRAM; `reset()` clears the control state.

## Tests

`tests/tms3556_tests.cpp` (tag `[tms3556]`, 6 cases, 67 assertions): palette mapping, register and
VRAM port protocol including BAMP/BAMTF wrapping, 40 x 25 text mode and row advance, bitmap mode's
three bitplanes and trailing CM4, mixed mode switches, 50/60 Hz frame lengths/display off, and a
state round-trip.
