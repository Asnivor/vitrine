<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Intel 8244 and 8245

The picture and sound of the Odyssey 2 (8244, NTSC) and the Videopac (8245, PAL): twelve characters and four groups of four from 64 shapes in
the chip, four sprites of 8 by 8, a grid of bars, collisions, the beam's place, and a ring of 24 bits that is the sound.

`run()` goes on by dots of half a colour clock, to the line's end at most, and says which it did, so that a machine can mix them with another
picture; `line()` has the colours, a bit each for red, green, blue and bright. The registers are looked at as the beam goes, so a colour can
change within a line.

- A line of the 8244 has 455 dots and its picture 263 lines, of the 8245 456 and 313. 360 by 243 are visible.
- The registers of the objects can't be reached while objects are shown, nor the grid's while that is.
- A character begins on the line of its Y and ends before a row whose address ends in 7, if objects are shown then. With them off it goes
  on into the next shape: Backgammon's board counts on that.
- On the 8244 characters above line 14 don't begin.
- `external_object()` is the CX pin, for the collisions with the Videopac+'s second picture.

Ported from MAME's `i8244.cpp` (BSD-3-Clause: Peter Trauner, Wilbert Pol, hap), written anew around spans; the shapes from BizHawk's O2Hawk (MIT),
with three dots corrected to the chip's own ROM, SHA-1 `415382715455b47b69401b3d60bd8f0036dd7fef`.

Not there: what two characters at one place really look like (the status says that they overlap, and the first is shown).

`tests/`: `[i8244]`.
