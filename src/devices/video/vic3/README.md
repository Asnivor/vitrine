<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# CSG 4567 (VIC-III)

The Commodore 65's video chip: the VIC-II's modes and sprites, 80 columns and 640 dots, character attributes, eight
bitplanes up to 1280x400, a palette of 256 colours out of 4096, and the sharing of the memory with the processor.

- **Origin:** Vitrine's own, from Commodore's "C64DX System Specification" (1991), section 2.4. Xemu's and MAME's C65
  drivers were read for what the later ROMs expect of it. No code comes from either.
- **Used by:** `src/cores/c65`.

## How it works

- `tick()` is one memory cycle, four periods of the 14.3 MHz clock. A line has 227.5 of them, counted from where the
  raster number changes. `cpu_cycle()` then says whether the processor may have that cycle.
- A table made once says what each cycle of a line is for: a sprite's fetch, the refresh, one of a picture cell's four.
- The picture is drawn a character cell at a time as palette indices or register numbers, and the colours are looked up
  a memory cycle at a time, so a colour register changed in the middle of a line shows there.
- The bitplanes, attributes, 80 columns, 640, 1280 and 400 lines and the monochrome bit change at the end of a character row.
- The picture is 736 half dots wide (a C64's dot is two) and 242 or 292 lines high. An interlaced one has two fields'
  rows, and a 1280-dot one has an early and a late colour for each half dot.

## Decisions and limits

- There are no bad lines: the picture fetches a cell's bytes as it shows it. A C64 program that times itself by them
  runs differently, as Commodore's own notes warn.
- The raster number changes about five of the C64's cycles earlier against the picture than on a C64, by the
  specification's table.
- Leaving the new mode leaves its registers working, as Xemu and MAME have it. The specification only says "disabled".
- 80 columns are shown a dot further left than 40, which every ROM makes up for with the scroll in $D016.
- The external sync and the genlock's colour bit do nothing.

## Tests

`tests/vic3_tests.cpp`: the frame's length and the processor's share of it, the keys to the new mode, text, the bitmap,
sprites and their collisions, 80 columns, bitplanes, the palette, the address translator and the savestate.
