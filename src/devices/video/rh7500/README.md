<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Casio RH-7500 (the Loopy's video chip)

`Rh7500` draws the picture of Casio's Loopy: four bitmaps out of 128K, two tile maps and 128 objects out of 64K, 256
colours of 32768. Each layer goes to screen A, screen B or both. The two are then added, subtracted, laid over each other
or put side by side, which gives 512 pixels in a line.

The processor's side is `read()`, `write()` and `access_clocks()`; `run_to()` says what has come at a time (the picture's
end, a compared column, a captured line, a converted value) and `raster_low()` is the pin that asks for DMA. The registers
at 5Dxxxh, with the controllers, the sensors and the printer, belong to the core.

What the registers do, when each of them is taken over and what an access takes is ported from Gloopy @ a87f853d21
(GPL-3.0), whose authors measured it on consoles. Its line of times is the processor's: 263 lines of 1018 or 1019 clocks.

- A line begins 84 columns before its picture. The row counter steps there, and the interrupts are counted from there.
- The bitmaps' vertical scroll, their place and whether they show are taken once for a picture; their horizontal scroll
  with each line; the maps' horizontal scroll ten columns before the picture.
- A map's vertical scroll that is written within a line holds from the next tile that hasn't been fetched.
- A colour that is written within a line holds from there on.
- Accesses to the bitmaps' memory wait while the chip fetches from it, round a line's boundary.

## Open

- "Snow": on a console an access to the tiles or the palette within the picture spoils some pixels.
- Whether there is a limit to the objects in a line.
- 50 pictures a second (the console was only sold in Japan).

Tests: `tests/rh7500_tests.cpp`, and `tests/roms/loopy`.
