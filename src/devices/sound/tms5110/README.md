<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Texas Instruments TMS5110A

The voice synthesis processor of Texas Instruments' later toys and of Tiger's K-2-8, `tms5110.{h,cpp}`. It speaks as the
[TMS5220](../tms5220/README.md) does, by linear prediction: a frame of energy, pitch and ten reflection coefficients every 25 ms,
interpolated eight times, and a chirp or a noise through a lattice filter. A sample takes 80 of its clocks, so that 640 kHz gives
8 kHz. What it says comes only from TMS6100s ([`../tms6100`](../tms6100)), up to 16K for each chip select.

A processor of four bits commands it: the command stands on CTL1 to CTL8 when PDC falls. CTL1 doesn't matter.

| CTL | Command | |
|---|---|---|
| 0 | RESET | |
| 2 | LOAD ADDRESS | the next pulse takes four bits of the address, the lowest first |
| 4 | OUTPUT | after one more pulse the four bits that READ BIT collected stand on CTL, until the next |
| 6 | SPEAK SLOWLY | in no data sheet; each part of the interpolation takes longer |
| 8 | READ BIT | the first after an address only starts the ROM |
| A | SPEAK | up to a frame with energy 15 |
| C | READ AND BRANCH | goes on at the address that stands at the address |
| E | TEST TALK | after one more pulse CTL1 says whether it speaks, until the next |

The pitch has five bits, and a table of its own. The energies, the coefficients, the chirp and the steps of the interpolation are
the TMS5220's (`../tms5220/speech_tables.h`).

## Where it comes from

Ported from MAME's `src/devices/sound/tms5110.cpp` (BSD-3-Clause, copyright-holders Frank Palazzolo, Jarek Burczynski, Aaron
Giles, Jonathan Gevaryahu, Couriersud) with the pitch table of `tms5110r.hxx`, which was read from a TMS5110A. The other chips
of the family (TMC0281, CD2801, M58817) are left out. The licence is in `licenses/MAME-tms5110-BSD-3-Clause.txt`.

Tests: `tests/tms5110_tests.cpp`, with a speech ROM made by the test.
