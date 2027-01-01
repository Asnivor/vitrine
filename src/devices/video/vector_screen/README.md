<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# A vector tube's face

What a tube shows whose beam the machine steers itself: the Vectrex now, any other vector display later. The machine hands over strokes,
each with where it began and ended and the beam's strength times its time, and gets a picture of any size.

- **Light.** A stroke's is spread over its length, so a slow line is brighter than a fast one, and a beam that stands still makes a
  bright dot. Where strokes cross or are drawn twice, it adds up.
- **The spot** is a Gaussian, 0.9 of a dot wide (one standard deviation) at a picture 360 dots wide. Ends of lines are round.
- **The response** flattens as it gets brighter, which makes bright lines look wider.
- **The glow.** Light wanders in the phosphor and the glass: a close halo, 5 dots wide (one standard deviation), and a faint one of 17,
  each with 15% of the light. It is worked out on a grid of cells two dots wide. Off unless the machine asks for it.
- **A sheet before the tube** (`light_filter.h`) takes its colours out of the light before the response does its part, so a bright line comes
  through a blue sheet nearly white and a faint one blue.
- Only whole numbers are used, so pictures are the same on every machine.

It is our own, after how such tubes work; the spot's width, the response and the glow are set by eye, the glow after
photographs of a Vectrex. `tests/`: `[vector_screen]`.
