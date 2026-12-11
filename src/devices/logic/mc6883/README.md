<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MC6883 / SN74LS783 SAM

Motorola's Synchronous Address Multiplexer, the memory and timing heart of the Dragon 32 and 64 and the Tandy
Color Computer 1 and 2 (`cores/dragon`).

## Origin

Ported from **XRoar** by Ciaran Anscomb (`src/mc6883.c`, GPL-3.0-or-later; the repository at commit 0b5fe36a,
2026-12-07). XRoar's VDG address counter reflects **Stewart Orchard's research** into how mode changes mid-frame
affect the SAM's dividers (the "glitches" his SAMx4 reproduction implements). Changed from the original: a class
without delegates (the owner renders the VDG first when `display_register()` says a write matters), savestates in
Vitrine's archive. The '785 variant and the SAMx8 are not ported.

## What it does

- **Decode:** each cycle's S (0 RAM, 1/2 the ROMs at &8000/&A000, 3 the cartridge at &C000, 4-6 the I/O pages
  &FF00/&FF20/&FF40, 7 nothing), the RAM's row/column and RAS0/RAS1 for 4K, 16K and 64K memories and both map
  types (TY 0: 32K RAM + 32K ROM; TY 1: 64K RAM, reads of the upper 32K from RAM, writes too).
- **The control register** at &FFC0-&FFDF: V, F (display base), P, R (rate), M (memory size), TY.
- **The clock:** each cycle's length in 14.31818 MHz ticks: 16 slow, 8 fast, with the transitions XRoar measured
  (15 slow to fast; 17 fast to slow, or 25 when the fast cycles have come out of step with the VDG's). R = 1
  ("POKE 65495,0") runs ROM and I/O other than &FF0x fast; R = 2 or 3 everything (the VDG then sees the CPU's
  addresses).
- **The video counter:** the X and Y dividers for each V mode (giving SG8, SG12, SG24 and the graphics modes'
  line repeats), cleared by HS and FS, with the divider-switch glitches.

## Tests

`tests/mc6883_tests.cpp`: the decode for both map types, the register's set/clear addresses, the cycle lengths
in each rate (and the slow-to-fast and fast-to-slow transitions), the video counter's addresses through a text
row and a graphics line.
