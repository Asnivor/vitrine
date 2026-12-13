<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Spectravideo SVI CAS

The SVI-318/328's cassette image: the bytes the machine saves, with no timing, each block behind a 17-byte marker
(&55 sixteen times, then &7F). The signal is made as the machine makes it, following MAME's `src/lib/formats/svi_cas.cpp`
(BSD-3-Clause, copyright-holder Sean Young), which was read and re-implemented:

- a "0" is one cycle of 1200 Hz (high then low, 37-40 samples at 44.1 kHz), a "1" one cycle of 2400 Hz (18 samples);
- each block opens with 1600 repetitions of "0" then "1" (the header), then a &7F marker, then the bytes: a start bit
  (0) and eight data bits, most significant first;
- blocks are separated by a long high (&55,000 samples) end-of-block marker.

The SVI BIOS's loader measures a bit from falling edge to falling edge, counting passes of its poll loop, so the
1200 Hz period reads as a zero and the 2400 Hz one as a one. The core's loader acceleration skips those passes.

A block whose first ten bytes are &D3 (as MSX's BASIC files mark themselves) carries a six-character file name at
bytes 10-15; the tape panel names the following data block after it.

Vitrine's own code, written from MAME's format and the machine's behaviour. Reads .cas into `TapeBlock`s whose
`data` is the payload (for a later flash loader) and whose `periods` are the signal.
