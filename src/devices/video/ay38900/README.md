<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# AY-3-8900-1 (STIC)

General Instrument's Standard Television Interface Chip, the Intellivision's picture. 20 by 12 cards of 8 by 8 dots from a graphics ROM of
2K and a graphics RAM of 512 bytes, and eight objects.

**From** BizHawk's `STIC.cs` (MIT) for what the processor can reach and when, the registers' bits and the interactions, and MAME's
`src/mame/mattel/stic.cpp`, `stic.h` and `intv_m.cpp` (BSD-3-Clause) for the screen's margins, the delays' border and the bus requests.
Written anew.

A frame begins as the picture ends, and `kFrameCycles` of the processor's cycles make one:

| Cycles | |
|---|---|
| 0 | interrupt; the registers, the graphics ROM and the graphics RAM can be reached |
| 2990 | the registers close, if register 20h was written |
| 3790 | the shapes close too; the processor stops for 42 cycles |
| 3933, and every 912 | a row of 20 cards comes from the system RAM, and the processor stops for 110. The vertical delay moves them by 114 a line |

The registers and the shapes can't change while they are used, so the picture is drawn at the frame's end from the rows as they were
fetched. A frame in which nobody wrote register 20h shows the border's colour.

Not modelled: a row that the chip couldn't fetch because the processor didn't let go of the bus in time, and the AY-3-8900 for PAL.
