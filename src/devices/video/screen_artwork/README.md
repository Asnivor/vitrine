<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# What was printed behind or before a screen

An LCD game's segments stood on a printed scene, and a Vectrex game came with a coloured sheet for the tube. Vitrine's own code;
it holds no artwork.

- `mame_layout.*`: reads MAME's layout files, as far as they say which picture lies where in front of or behind a screen: views,
  elements, collections, and the older `overlay`, `backdrop` and `bezel` tags. Groups, lamps, buttons and text are passed over.
- `screen_artwork.*`: `ScreenArtwork` opens a zip archive with such a layout, or a picture alone, and gives the part behind a
  screen (`behind`) or a sheet with its transparency (`sheet`), averaged to the size asked for. `ColourSheet` makes
  filters of a sheet, one for each dot: how much of each colour it lets through, and the light that its own printing gives back.
  The vector screen (`../vector_screen`) passes its light through them.

The view taken is the one named as a background only, or else the one with the fewest things in it.
`behind` also says which part of the screen the print covers.

Tests: `tests/screen_artwork_tests.cpp` (`[screen-artwork]`). Used by `src/cores/lcdgames`, `src/cores/vectrex` and
`src/host/screen_artwork`.
