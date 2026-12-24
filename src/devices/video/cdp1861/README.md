<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# RCA CDP1861 and CDP1864

The video chips of the first CDP1802 machines. The CDP1861 "Pixie" (NTSC, black and white) is in the COSMAC VIP and the
ELF family; the CDP1864 (PAL, with colour and a tone) is in the Telmac 2000 and the OSCOM Nano. Both have no memory of
their own: they count the CPU's machine cycles and show the bytes that its DMA cycles put on the bus.

| | CDP1861 | CDP1864 |
|---|---|---|
| Lines | 262 | 312 |
| Displayed | 80 to 207 | 76 to 267 |
| Interrupt | the two lines before the display | the same |
| EFX | the four lines before the display, and its last four | the same |
| A line is 13 cycles instead of 14 | if the CPU is not in S1 at its start | if the CPU is in S0 at its start |

A line is 14 machine cycles of eight dots. DMA is asked for from its third cycle, eight cycles long.

`Cdp1861` is one class for both; `Cdp1861Timing` holds the differences. It keeps the raster, 112 dots wide with blanking,
and the machine shows the part a television would. The machine gives the colours, with `Cdp1862`, the colour
generator that stands beside a CDP1861 and is inside the CDP1864, and the CDP1864's tone (`devices/sound/cdp1863`, the same divider).

## Where it comes from

Written for Vitrine from RCA's datasheets. The four-dot delay and which CPU states shorten a line follow MAME's
`src/devices/video/cdp1861.cpp` and `src/devices/sound/cdp1864.cpp` (BSD-3-Clause, Curt Coder), as behaviour; no code
was taken. MAME marks its first display line of the CDP1864 (60) as unsure; the one here, 76 with the interrupt at 74,
is from the machine descriptions of the Emma 02 emulator.

## Tests

`tests/cdp1861_tests.cpp` (`[cdp1861]`): the length of a frame, where DMA, the interrupt and EFX come, the short lines,
the dots of a byte, the background, display off, the colours, and the
state.
