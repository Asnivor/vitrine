# TEA1002 PAL colour encoder

Mullard's TEA1002, the colour encoder and video summer of the Mattel Aquarius (and a few other British
machines of 1982-84). The computer supplies four bits of colour number and the video; the encoder turns
them into a PAL composite signal: a luminance level and, for the colours, a burst of the colour
subcarrier with a phase and amplitude.

## Where it comes from

MAME's `src/devices/video/tea1002.cpp` (BSD-3-Clause, copyright-holder Dirk Best), read for the
encoder's luminance, phase and amplitude tables and its -6 degree tint. Vitrine's copy evaluates those
tables once and keeps the 16 resulting RGB values as a table; the same values, with no floating point
in the emulator.

The Aquarius's colour numbers, as its manual prints them: 0 black, 1 red, 2 green, 3 yellow, 4 blue,
5 violet, 6 light blue-green, 7 white, 8 light grey, 9 blue-green, 10 magenta, 11 dark blue,
12 light yellow, 13 light green, 14 orange, 15 black.

## What is here

- `tea1002_palette()`: the 16 colours as `0xAARRGGBB`.
- `tests/tea1002_tests.cpp`: black and white, the primary colours' values, and the table's shape.

Not modelled: the composite signal itself (the subcarrier, its phase and a TV's decoding). The
Aquarius core draws the palette's colours; a TV-filter view can be added later in the core, as the MSX
core does with `devices/video/tv_decoder`.
