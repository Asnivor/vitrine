<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Texas Instruments TMS6100

The voice synthesis memory (VSM) that a TMS5220 reads serially: Acorn's PHROM for the BBC's speech system is
one. The speech chip drives four address lines, two mode lines (M0, M1) and a clock. A command is taken on the
clock's falling edge when M0 or M1 has just risen:
- **Load Address** takes the address a nibble at a time: five nibbles, 14 address bits and the chip select above
  them.
- **Read Bit** shifts the current byte out on ADD8, least significant bit first.
- **Read and Branch** replaces the address with the 14-bit pointer stored there.

`tms6100.h` holds the whole image, every chip select's 16K (for the BBC, the PHROM's chip select 15 at
&3C000). A chip that isn't fitted reads as zeros.

## Where it comes from

- **Ported from MAME's `src/devices/machine/tms6100.cpp`** (BSD-3-Clause, copyright-holders hap and Couriersud;
  commit 1aea20ce). Only the TMS6100's 1-bit mode is kept: not the M58819S's reversed bits or the TMS6125's
  4-bit mode. The licence is in `licenses/MAME-tms6100-BSD-3-Clause.txt`, and THIRD-PARTY-NOTICES has its row.
- **Tests:** `tests/tms6100_tests.cpp`, with protocol and state tests; the TMS5220 tests (`../tms5220/tests`) also
  exercise speech-ROM reads.
