<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Astrocade video

`AstrocadeVideo`: the Data and Address chips that Dave Nutting Associates designed for Bally's home console of 1978
(`src/cores/astrocade`), in low resolution: 160 x 102 dots of four colours from 4K of RAM, the colour boundary, the
"magic" functions on writes (expand, rotate, shift, flop, OR, XOR and the intercept register), and the two interrupts.
The arcade boards' high resolution, pattern board and sparkle circuit are not here.

Sources: the Nutting Manual ("Software and Hardware for the Bally Arcade: A Technical Description", 1978) for the
registers, the interrupts and the waits; MAME's `src/mame/bally/astrocde_v.cpp` (BSD-3-Clause,
`licenses/MAME-usgames-BSD-3-Clause.txt`) for the order of the magic functions, the intercept bits and the colours'
formula. The colours are integers here, so that every platform makes the same ones.

The picture is drawn as the beam reaches it: the machine calls `run_to()` before anything changes, so a colour, the
boundary or a byte of RAM changed in the middle of a line shows from there on.

`tests/astrocade_video_tests.cpp`: each magic function, the picture's place and colours, block transfers, both kinds of
interrupt and a state.
