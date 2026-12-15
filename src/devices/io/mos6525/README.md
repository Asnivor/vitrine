<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# MOS 6525 TPI

The Tri Port Interface (`Tpi6525`): three 8-bit ports with data direction registers, a configuration
register and the port C interrupt/handshake machinery. Commodore used it in the CBM-II (two per machine)
and the 1551 disk drive.

**Ported from:** MAME's `src/devices/machine/6525tpi.h` and `6525tpi.cpp`, copyright Peter Trauner,
BSD-3-Clause (`licenses/MAME-cbm2-BSD-3-Clause.txt`). Vitrine's changes: a standalone device class in
`vitrine::devices`, callbacks as `std::function` members instead of MAME delegates, no debug logging, and
savestates through `StateArchive`. The registers, edge rules, AIR priority/clearing and CA/CB manual
output behaviour follow MAME's model.

## What it does

- **Registers:** PA, PB, PC, DDRA, DDRB, DDRC, CR and AIR (offsets 0-7, mirrored every 8 bytes).
- **Ports:** read an input pulled high with its outside level (`in_*`), or the latch where DDR is 1; the
  driven value passed to `out_*` is the latch where DDR is 1 and high where it is 0.
- **Port C interrupt mode (CR bit 0):** reading PC returns the interrupt latch (events 0-4, IRQ bit 5,
  CA/CB bit 6/7); writing PC clears events whose bit is 0. Lines 0-4 are edge inputs (0-2 falling, 3-4 by
  CR bits 2/3) enabled by their DDRC bit, latching into AIR. With CR bit 1 clear, AIR reads and clears all
  events; with it set, the highest-priority pending event only (I4 > I3 > I2 > I1 > I0).
- **CA/CB handshake outputs** (CR bits 4-5 and 6-7): manual low/high drive the line and call `out_ca` /
  `out_cb`; the read/pulse modes are modelled only as far as MAME does (the level latch).

## Tests

`tests/mos6525_tests.cpp`: register/DDR/port reads and driven values, interrupt mode edge latching, AIR
priority and clearing, and the CA/CB manual outputs.
