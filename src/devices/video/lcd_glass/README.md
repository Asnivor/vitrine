<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The glass of a liquid crystal display, or of a fluorescent one

The display of a watch or a pocket game: segments of any shape on a pane of glass. Vitrine's own code.

- `svg.*`: reads the shapes out of an SVG drawing: paths, basic shapes, groups, transforms, style sheets, fills and strokes. Not
  gradients, text, clipping or `use`, which drawings of displays don't have.
- `lcd_glass.*`: `LcdGlass` puts one or more drawings into a picture and paints each segment as dark as it is told, faintly when
  it is off. `LcdResponse` holds how dark each segment is, as the liquid turns slowly: flicker from the program that a player
  doesn't see on the real display isn't seen here either.

A shape belongs to the segment that its title names, or its group's. The machine says what a title means. How much
of each pixel a shape covers is worked out once, with eight lines to a row; a frame only blends the shapes in, and only when a
segment's darkness has changed.

A vacuum fluorescent display is the same the other way round: the segments of a lit pane shine in the drawing's colours on dark
glass (`add_lit_pane`).

Tests: `tests/lcd_glass_tests.cpp` (`[lcdglass]`). Used by `src/cores/lcdgames` and `src/cores/vfdgames`.

What was printed behind the glass takes the place of the plain paper (`set_scenery`); a dark segment multiplies it.
The surround covers what is outside the print, unless a segment is there.
