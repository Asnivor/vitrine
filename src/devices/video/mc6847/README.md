<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MC6847 VDG

Motorola's Video Display Generator, the Dragon's and the Tandy Color Computer's (`cores/dragon`).

## Origin

Ported from **XRoar** by Ciaran Anscomb (`src/mc6847/mc6847.c`, `font-6847.c`; GPL-3.0-or-later; the repository at
commit 0b5fe36a, 2026-12-07). Changed: a class template over its host (no delegates; the host runs its two line
events), savestates in Vitrine's archive. The 6847T1 (the CoCo 2B's) is not ported yet.

## What it does

- **Timing** in quarters of its clock (14.31818 MHz ticks, half-pixels): HS's fall and rise, 912 a line, 262
  lines, the active area from line 38 for 192 lines, FS falling at its end and rising at line 0.
- **Modes**, from the A/G, GM2-0, CSS lines and the data bus's INT/EXT, A/S and INV: alphanumerics (the internal
  character generator, 64 characters of 12 rows), SG4 and SG6, the colour graphics modes (CG1-CG6) and the
  resolution graphics (RG1-RG6), with the border colours (black in text, the CSS colour in graphics).
- A mode change **mid-line** takes effect where the chip changes it: the rest of a byte renders in the new mode
  (alpha to graphics mid-byte renders as graphics; semigraphics only from a byte boundary); CSS through its two
  latches.
- The host fetches each byte (its SAM does the addressing) and gets each whole line's colour indices.

## AMI's S68047

`Mc6847<Host, VdgKind::S68047>` is AMI's version, which Bandai's Super Vision 8000 has. From its data sheet (AMI MOS Products
Catalog, 1980, pages 5.156 to 5.166):

- Graphics 5 is 256 x 96 dots of two colours, where Motorola's is 128 x 192.
- Four-colour sets: green, yellow, cyan, red; and blue, cyan-blue, magenta, orange. Two-colour pictures and text are green or
  cyan-blue on black, and in graphics the border has that colour.
- A line is 227.5 colour clocks. The dots have a clock of their own of about 6.2 MHz, which makes them wider on the screen; here
  a dot is still two ticks, and `cores/shared/vdg_screen.h` gives the picture its shape.

The data sheet has no table of its characters, so it shows Motorola's. The border of text is what the text stands on.

What neither does: produce a composite signal (the machine's palette maps the colour indices), the 6847T1.

## Tests

`tests/mc6847_tests.cpp`: line and frame timing (HS and FS), a text row (the font, inverse), SG4 colours, the
graphics modes' bytes a line, a mid-line mode change.
