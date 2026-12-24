<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# RCA CDP1869 and CDP1870 (and CDP1876)

RCA's Video Interface System: the address and sound chip and the colour video chip that work as a pair in the COMX-35,
the Pecom 32 and 64 and the TMC-600. The CDP1876 is the CDP1870 with RGB outputs.

`Cdp1869<Link>` is the pair's picture and its way through to the page and character memories, which are the machine's;
`Cdp1869Sound` is the tone and the noise.

| | PAL | NTSC |
|---|---|---|
| Dot clock | 5.626 MHz | 5.670 MHz |
| Lines | 312 | 262 |
| Display | lines 44 to 259 | 36 to 227 |
| The picture starts at cell | 9 | 10 |

A line is 360 dots, 60 cells of six; the CPU's clock is half the dot clock. The picture shows 294 dots of each line.

## Where it comes from

Written for Vitrine from RCA's datasheet (CMOS LSI databook, 1984). MAME's `src/devices/sound/cdp1869.cpp`
(BSD-3-Clause, Curt Coder) was read for how it behaves; no code was taken. From there are the size of the page memory in
each mode, the taps and seed of the noise register, and how much colour each tone keeps in tone on tone. The 72 colours
here are a table worked out from the datasheet's luminances (green 59, red 30, blue 11 percent), a colour below its own
luminance losing colour in proportion, to 40 percent at the least, and a gamma of 2.2.

Different from MAME: the picture is drawn as the beam goes, so changes in mid-screen show, and the sound's clock is
always the CPU's, as the datasheet has it. The CPU keeps the memories during the predisplay line, where MAME already
shuts it out: the CDP1869 has a DISPLAY input and none for PREDISPLAY, and the Pecom's `COLOR` stores in that line.

## Tests

`tests/cdp1869_tests.cpp` (`[cdp1869]`): predisplay, the sizes, the wrap, the colours, access to the memories, the
tone's and the noise's rates, and the states.
