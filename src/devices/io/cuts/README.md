<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# The CUTS cassette interface

`CutsInterface` is Processor Technology's cassette interface, built into the Sol-20 and sold as the 88-CUTS card for the
Altair bus: a UART (a TMS6011 in the Sol) whose serial line goes on the tape as tones.

- **1200 baud**: the signal changes at the start of each bit and, for a 1, in its middle. Only a 0 leaves a whole cell without
  a change, so the receiver finds the cells' starts at each start bit.
- **300 baud**, the Kansas City standard: eight cycles of 2400 Hz for a 1, four of 1200 Hz for a 0.
- Characters have a start bit, eight bits of data and two stop bits.

The machine calls `tick()` 19,200 times a second with the tape's level and records `output()`.

Written for Vitrine from the Sol Systems Manual's description of the audio cassette interface, and checked against 36
recordings of Sol-20 software, whose every checksum comes out right. The real receiver follows the tape's speed with a
phase-locked loop; here each interval is measured by itself, which takes any speed within a quarter of the right one.

Tests: `tests/cuts_interface_tests.cpp` (`[cuts]`).
