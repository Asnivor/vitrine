<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# CRT 5027

SMC's CRT 5027 video timer and controller (Texas Instruments' TMS9927 is the same part): the character counters, the
cursor's place, and scrolling by whole rows. The Compucolor II (`src/cores/compucolor/`) has one.

The class holds the registers and says what they mean; the machine draws. Ported from MAME's
`src/devices/video/tms9927.cpp` (BSD-3-Clause, Aaron Giles; `licenses/MAME-usgames-BSD-3-Clause.txt`).

Not done: the load of the registers from a PROM on the chip's own bus, the skew bits, and the 5037's and 5057's extras.
